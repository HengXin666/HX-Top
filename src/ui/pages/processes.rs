//! 进程: one tree by origin, by app or flat, built from the same analysis as the overview, with a detail pane

use std::cell::{Cell, RefCell};
use std::collections::HashSet;
use std::rc::{Rc, Weak};
use std::time::Instant;

use adw::prelude::*;
use gtk::gio;

use super::detail::{self, Detail};
use super::overview::uptime_text;
use super::proc_rows::{self, Kind, Row};
use super::{Head, Page};
use crate::hx::Analysis;
use crate::hx::format::bytes;
use crate::hx::procs_model::{self, GroupModel, Mode};
use crate::ui::kit::{self, hbox, label, set, vbox};
use crate::ui::model::{Ctx, Model};

const KIDS_SHOWN: usize = 6;
const REORDER_EVERY: u64 = 15;

pub struct Processes {
    ctx: Rc<Ctx>,
    root: gtk::Box,
    seg: gtk::Box,
    seg_counts: [gtk::Label; 3],
    store: gio::ListStore,
    side: gtk::Box,
    mode: Cell<Mode>,
    query: RefCell<String>,
    open: RefCell<HashSet<String>>,
    all: RefCell<HashSet<String>>,
    selected: Cell<Option<i32>>,
    order: RefCell<(Vec<String>, Option<Instant>)>,
    detail_key: RefCell<String>,
    last_gen: Cell<u64>,
    me: RefCell<Weak<Self>>,
}

fn kid_name(a: &Analysis, pid: i32) -> (String, String) {
    let p = &a.snap.procs[&pid];
    let what = a.attrs[&pid]
        .rule
        .map_or_else(|| p.info.exe_name().to_string(), |r| r.title.to_string());
    (what, format!("{} · {pid}", p.info.comm))
}

impl Processes {
    pub fn new(ctx: &Rc<Ctx>) -> Rc<Self> {
        let root = hbox(22, &[]);
        let list = kit::card(&[]);
        list.set_hexpand(true);
        let h = hbox(0, &["plist-h"]);
        let name = label("名称", &[]);
        name.set_hexpand(true);
        h.append(&name);
        for (i, c) in ["内存", "交换", "CPU 核", "运行"].iter().enumerate() {
            let l = label(c, &["col"]);
            l.set_xalign(1.0);
            l.remove_css_class("mono");
            if i == 3 {
                l.add_css_class("w");
            }
            h.append(&l);
        }
        list.append(&h);
        let store = gio::ListStore::new::<gtk::glib::BoxedAnyObject>();
        let view = proc_rows::view(&store);
        let sc = kit::scroller(&view);
        list.append(&sc);
        root.append(&list);
        let side = vbox(0, &[]);
        side.set_size_request(340, -1);
        root.append(&side);

        let seg = hbox(0, &["seg"]);
        let counts = [
            label("", &["sup", "mono"]),
            label("", &["sup", "mono"]),
            label("", &["sup", "mono"]),
        ];
        let mut first: Option<gtk::ToggleButton> = None;
        let mut buttons = Vec::new();
        for (i, n) in ["按来源", "按应用", "平铺"].iter().enumerate() {
            let b = gtk::ToggleButton::new();
            b.add_css_class("seg-b");
            let inner = hbox(0, &[]);
            inner.append(&label(n, &[]));
            counts[i].set_valign(gtk::Align::Start);
            inner.append(&counts[i]);
            b.set_child(Some(&inner));
            match &first {
                Some(f) => b.set_group(Some(f)),
                None => {
                    b.set_active(true);
                    first = Some(b.clone());
                }
            }
            seg.append(&b);
            buttons.push(b);
        }
        let this = Rc::new(Self {
            ctx: ctx.clone(),
            root,
            seg,
            seg_counts: counts,
            store,
            side,
            mode: Cell::new(Mode::Origin),
            query: RefCell::new(String::new()),
            open: RefCell::new(HashSet::new()),
            all: RefCell::new(HashSet::new()),
            selected: Cell::new(None),
            order: RefCell::new((Vec::new(), None)),
            detail_key: RefCell::new(String::new()),
            last_gen: Cell::new(0),
            me: RefCell::new(Weak::new()),
        });
        *this.me.borrow_mut() = Rc::downgrade(&this);
        for (b, mode) in buttons.iter().zip([Mode::Origin, Mode::App, Mode::Flat]) {
            let w = Rc::downgrade(&this);
            b.connect_toggled(move |b| {
                if let (true, Some(t)) = (b.is_active(), w.upgrade()) {
                    t.mode.set(mode);
                    t.order.borrow_mut().1 = None;
                    t.render_now();
                }
            });
        }
        let w = Rc::downgrade(&this);
        view.connect_activate(move |_, pos| {
            let Some(t) = w.upgrade() else {
                return;
            };
            let Some(r) = proc_rows::row_at(&t.store, pos) else {
                return;
            };
            match r.kind {
                Kind::Head { .. } => {
                    let mut o = t.open.borrow_mut();
                    if !o.remove(&r.key) {
                        o.insert(r.key.clone());
                    }
                }
                Kind::Kid { pid } => t.selected.set(Some(pid)),
                Kind::More => {
                    t.all
                        .borrow_mut()
                        .insert(r.key.trim_end_matches("/more").to_string());
                }
            }
            t.render_now();
        });
        this
    }

