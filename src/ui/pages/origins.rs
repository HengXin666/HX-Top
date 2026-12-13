//! 来源: every origin group under the kind of source that started it (Agent, editor, terminal, app, ...)

use std::cell::RefCell;
use std::collections::HashSet;
use std::rc::{Rc, Weak};
use std::time::Instant;

use adw::prelude::*;

use super::{Head, Page};
use crate::hx::Analysis;
use crate::hx::format::bytes;
use crate::hx::origin::{Group, SourceKind};
use crate::hx::shares::group_label;
use crate::ui::dialogs;
use crate::ui::kit::{self, hbox, label, vbox};
use crate::ui::model::{Ctx, Model};

const KINDS: [(SourceKind, &str); 8] = [
    (SourceKind::Agent, "AI 助手和它们开的进程"),
    (SourceKind::Ide, "编辑器和它们的语言服务"),
    (SourceKind::Terminal, "在终端里启动的"),
    (SourceKind::App, "桌面上打开的应用"),
    (SourceKind::Container, "容器里跑的"),
    (SourceKind::Unit, "systemd 服务"),
    (SourceKind::Orphan, "启动它的程序已经退出"),
    (SourceKind::Unknown, "认不出来源"),
];

/// A group in the blog list style: tile, name, where it runs, memory, and an end button for its members
pub fn group_row(ctx: &Rc<Ctx>, a: &Analysis, groups: &[&Group], name: &str) -> gtk::Box {
    let g = groups[0];
    let r = hbox(14, &["row"]);
    r.append(&kit::tile(&[&g.source.name, name], name, 30));
    let main = vbox(1, &[]);
    main.set_hexpand(true);
    let t = hbox(8, &["t"]);
    t.append(&label(name, &[]));
    let n: usize = groups.iter().map(|g| g.pids.len()).sum();
    t.append(&label(&format!("{n}"), &["mono", "t3", "fs12"]));
    main.append(&t);
    let mut sub = vec![g.source.kind.label().to_string()];
    let ws = g.workspace.display();
    if ws.chars().any(char::is_alphanumeric) {
        sub.push(ws);
    }
    let mut ports: Vec<u16> = groups.iter().flat_map(|g| a.group_ports(g)).collect();
    ports.sort_unstable();
    ports.dedup();
    sub.extend(crate::hx::procs_model::ports_text(&ports));
    let cpu: f64 = groups.iter().map(|g| g.cpu_percent).sum();
    sub.push(format!("CPU {}", crate::hx::format::cores(cpu)));
    main.append(&kit::elabel(&sub.join(" · "), &["s"]));
    r.append(&main);
    let mem: u64 = groups.iter().map(|g| g.rss_bytes + g.swap_bytes).sum();
    let v = vbox(0, &[]);
    v.set_valign(gtk::Align::Center);
    let val = label(&bytes(mem), &["val", "mono"]);
    val.set_xalign(1.0);
    v.append(&val);
    let vs = label("内存加交换", &["val-s"]);
    vs.set_xalign(1.0);
    v.append(&vs);
    r.append(&v);
    let pids: Vec<i32> = groups
        .iter()
        .flat_map(|g| a.group_targets(g))
        .map(|t| t.pid)
        .collect();
    let end = kit::btn("结束", &["gh", "sm"]);
    end.set_valign(gtk::Align::Center);
    end.set_sensitive(!pids.is_empty());
    let all: Vec<i32> = groups.iter().flat_map(|g| g.pids.iter().copied()).collect();
    let c = ctx.clone();
    end.connect_clicked(move |_| {
        let Some(h) = c.model.borrow().hx.clone() else {
            return;
        };
        dialogs::confirm_kill(&c, &h.analysis, &all, "");
    });
    r.append(&end);
    r
}

pub struct Origins {
    ctx: Rc<Ctx>,
    root: gtk::ScrolledWindow,
    body: gtk::Box,
    closed: RefCell<HashSet<SourceKind>>,
    built: RefCell<(String, Option<Instant>)>,
    me: RefCell<Weak<Self>>,
}

impl Origins {
    pub fn new(ctx: &Rc<Ctx>) -> Rc<Self> {
        let body = vbox(0, &[]);
        let this = Rc::new(Self {
            ctx: ctx.clone(),
            root: kit::scroller(&body),
            body,
            closed: RefCell::new([SourceKind::Unit, SourceKind::Unknown].into()),
            built: RefCell::new((String::new(), None)),
            me: RefCell::new(Weak::new()),
        });
        *this.me.borrow_mut() = Rc::downgrade(&this);
        this
    }

    fn render(self: &Rc<Self>, m: &Model, force: bool) {
        let Some(h) = &m.hx else {
            return;
        };
        let a = &h.analysis;
        let key: String = a
            .groups
            .iter()
            .map(|g| g.id.as_str())
            .collect::<Vec<_>>()
            .join("|");
        {
            let mut b = self.built.borrow_mut();
            if !force && b.0 == key && b.1.is_some_and(|t| t.elapsed().as_secs() < 15) {
                return;
            }
            *b = (key, Some(Instant::now()));
        }
        kit::clear(&self.body);
        for (kind, desc) in KINDS {
            let mut gs: Vec<&Group> = a.groups.iter().filter(|g| g.source.kind == kind).collect();
            if gs.is_empty() {
                continue;
            }
            gs.sort_by_key(|g| std::cmp::Reverse(g.rss_bytes + g.swap_bytes));
            let open = !self.closed.borrow().contains(&kind);
            let f = vbox(0, &["fold"]);
            f.set_overflow(gtk::Overflow::Hidden);
            let head = gtk::Button::new();
            head.add_css_class("fh");
            let hb = hbox(8, &[]);
            hb.append(&label(kind.label(), &["fh-t"]));
            hb.append(&label(&gs.len().to_string(), &["fh-c", "mono"]));
            hb.append(&label(desc, &["fh-d"]));
            hb.append(&kit::spacer());
            let tot: u64 = gs.iter().map(|g| g.rss_bytes + g.swap_bytes).sum();
            hb.append(&label(&bytes(tot), &["fh-tot", "mono"]));
            let chev = kit::chevron(14);
            kit::set_open(&chev, open);
            hb.append(&chev);
            head.set_child(Some(&hb));
            f.append(&head);
            let w = Rc::downgrade(self);
            head.connect_clicked(move |_| {
                if let Some(t) = w.upgrade() {
                    {
                        let mut c = t.closed.borrow_mut();
                        if !c.remove(&kind) {
                            c.insert(kind);
                        }
                    }
                    let m = t.ctx.model.borrow();
                    t.render(&m, true);
                }
            });
            if open {
                let body = vbox(0, &["fb"]);
                for g in gs.iter().take(40) {
                    body.append(&group_row(&self.ctx, a, &[g], &group_label(a, g)));
                }
                f.append(&body);
            }
            self.body.append(&f);
        }
    }
}

impl Page for Origins {
    fn id(&self) -> &'static str {
        "origins"
    }
    fn root(&self) -> gtk::Widget {
        self.root.clone().upcast()
    }
    fn head(&self, m: &Model) -> Head {
        let n = m.hx.as_ref().map_or(0, |h| h.analysis.groups.len());
        Head {
            kick: "ORIGINS · きっかけ",
            title: "来源",
            desc: format!("{n} 组, 每个进程归到启动它的 Agent, 编辑器, 终端, 应用或服务"),
        }
    }
    fn needs_hx(&self) -> bool {
        true
    }
    fn update(&self, m: &Model) {
        let me = self.me.borrow().upgrade();
        if let Some(me) = me {
            me.render(m, false);
        }
    }
}
