//! 可清理: cleanup suggestions merged by rule, picked with checks, removed to the trash after a confirm

use std::cell::RefCell;
use std::collections::{BTreeSet, HashSet};
use std::path::PathBuf;
use std::rc::{Rc, Weak};

use adw::prelude::*;
use gtk::glib;

use crate::hx::format::bytes;
use crate::hx::storage::clean::{self, Env, Mode};
use crate::hx::storage::rules::Risk;
use crate::hx::storage::suggest::Suggestion;
use crate::ui::dialogs;
use crate::ui::kit::{self, Glyph, hbox, label, set, vbox};
use crate::ui::mascot::Mood;
use crate::ui::model::Ctx;

const SHOWN: usize = 14;

pub struct Clean {
    ctx: Rc<Ctx>,
    pub root: gtk::Box,
    head: kit::Section,
    list: gtk::Box,
    picked_l: gtk::Label,
    go: gtk::Button,
    items: RefCell<Vec<Suggestion>>,
    picked: RefCell<BTreeSet<&'static str>>,
    open: RefCell<HashSet<&'static str>>,
    on_done: RefCell<Option<Rc<dyn Fn()>>>,
    me: RefCell<Weak<Self>>,
}

/// Suggestions of one rule, biggest rules first
fn by_rule(items: &[Suggestion]) -> Vec<(&'static str, Vec<&Suggestion>)> {
    let mut out: Vec<(&'static str, Vec<&Suggestion>)> = Vec::new();
    for s in items.iter().filter(|s| !s.info_only) {
        match out.iter_mut().find(|(r, _)| *r == s.rule) {
            Some((_, v)) => v.push(s),
            None => out.push((s.rule, vec![s])),
        }
    }
    out.sort_by_key(|(_, v)| std::cmp::Reverse(v.iter().map(|s| s.bytes).sum::<u64>()));
    out
}

fn risk_tag(s: &Suggestion) -> gtk::Label {
    match (s.risk, s.regenerable) {
        (Risk::High, _) => kit::tag("需要管理员", ""),
        (_, true) => kit::tag("会自己回来", ""),
        (_, false) => kit::tag("删了不会回来", "bad"),
    }
}

impl Clean {
    pub fn new(ctx: &Rc<Ctx>) -> Rc<Self> {
        let root = vbox(0, &[]);
        root.set_vexpand(true);
        let head = kit::section("可清理", "按规则表找到的缓存和残留", None);
        root.append(&head.root);
        let card = kit::card(&["clean"]);
        card.set_vexpand(true);
        let list = vbox(0, &[]);
        card.append(&kit::scroller(&list));
        let bar = hbox(12, &["cbar"]);
        let picked_l = label("", &[]);
        picked_l.set_use_markup(true);
        bar.append(&picked_l);
        bar.append(&label("移到回收站, 可以找回", &["t3", "fs12"]));
        bar.append(&kit::spacer());
        let go = kit::glyph_btn(Glyph::Trash, "清理所选", &["pri", "sm"]);
        bar.append(&go);
        card.append(&bar);
        root.append(&card);
        let this = Rc::new(Self {
            ctx: ctx.clone(),
            root,
            head,
            list,
            picked_l,
            go,
            items: RefCell::new(Vec::new()),
            picked: RefCell::new(BTreeSet::new()),
            open: RefCell::new(HashSet::new()),
            on_done: RefCell::new(None),
            me: RefCell::new(Weak::new()),
        });
        *this.me.borrow_mut() = Rc::downgrade(&this);
        let w = Rc::downgrade(&this);
        this.go.connect_clicked(move |_| {
            if let Some(c) = w.upgrade() {
                c.confirm();
            }
        });
        this
    }

    pub fn set_on_done(&self, f: Rc<dyn Fn()>) {
        *self.on_done.borrow_mut() = Some(f);
    }

    pub fn loading(&self) {
        kit::clear(&self.list);
        let l = label("扫描完就列出来", &["t3", "fs13"]);
        l.set_margin_top(16);
        l.set_margin_start(16);
        self.list.append(&l);
        self.go.set_sensitive(false);
    }

    pub fn clear(&self) {
        self.items.borrow_mut().clear();
        self.picked.borrow_mut().clear();
        kit::clear(&self.list);
    }

    pub fn set(self: &Rc<Self>, items: Vec<Suggestion>) {
        *self.items.borrow_mut() = items;
        self.picked.borrow_mut().clear();
        if let Some((r, _)) = by_rule(&self.items.borrow()).first() {
            self.open.borrow_mut().insert(r);
        }
        self.render();
    }

    fn picked_items(&self) -> Vec<Suggestion> {
        let p = self.picked.borrow();
        self.items
            .borrow()
            .iter()
            .filter(|s| !s.info_only && p.contains(s.rule))
            .cloned()
            .collect()
    }

    fn render(self: &Rc<Self>) {
        kit::clear(&self.list);
        let items = self.items.borrow();
        let groups = by_rule(&items);
        let total: u64 = groups
            .iter()
            .flat_map(|(_, v)| v.iter().map(|s| s.bytes))
            .sum();
        set(&self.head.count, &groups.len().to_string());
        set(
            &self.head.desc,
            &format!("按规则表找到的缓存和残留, 合计 {}", bytes(total)),
        );
        if groups.is_empty() {
            let l = label("没找到能安全清掉的东西", &["t3", "fs13"]);
            l.set_margin_top(16);
            l.set_margin_start(16);
            self.list.append(&l);
        }
        for (rule, v) in groups.iter().take(SHOWN) {
            let s = v[0];
            let open = self.open.borrow().contains(rule);
            let r = hbox(12, &["cr"]);
            let cb = gtk::CheckButton::new();
            cb.add_css_class("cb");
            cb.set_active(self.picked.borrow().contains(rule));
            let w = Rc::downgrade(self);
            let rr: &'static str = rule;
            cb.connect_toggled(move |b| {
                if let Some(c) = w.upgrade() {
                    if b.is_active() {
                        c.picked.borrow_mut().insert(rr);
                    } else {
                        c.picked.borrow_mut().remove(rr);
                    }
                    c.update_bar();
                }
            });
            r.append(&cb);
            let col = vbox(1, &[]);
            col.set_hexpand(true);
            let t = hbox(8, &["t"]);
            t.append(&label(s.title, &[]));
            if v.len() > 1 {
                t.append(&label(&format!("{} 处", v.len()), &["mono", "t3", "fs12"]));
            }
            t.append(&risk_tag(s));
            col.append(&t);
            col.append(&kit::elabel(s.what, &["s"]));
            r.append(&col);
            r.append(&label(
                &bytes(v.iter().map(|s| s.bytes).sum()),
                &["val", "mono"],
            ));
            let chev = kit::chevron(14);
            kit::set_open(&chev, open);
            r.append(&chev);
            let w = Rc::downgrade(self);
            kit::on_click(&col, move || {
                if let Some(c) = w.upgrade() {
                    {
                        let mut o = c.open.borrow_mut();
                        if !o.remove(rr) {
                            o.insert(rr);
                        }
                    }
                    c.render();
                }
            });
            self.list.append(&r);
            if open {
                let paths = vbox(4, &["paths"]);
                let home = std::env::var("HOME").unwrap_or_default();
                for it in v.iter().take(4) {
                    let p = hbox(8, &[]);
                    let ps = it.path.to_string_lossy();
                    let shown = match ps.strip_prefix(&home) {
                        Some(rest) if !home.is_empty() => format!("~{rest}"),
                        _ => ps.into_owned(),
                    };
                    let pl = kit::elabel(&shown, &["mono", "fs11"]);
                    pl.set_ellipsize(gtk::pango::EllipsizeMode::Middle);
                    p.append(&pl);
                    p.append(&label(&bytes(it.bytes), &["mono", "fs11"]));
                    paths.append(&p);
                }
                if v.len() > 4 {
                    paths.append(&label(&format!("还有 {} 处", v.len() - 4), &["t3"]));
                }
                self.list.append(&paths);
            }
        }
        drop(items);
        self.update_bar();
    }

    fn update_bar(&self) {
        let items = self.picked_items();
        let total: u64 = items.iter().map(|s| s.bytes).sum();
        let n = self.picked.borrow().len();
        let text = format!(
            "已选 {n} 项 · <span font_family=\"monospace\" weight=\"bold\">{}</span>",
            bytes(total)
        );
        if self.picked_l.label() != text {
            self.picked_l.set_markup(&text);
        }
        self.go.set_sensitive(n > 0);
    }

    pub fn demo_confirm(self: &Rc<Self>) {
        let rules: Vec<&'static str> = by_rule(&self.items.borrow())
            .iter()
            .take(3)
            .map(|(r, _)| *r)
            .collect();
        self.picked.borrow_mut().extend(rules);
        self.render();
        self.confirm();
    }

    fn confirm(self: &Rc<Self>) {
        let items = self.picked_items();
        if items.is_empty() {
            return;
        }
        let total: u64 = items.iter().map(|s| s.bytes).sum();
        let groups = by_rule(&items);
        let d = dialogs::open(
            &self.ctx,
            Mood::Worried,
            500,
            "CLEAN · おそうじ",
            &format!("清理这 {} 项?", groups.len()),
            &format!(
                "{} 处, 合计 <span font_family=\"monospace\" weight=\"bold\">{}</span>; 默认移到回收站, 可以找回",
                items.len(),
                bytes(total)
            ),
        );
        let list = vbox(0, &["klist"]);
        for (i, (_, v)) in groups.iter().take(6).enumerate() {
            let r = hbox(12, &["kr2"]);
            if i + 1 == groups.len().min(6) {
                r.add_css_class("end");
            }
            let col = vbox(0, &[]);
            col.set_hexpand(true);
            col.append(&kit::elabel(v[0].title, &["b6", "fs13"]));
            col.append(&kit::elabel(
                &format!("{} 处 · {}", v.len(), v[0].what),
                &["fs11", "t3"],
            ));
            r.append(&col);
            r.append(&risk_tag(v[0]));
            r.append(&label(
                &bytes(v.iter().map(|s| s.bytes).sum()),
                &["mono", "b6", "fs12"],
            ));
            list.append(&r);
        }
        d.body.append(&list);
        let perm_ok = items.iter().all(|s| s.permanent_ok);
        let perm = gtk::CheckButton::with_label("直接永久删除, 不进回收站");
        perm.add_css_class("cb");
        perm.add_css_class("t2");
        perm.set_margin_top(14);
        perm.set_sensitive(perm_ok);
        d.body.append(&perm);
        let note = label(
            "每一项删除前再按安全规则核对一次; 每次删除都记在 ~/.local/state/hx-top/clean.log",
            &["fs12", "t3"],
        );
        note.set_wrap(true);
        note.set_margin_top(10);
        d.body.append(&note);
        let cancel = kit::btn("取消", &["gh"]);
        let go = kit::glyph_btn(Glyph::Trash, "移到回收站", &["pri"]);
        d.acts.append(&cancel);
        d.acts.append(&go);
        let gl = go.clone();
        perm.connect_toggled(move |b| {
            let (t, add, rm) = if b.is_active() {
                ("永久删除", "dan", "pri")
            } else {
                ("移到回收站", "pri", "dan")
            };
            kit::set_btn_text(&gl, t);
            gl.remove_css_class(rm);
            gl.add_css_class(add);
        });
        let dd = d.clone();
        cancel.connect_clicked(move |_| dd.close());
        let w = Rc::downgrade(self);
        let dd = d.clone();
        go.connect_clicked(move |_| {
            dd.close();
            let mode = if perm.is_active() {
                Mode::Permanent
            } else {
                Mode::Trash
            };
            if let Some(c) = w.upgrade() {
                c.run(items.clone(), mode);
            }
        });
    }

    fn run(self: &Rc<Self>, items: Vec<Suggestion>, mode: Mode) {
        self.go.set_sensitive(false);
        let w = Rc::downgrade(self);
        glib::spawn_future_local(async move {
            let report = gtk::gio::spawn_blocking(move || {
                Env::from_system().map(|env| clean::clean(&items, mode, &env))
            })
            .await
            .ok()
            .flatten();
            let Some(c) = w.upgrade() else {
                return;
            };
            let Some(report) = report else {
                c.ctx.toast("读不到主目录, 没动");
                return;
            };
            let verb = match mode {
                Mode::Trash => "移到回收站",
                Mode::Permanent => "永久删除",
            };
            let mut text = format!(
                "{verb} {} 项, 共 {}",
                report.removed.len(),
                bytes(report.freed())
            );
            if let Some((p, why)) = report.refused.first().or(report.failed.first()) {
                text.push_str(&format!(
                    "; {} 项没动 ({}: {why})",
                    report.refused.len() + report.failed.len(),
                    p.display()
                ));
            }
            c.ctx.toast(&text);
            let gone: HashSet<&PathBuf> = report.removed.iter().map(|r| &r.path).collect();
            c.items.borrow_mut().retain(|s| !gone.contains(&s.path));
            c.picked.borrow_mut().clear();
            c.render();
            if let Some(f) = c.on_done.borrow().clone() {
                f();
            }
        });
        let _ = &self.me;
    }
}
