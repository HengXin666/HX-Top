//! 问题清单: what to handle, grouped by kind in folds, with tabs, an all-clear state and a detail pane

use std::cell::{Cell, RefCell};
use std::collections::HashSet;
use std::rc::Rc;
use std::time::Instant;

use adw::prelude::*;

use super::detail::{self, Detail};
use super::overview::{problem_row, safe_problems, set_btn};
use super::{Head, Page};
use crate::hx::format::bytes;
use crate::hx::problems::{Problem, ProblemKind};
use crate::ui::dialogs;
use crate::ui::kit::{self, hbox, label, set, vbox};
use crate::ui::mascot::{Crop, Mascot, Mood};
use crate::ui::model::{Ctx, Model};

const KINDS: [(ProblemKind, &str, &str, &str); 4] = [
    (
        ProblemKind::IdleHeavy,
        "闲置占用",
        "闲置却占内存",
        "几乎不用 CPU, 却占着内存或交换",
    ),
    (
        ProblemKind::Duplicate,
        "重复运行",
        "重复运行",
        "同一程序在同一目录开了多份",
    ),
    (
        ProblemKind::SustainedCpu,
        "一直很忙",
        "一直很忙",
        "启动以来平均占用超过半个核心",
    ),
    (
        ProblemKind::Crashes,
        "反复崩溃",
        "反复崩溃",
        "最近 24 小时崩溃 2 次以上",
    ),
];

fn key(p: &Problem) -> String {
    format!(
        "{:?}/{}/{}/{}/{:?}",
        p.kind,
        p.name,
        p.source,
        p.workspace,
        p.end_pids.first()
    )
}

pub struct Problems {
    ctx: Rc<Ctx>,
    root: gtk::Box,
    tabs: Vec<(gtk::ToggleButton, gtk::Label)>,
    tab: Cell<usize>,
    end_safe: gtk::Button,
    folds: gtk::Box,
    side: gtk::Box,
    empty: gtk::Box,
    empty_s: gtk::Label,
    kanban: Mascot,
    open: RefCell<HashSet<ProblemKind>>,
    selected: RefCell<Option<String>>,
    built: RefCell<(String, Option<Instant>)>,
    me: RefCell<std::rc::Weak<Self>>,
}

impl Problems {
    pub fn new(ctx: &Rc<Ctx>) -> Rc<Self> {
        let root = hbox(22, &[]);
        let left = vbox(0, &[]);
        left.set_hexpand(true);
        let top = hbox(16, &[]);
        let tabbox = hbox(0, &["tabs"]);
        tabbox.set_hexpand(true);
        let mut tabs = Vec::new();
        let names = ["全部", "闲置占用", "重复运行", "一直很忙", "反复崩溃"];
        let mut first: Option<gtk::ToggleButton> = None;
        for n in names {
            let b = gtk::ToggleButton::new();
            b.add_css_class("tab");
            let inner = hbox(0, &[]);
            inner.append(&label(n, &[]));
            let c = label("", &["sup", "mono"]);
            c.set_valign(gtk::Align::Start);
            inner.append(&c);
            b.set_child(Some(&inner));
            match &first {
                Some(f) => b.set_group(Some(f)),
                None => {
                    b.set_active(true);
                    first = Some(b.clone());
                }
            }
            tabbox.append(&b);
            tabs.push((b, c));
        }
        top.append(&tabbox);
        let end_safe = kit::btn("结束可以关的项", &["pri", "sm"]);
        end_safe.set_valign(gtk::Align::Start);
        top.append(&end_safe);
        left.append(&top);
        let folds = vbox(0, &[]);
        left.append(&folds);
        let empty = vbox(0, &["card", "empty"]);
        empty.set_vexpand(true);
        let kanban = Mascot::new(Mood::Happy, Crop::Bust, 210);
        kanban.image.set_halign(gtk::Align::Center);
        empty.append(&kanban.image);
        let et = label("都挺好, 没有要处理的", &["empty-t"]);
        et.set_halign(gtk::Align::Center);
        empty.append(&et);
        let empty_s = label("", &["empty-s"]);
        empty_s.set_halign(gtk::Align::Center);
        empty_s.set_justify(gtk::Justification::Center);
        empty.append(&empty_s);
        empty.set_valign(gtk::Align::Fill);
        empty.set_visible(false);
        left.append(&empty);
        let list_side = vbox(0, &[]);
        list_side.append(&kit::scroller(&left));
        list_side.set_hexpand(true);
        root.append(&list_side);
        let side = vbox(0, &[]);
        side.set_size_request(340, -1);
        root.append(&side);
        let this = Rc::new(Self {
            ctx: ctx.clone(),
            root,
            tabs,
            tab: Cell::new(0),
            end_safe,
            folds,
            side,
            empty,
            empty_s,
            kanban,
            open: RefCell::new([ProblemKind::IdleHeavy, ProblemKind::Duplicate].into()),
            selected: RefCell::new(None),
            built: RefCell::new((String::new(), None)),
            me: RefCell::new(std::rc::Weak::new()),
        });
        *this.me.borrow_mut() = Rc::downgrade(&this);
        for (i, (b, _)) in this.tabs.iter().enumerate() {
            let w = Rc::downgrade(&this);
            b.connect_toggled(move |b| {
                if let (true, Some(t)) = (b.is_active(), w.upgrade()) {
                    t.tab.set(i);
                    t.rebuild_now();
                }
            });
        }
        let c = ctx.clone();
        this.end_safe.connect_clicked(move |_| {
            let Some(h) = c.model.borrow().hx.clone() else {
                return;
            };
            let pids: Vec<i32> = safe_problems(&h.problems)
                .iter()
                .flat_map(|p| p.end_pids.iter().copied())
                .collect();
            dialogs::confirm_kill(&c, &h.analysis, &pids, "都标着可以关");
        });
        this
    }

