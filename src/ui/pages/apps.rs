//! 应用: the apps, editors and agents that are open, one row per app with all its processes

use std::cell::RefCell;
use std::rc::Rc;
use std::time::Instant;

use adw::prelude::*;

use super::origins::group_row;
use super::{Head, Page};
use crate::hx::origin::{Group, SourceKind};
use crate::hx::shares::group_label;
use crate::ui::kit::{self, label, set, vbox};
use crate::ui::model::{Ctx, Model};

pub struct Apps {
    ctx: Rc<Ctx>,
    root: gtk::ScrolledWindow,
    head: kit::Section,
    list: gtk::Box,
    others: kit::Section,
    other_list: gtk::Box,
    built: RefCell<(String, Option<Instant>)>,
}

fn merged<'a>(a: &'a crate::hx::Analysis, kinds: &[SourceKind]) -> Vec<(String, Vec<&'a Group>)> {
    let mut out: Vec<(String, Vec<&Group>)> = Vec::new();
    for g in a.groups.iter().filter(|g| kinds.contains(&g.source.kind)) {
        let l = group_label(a, g);
        match out.iter_mut().find(|(n, _)| *n == l) {
            Some((_, v)) => v.push(g),
            None => out.push((l, vec![g])),
        }
    }
    out.sort_by_key(|(_, gs)| {
        std::cmp::Reverse(gs.iter().map(|g| g.rss_bytes + g.swap_bytes).sum::<u64>())
    });
    out
}

impl Apps {
    pub fn new(ctx: &Rc<Ctx>) -> Rc<Self> {
        let body = vbox(0, &[]);
        let head = kit::section(
            "打开的应用",
            "桌面应用, 编辑器和 Agent, 子进程合在一起算",
            None,
        );
        body.append(&head.root);
        let list = vbox(0, &["lst"]);
        body.append(&list);
        let others = kit::section("终端和容器", "在终端或容器里跑的程序", None);
        others.root.set_margin_top(22);
        body.append(&others.root);
        let other_list = vbox(0, &["lst"]);
        body.append(&other_list);
        Rc::new(Self {
            ctx: ctx.clone(),
            root: kit::scroller(&body),
            head,
            list,
            others,
            other_list,
            built: RefCell::new((String::new(), None)),
        })
    }
}

impl Page for Apps {
    fn id(&self) -> &'static str {
        "apps"
    }
    fn root(&self) -> gtk::Widget {
        self.root.clone().upcast()
    }
    fn head(&self, _m: &Model) -> Head {
        Head {
            kick: "APPS · アプリ",
            title: "应用",
            desc: "按应用合计, 数字和进程页的按应用一致".into(),
        }
    }
    fn needs_hx(&self) -> bool {
        true
    }
    fn update(&self, m: &Model) {
        let Some(h) = &m.hx else {
            return;
        };
        let a = &h.analysis;
        let apps = merged(a, &[SourceKind::App, SourceKind::Ide, SourceKind::Agent]);
        let rest = merged(a, &[SourceKind::Terminal, SourceKind::Container]);
        let key: String = apps
            .iter()
            .chain(&rest)
            .map(|(n, _)| n.as_str())
            .collect::<Vec<_>>()
            .join("|");
        {
            let mut b = self.built.borrow_mut();
            if b.0 == key && b.1.is_some_and(|t| t.elapsed().as_secs() < 10) {
                return;
            }
            *b = (key, Some(Instant::now()));
        }
        set(&self.head.count, &apps.len().to_string());
        set(&self.others.count, &rest.len().to_string());
        for (list, items) in [(&self.list, &apps), (&self.other_list, &rest)] {
            kit::clear(list);
            if items.is_empty() {
                let r = vbox(0, &["row"]);
                r.append(&label("现在没有", &["t3", "fs13"]));
                list.append(&r);
            }
            for (name, gs) in items.iter().take(40) {
                list.append(&group_row(&self.ctx, a, gs, name));
            }
        }
    }
}