    fn render_now(&self) {
        let m = self.ctx.model.borrow();
        self.render(&m);
    }

    /// Groups keep their place for a while so rows do not jump under the pointer
    fn stable(&self, mut groups: Vec<GroupModel>) -> Vec<GroupModel> {
        let mut order = self.order.borrow_mut();
        if order
            .1
            .is_some_and(|t| t.elapsed().as_secs() < REORDER_EVERY)
        {
            let pos = |k: &str| order.0.iter().position(|o| o == k).unwrap_or(usize::MAX);
            groups.sort_by_key(|g| pos(&g.key));
        } else {
            *order = (
                groups.iter().map(|g| g.key.clone()).collect(),
                Some(Instant::now()),
            );
        }
        groups
    }

    fn render(&self, m: &Model) {
        let Some(h) = &m.hx else {
            return;
        };
        let a = &h.analysis;
        let q = self.query.borrow().clone();
        let mode = self.mode.get();
        set(&self.seg_counts[0], &a.groups.len().to_string());
        set(&self.seg_counts[2], &a.snap.procs.len().to_string());
        let groups = self.stable(procs_model::build(a, mode, &q));
        if self.open.borrow().is_empty() {
            if let Some(g) = groups.first() {
                self.open.borrow_mut().insert(g.key.clone());
            }
        }
        if self
            .selected
            .get()
            .is_none_or(|p| !a.snap.procs.contains_key(&p))
        {
            self.selected
                .set(groups.first().and_then(|g| g.pids.first().copied()));
        }
        let sel = self.selected.get();
        let mut rows = Vec::new();
        let kid = |pid: i32, key: &str, flat: bool| {
            let p = &a.snap.procs[&pid];
            let (what, sub) = kid_name(a, pid);
            Row {
                key: format!("{key}/{pid}"),
                kind: Kind::Kid { pid },
                name: what,
                hint: String::new(),
                count: String::new(),
                sub,
                ports: Vec::new(),
                cols: [
                    bytes(p.info.rss_bytes),
                    bytes(p.info.swap_bytes),
                    crate::hx::format::cores(procs_model::cpu_of(a, pid)),
                    uptime_text(p.age_secs),
                ],
                sel: sel == Some(pid),
                flat,
            }
        };
        for g in &groups {
            if mode == Mode::Flat {
                rows.extend(g.pids.iter().map(|pid| kid(*pid, "flat", true)));
                continue;
            }
            let open = !q.is_empty() || self.open.borrow().contains(&g.key);
            let swap: u64 = g.pids.iter().map(|p| a.snap.procs[p].info.swap_bytes).sum();
            let rss: u64 = g.pids.iter().map(|p| a.snap.procs[p].info.rss_bytes).sum();
            let ports: Vec<u16> = {
                let mut v: Vec<u16> = g
                    .pids
                    .iter()
                    .filter_map(|p| a.ports.get(p))
                    .flatten()
                    .copied()
                    .collect();
                v.sort_unstable();
                v.dedup();
                v
            };
            let kind = g
                .sub
                .split(" · ")
                .filter(|s| !s.ends_with("个进程") && !s.starts_with("端口"))
                .collect::<Vec<_>>()
                .join(" · ");
            rows.push(Row {
                key: g.key.clone(),
                kind: Kind::Head { open },
                name: g.name.clone(),
                hint: g.hints.first().cloned().unwrap_or_default(),
                count: g.pids.len().to_string(),
                sub: kind,
                ports,
                cols: [
                    bytes(rss),
                    bytes(swap),
                    crate::hx::format::cores(g.cpu),
                    format!("{} 个", g.pids.len()),
                ],
                sel: false,
                flat: false,
            });
            if open {
                let all = !q.is_empty() || self.all.borrow().contains(&g.key);
                let n = if all {
                    g.pids.len()
                } else {
                    g.pids.len().min(KIDS_SHOWN)
                };
                rows.extend(g.pids.iter().take(n).map(|pid| kid(*pid, &g.key, false)));
                if n < g.pids.len() {
                    rows.push(Row {
                        key: format!("{}/more", g.key),
                        kind: Kind::More,
                        name: format!("还有 {} 个 {} 进程, 点开看全部", g.pids.len() - n, g.name),
                        hint: String::new(),
                        count: String::new(),
                        sub: String::new(),
                        ports: Vec::new(),
                        cols: Default::default(),
                        sel: false,
                        flat: false,
                    });
                }
            }
        }
        proc_rows::apply(&self.store, rows);
        self.detail(m, sel);
    }