    fn rebuild_now(self: &Rc<Self>) {
        self.built.borrow_mut().1 = None;
        self.built.borrow_mut().0.clear();
        let m = self.ctx.model.borrow();
        self.render(&m);
    }

    fn render(self: &Rc<Self>, m: &Model) {
        let Some(h) = &m.hx else {
            return;
        };
        let ps = &h.problems;
        let sel = self.selected.borrow().clone();
        let k: String = ps.iter().map(|p| key(p) + "|").collect::<String>()
            + &format!("{}{:?}{:?}", self.tab.get(), sel, self.open.borrow());
        {
            let mut built = self.built.borrow_mut();
            if built.0 == k && built.1.is_some_and(|t| t.elapsed().as_secs() < 15) {
                return;
            }
            *built = (k, Some(Instant::now()));
        }
        set(&self.tabs[0].1, &ps.len().to_string());
        for (i, (kind, ..)) in KINDS.iter().enumerate() {
            set(
                &self.tabs[i + 1].1,
                &ps.iter().filter(|p| p.kind == *kind).count().to_string(),
            );
        }
        let safe = safe_problems(ps);
        set_btn(&self.end_safe, &format!("结束可以关的 {} 项", safe.len()));
        self.end_safe.set_visible(!safe.is_empty());
        self.empty.set_visible(ps.is_empty());
        self.folds.set_visible(!ps.is_empty());
        self.side.set_visible(!ps.is_empty());
        self.kanban.set(Mood::Happy);
        set(
            &self.empty_s,
            &format!(
                "{} 个进程里没有闲着占内存, 重复运行或一直很忙的\n最近 24 小时也没有程序反复崩溃",
                h.analysis.snap.procs.len()
            ),
        );
        kit::clear(&self.folds);
        let sel = sel.or_else(|| ps.first().map(key));
        for (i, (kind, _, title, desc)) in KINDS.iter().enumerate() {
            if self.tab.get() != 0 && self.tab.get() != i + 1 {
                continue;
            }
            let list: Vec<&Problem> = ps.iter().filter(|p| p.kind == *kind).collect();
            if list.is_empty() {
                continue;
            }
            let tot = match kind {
                ProblemKind::SustainedCpu => format!("{} 个", list.len()),
                ProblemKind::Crashes => {
                    format!("{} 次", list.iter().map(|p| p.count).sum::<usize>())
                }
                _ => bytes(list.iter().map(|p| p.rss_bytes + p.swap_bytes).sum()),
            };
            let open = self.tab.get() != 0 || self.open.borrow().contains(kind);
            self.folds
                .append(&self.fold(*kind, title, desc, &list, open, &tot, sel.as_deref()));
        }
        kit::clear(&self.side);
        if let Some(p) = ps.iter().find(|p| Some(key(p)) == sel) {
            self.side.append(&self.detail(m, p));
        }
    }

    #[allow(clippy::too_many_arguments)]
    fn fold(
        self: &Rc<Self>,
        kind: ProblemKind,
        title: &str,
        desc: &str,
        list: &[&Problem],
        open: bool,
        tot: &str,
        sel: Option<&str>,
    ) -> gtk::Box {
        let f = vbox(0, &["fold"]);
        f.set_overflow(gtk::Overflow::Hidden);
        let head = gtk::Button::new();
        head.add_css_class("fh");
        let hb = hbox(8, &[]);
        hb.append(&label(title, &["fh-t"]));
        let c = label(&list.len().to_string(), &["fh-c", "mono"]);
        c.set_valign(gtk::Align::Center);
        hb.append(&c);
        hb.append(&label(desc, &["fh-d"]));
        hb.append(&kit::spacer());
        hb.append(&label(tot, &["fh-tot", "mono"]));
        let chev = kit::chevron(14);
        kit::set_open(&chev, open);
        chev.set_margin_start(6);
        hb.append(&chev);
        head.set_child(Some(&hb));
        f.append(&head);
        let w = Rc::downgrade(self);
        head.connect_clicked(move |_| {
            if let Some(t) = w.upgrade() {
                {
                    let mut o = t.open.borrow_mut();
                    if !o.remove(&kind) {
                        o.insert(kind);
                    }
                }
                t.rebuild_now();
            }
        });
        if open {
            let body = vbox(0, &["fb"]);
            for (i, p) in list.iter().enumerate() {
                let r = problem_row(&self.ctx, p, true);
                r.add_css_class("click");
                if i + 1 == list.len() {
                    r.set_css_classes(&["row", "click", "end"]);
                }
                if Some(key(p).as_str()) == sel {
                    r.add_css_class("sel");
                }
                let k = key(p);
                let w = Rc::downgrade(self);
                kit::on_click(&r, move || {
                    if let Some(t) = w.upgrade() {
                        *t.selected.borrow_mut() = Some(k.clone());
                        t.rebuild_now();
                    }
                });
                body.append(&r);
            }
            f.append(&body);
        }
        f
    }

    fn detail(&self, m: &Model, p: &Problem) -> gtk::Box {
        let h = m.hx.as_ref().expect("checked by render");
        let a = &h.analysis;
        let pid = p
            .end_pids
            .first()
            .copied()
            .filter(|pid| a.snap.procs.contains_key(pid));
        let sub = hbox(6, &[]);
        sub.append(&label(super::overview::kind_short(p.kind), &["fs12", "t3"]));
        sub.append(&kit::safety_tag(p.safety));
        let facts = match pid {
            Some(pid) => detail::process_facts(a, pid),
            None => vec![("来源", p.source.clone()), ("次数", p.count.to_string())],
        };
        let advice_head = label("建议", &["fs12", "t3"]);
        let cmd = pid.map(|pid| a.snap.procs[&pid].info.command_line());
        let dir = pid.and_then(|pid| a.attrs[&pid].workspace.project.clone());
        detail::card(
            &self.ctx,
            Detail {
                kick: "選択中 · 选中的问题",
                hint: &p.name,
                title: &p.name,
                sub: sub.upcast(),
                summary: Some(&p.summary),
                facts,
                advice_head: advice_head.upcast(),
                advice: &p.recommendation,
                cmd,
            },
            if p.safety == Some(crate::hx::rules::Safety::Keep) {
                Vec::new()
            } else {
                p.end_pids.clone()
            },
            dir,
        )
    }
}

impl Page for Problems {
    fn id(&self) -> &'static str {
        "problems"
    }
    fn root(&self) -> gtk::Widget {
        self.root.clone().upcast()
    }
    fn head(&self, _m: &Model) -> Head {
        Head {
            kick: "PROBLEMS · もんだい",
            title: "问题清单",
            desc: "哪些进程该处理, 是谁启动的, 关了会怎样".into(),
        }
    }
    fn needs_hx(&self) -> bool {
        true
    }
    fn update(&self, m: &Model) {
        // the page is always held in an Rc by the window
        let me = self.me.borrow().upgrade();
        if let Some(rc) = me {
            rc.render(m);
        }
    }
}