    fn detail(&self, m: &Model, pid: Option<i32>) {
        let Some(h) = &m.hx else {
            return;
        };
        let a = &h.analysis;
        let key = format!("{pid:?}/{}", m.hx_gen);
        if *self.detail_key.borrow() == key {
            return;
        }
        *self.detail_key.borrow_mut() = key;
        kit::clear(&self.side);
        let Some(pid) = pid.filter(|p| a.snap.procs.contains_key(p)) else {
            return;
        };
        let p = &a.snap.procs[&pid];
        let at = &a.attrs[&pid];
        let (what, _) = kid_name(a, pid);
        let sub = label(
            &format!("{} · pid {pid}", p.info.comm),
            &["fs12", "t3", "mono"],
        );
        let head = hbox(6, &[]);
        head.append(&label("能不能关 ·", &["fs12", "t3"]));
        head.append(&kit::safety_tag(at.rule.map(|r| r.safety)));
        let advice = at.rule.map_or(
            "没有认出这个程序; 看命令行和目录判断它是不是你还在用的东西",
            |r| r.advice,
        );
        let refused = a.protected_reason(pid);
        self.side.append(&detail::card(
            &self.ctx,
            Detail {
                kick: "プロセス · 进程详情",
                hint: &at.source.name,
                title: &what,
                sub: sub.upcast(),
                summary: None,
                facts: detail::process_facts(a, pid),
                advice_head: head.upcast(),
                advice,
                cmd: Some(p.info.command_line()),
            },
            if refused.is_none() {
                vec![pid]
            } else {
                Vec::new()
            },
            None,
        ));
    }
}

impl Page for Processes {
    fn id(&self) -> &'static str {
        "processes"
    }
    fn root(&self) -> gtk::Widget {
        self.root.clone().upcast()
    }
    fn head(&self, _m: &Model) -> Head {
        Head {
            kick: "PROCESSES · プロセス",
            title: "进程",
            desc: "按来源分组, 数字和总览一致".into(),
        }
    }
    fn extra(&self) -> Option<gtk::Widget> {
        Some(self.seg.clone().upcast())
    }
    fn needs_hx(&self) -> bool {
        true
    }
    fn update(&self, m: &Model) {
        if self.last_gen.replace(m.hx_gen) != m.hx_gen {
            self.render(m);
        }
    }
    fn search(&self, q: &str) {
        *self.query.borrow_mut() = q.to_string();
        self.order.borrow_mut().1 = None;
        if let Some(me) = self.me.borrow().upgrade() {
            me.render_now();
        }
    }
}
