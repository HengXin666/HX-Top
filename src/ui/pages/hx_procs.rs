//! Processes page: one card per group that opens onto its processes, a details pane for the
//! selected one, three groupings and a search by name, command line, pid or port

use std::cell::{Cell, RefCell};
use std::collections::HashMap;
use std::rc::Rc;
use std::time::{Duration, Instant};

use adw::prelude::*;
use gtk::glib;

use crate::hx::Analysis;
use crate::hx::format::bytes;
use crate::ui::hx_tiles::{monogram, tile};
use crate::ui::widgets::fold;

use super::hx_overview_parts::set_if_changed;
use super::hx_page::ResHxPage;
use super::hx_procs_detail::Detail;
use super::hx_procs_model::{GroupModel, Mode, build, cpu_of, hm};
use super::hx_render::HxData;

const MAX_KIDS: usize = 40;
/// The card order follows memory at most this often, so cards do not jump under the pointer
const REORDER_EVERY: Duration = Duration::from_secs(15);

fn label(text: &str, class: &str, xalign: f32) -> gtk::Label {
    let l = gtk::Label::new(Some(text));
    l.set_xalign(xalign);
    l.add_css_class(class);
    l
}

struct Kid {
    pid: i32,
    start: u64,
    row: gtk::Box,
    cpu: gtk::Label,
    mem: gtk::Label,
    up: gtk::Label,
    end: gtk::Button,
}

struct Card {
    root: gtk::Box,
    head: gtk::Box,
    sub: gtk::Label,
    cpu: gtk::Label,
    mem: gtk::Label,
    chevron: gtk::Image,
    kids_box: gtk::Box,
    kids: RefCell<Vec<Kid>>,
    open: Cell<bool>,
}

pub struct ProcsView {
    pub root: gtk::Box,
    /// the grouping switch; shown in the page header
    pub seg: gtk::Box,
    mode: Cell<Mode>,
    list: gtk::Box,
    cards: RefCell<HashMap<String, Rc<Card>>>,
    order: RefCell<Vec<String>>,
    ordered_at: Cell<Option<Instant>>,
    detail: Detail,
    query: RefCell<String>,
    latest: RefCell<Option<Rc<HxData>>>,
    page: RefCell<glib::WeakRef<ResHxPage>>,
}

impl ProcsView {
    pub fn new() -> Rc<Self> {
        let root = gtk::Box::new(gtk::Orientation::Horizontal, 16);
        root.add_css_class("hx-page-content");
        let list = gtk::Box::new(gtk::Orientation::Vertical, 10);
        list.set_margin_end(4);
        let scroll = gtk::ScrolledWindow::builder()
            .hscrollbar_policy(gtk::PolicyType::Never)
            .child(&list)
            .hexpand(true)
            .vexpand(true)
            .build();
        let detail = Detail::new();
        root.append(&scroll);
        root.append(&detail.root);

        let seg = gtk::Box::new(gtk::Orientation::Horizontal, 0);
        seg.add_css_class("hx-seg");
        seg.set_valign(gtk::Align::Center);
        let view = Rc::new(Self {
            root,
            seg: seg.clone(),
            mode: Cell::default(),
            list,
            cards: RefCell::default(),
            order: RefCell::default(),
            ordered_at: Cell::default(),
            detail,
            query: RefCell::default(),
            latest: RefCell::default(),
            page: RefCell::default(),
        });
        let mut first: Option<gtk::ToggleButton> = None;
        for (text, mode) in [
            ("按来源", Mode::Origin),
            ("按应用", Mode::App),
            ("平铺", Mode::Flat),
        ] {
            let b = gtk::ToggleButton::with_label(text);
            b.set_group(first.as_ref());
            if first.is_none() {
                b.set_active(true);
                first = Some(b.clone());
            }
            let weak = Rc::downgrade(&view);
            b.connect_toggled(move |b| {
                if let (true, Some(v)) = (b.is_active(), weak.upgrade()) {
                    v.mode.set(mode);
                    v.refresh(true);
                }
            });
            seg.append(&b);
        }
        let weak = Rc::downgrade(&view);
        view.detail.copy.connect_clicked(move |_| {
            if let Some(v) = weak.upgrade() {
                if let Some(page) = v.page.borrow().upgrade() {
                    v.detail.copy_command(&page);
                }
            }
        });
        let weak = Rc::downgrade(&view);
        view.detail.end.connect_clicked(move |_| {
            if let Some(v) = weak.upgrade() {
                v.end_selected();
            }
        });
        view
    }

    fn end_selected(&self) {
        let (Some(page), Some(data)) = (self.page.borrow().upgrade(), self.latest.borrow().clone())
        else {
            return;
        };
        self.detail.end_shown(&page, &data.analysis);
    }

    pub fn set_query(self: &Rc<Self>, text: &str) {
        let q = text.trim().to_lowercase();
        if *self.query.borrow() != q {
            *self.query.borrow_mut() = q;
            self.refresh(true);
        }
    }

    fn refresh(self: &Rc<Self>, force: bool) {
        if force {
            self.order.borrow_mut().clear();
        }
        if let (Some(page), Some(data)) =
            (self.page.borrow().upgrade(), self.latest.borrow().clone())
        {
            self.apply(&page, &data);
        }
    }

    pub fn apply(self: &Rc<Self>, page: &ResHxPage, data: &Rc<HxData>) {
        *self.page.borrow_mut() = page.downgrade();
        *self.latest.borrow_mut() = Some(data.clone());
        let a = &data.analysis;
        let q = self.query.borrow().clone();
        let models = build(a, self.mode.get(), &q);
        let keys: Vec<String> = models.iter().map(|m| m.key.clone()).collect();
        let due = self.order.borrow().is_empty()
            || self
                .ordered_at
                .get()
                .is_none_or(|t| t.elapsed() >= REORDER_EVERY);
        if *self.order.borrow() != keys && due {
            while let Some(c) = self.list.first_child() {
                self.list.remove(&c);
            }
            let mut cards = self.cards.borrow_mut();
            cards.retain(|k, _| keys.contains(k));
            for m in &models {
                let card = cards
                    .entry(m.key.clone())
                    .or_insert_with(|| self.card(m))
                    .clone();
                self.list.append(&card.root);
            }
            *self.order.borrow_mut() = keys;
            self.ordered_at.set(Some(Instant::now()));
        }
        // headless screenshots: open the first card and select its second process
        if std::env::var_os("HX_TOP_PROCS_DEMO").is_some() && self.detail.shown.get().is_none() {
            if let Some(m) = models.first() {
                if let Some(card) = self.cards.borrow().get(&m.key) {
                    card.open.set(true);
                }
                if let Some(pid) = m.pids.get(1).or(m.pids.first()) {
                    self.detail
                        .show(a, *pid, a.snap.procs[pid].info.start_ticks);
                }
            }
        }
        let flat = self.mode.get() == Mode::Flat;
        for m in &models {
            let Some(card) = self.cards.borrow().get(&m.key).cloned() else {
                continue;
            };
            set_if_changed(&card.sub, &m.sub);
            set_if_changed(&card.cpu, &format!("CPU {:.1}%", m.cpu));
            set_if_changed(&card.mem, &bytes(m.mem));
            card.head.set_visible(!flat);
            // a search opens every card with a match, without remembering it
            let open = flat || !q.is_empty() || card.open.get();
            card.chevron.set_icon_name(Some(if open {
                "go-down-symbolic"
            } else {
                "go-next-symbolic"
            }));
            card.kids_box.set_visible(open);
            if open {
                self.fill_kids(&card, a, &m.pids, flat);
            } else if !card.kids.borrow().is_empty() {
                while let Some(c) = card.kids_box.first_child() {
                    card.kids_box.remove(&c);
                }
                card.kids.borrow_mut().clear();
            }
        }
        if let Some((pid, start)) = self.detail.shown.get() {
            self.detail.show(a, pid, start);
        }
    }

    fn card(self: &Rc<Self>, m: &GroupModel) -> Rc<Card> {
        let root = gtk::Box::new(gtk::Orientation::Vertical, 0);
        root.add_css_class("card");
        let head = gtk::Box::new(gtk::Orientation::Horizontal, 14);
        head.add_css_class("hx-group-head");
        let hints: Vec<&str> = m.hints.iter().map(String::as_str).collect();
        head.append(&tile(&hints, &monogram(&m.name, 1), 40));
        let names = gtk::Box::new(gtk::Orientation::Vertical, 0);
        names.set_hexpand(true);
        names.set_valign(gtk::Align::Center);
        let name = label(&m.name, "hx-group-name", 0.0);
        name.set_ellipsize(gtk::pango::EllipsizeMode::End);
        let sub = label("", "hx-meta", 0.0);
        sub.set_ellipsize(gtk::pango::EllipsizeMode::End);
        names.append(&name);
        names.append(&sub);
        let cpu = label("", "hx-group-cpu", 1.0);
        cpu.set_width_chars(10);
        let mem = label("", "hx-group-mem", 1.0);
        mem.set_width_chars(8);
        let chevron = gtk::Image::from_icon_name("go-next-symbolic");
        chevron.add_css_class("hx-faint");
        head.append(&names);
        head.append(&cpu);
        head.append(&mem);
        head.append(&chevron);
        let kids_box = gtk::Box::new(gtk::Orientation::Vertical, 0);
        kids_box.set_margin_bottom(8);
        root.append(&head);
        root.append(&kids_box);
        let fold_key = format!("procs/{}", m.key);
        let card = Rc::new(Card {
            root,
            head: head.clone(),
            sub,
            cpu,
            mem,
            chevron,
            kids_box,
            kids: RefCell::default(),
            open: Cell::new(fold::is_open(&fold_key, false)),
        });
        let click = gtk::GestureClick::new();
        let (weak, c) = (Rc::downgrade(self), Rc::downgrade(&card));
        click.connect_released(move |_, _, _, _| {
            let (Some(v), Some(card)) = (weak.upgrade(), c.upgrade()) else {
                return;
            };
            let open = !card.open.get();
            card.open.set(open);
            fold::remember(&fold_key, open);
            v.refresh(false);
        });
        head.add_controller(click);
        head.set_cursor_from_name(Some("pointer"));
        card
    }

    fn fill_kids(self: &Rc<Self>, card: &Card, a: &Analysis, pids: &[i32], flat: bool) {
        let shown: Vec<i32> = pids
            .iter()
            .take(MAX_KIDS.max(if flat { pids.len() } else { 0 }))
            .copied()
            .collect();
        let same = card
            .kids
            .borrow()
            .iter()
            .map(|k| k.pid)
            .eq(shown.iter().copied());
        if !same {
            while let Some(c) = card.kids_box.first_child() {
                card.kids_box.remove(&c);
            }
            let kids: Vec<Kid> = shown.iter().map(|pid| self.kid(a, *pid, flat)).collect();
            for k in &kids {
                card.kids_box.append(&k.row);
            }
            if pids.len() > shown.len() {
                let more = label(
                    &format!("还有 {} 个较小的进程", pids.len() - shown.len()),
                    "hx-meta",
                    0.0,
                );
                more.add_css_class("hx-kid");
                card.kids_box.append(&more);
            }
            *card.kids.borrow_mut() = kids;
        }
        let selected = self.detail.shown.get();
        for k in card.kids.borrow().iter() {
            let Some(p) = a.snap.procs.get(&k.pid) else {
                continue;
            };
            set_if_changed(&k.cpu, &format!("{:.1}%", cpu_of(a, k.pid)));
            set_if_changed(&k.mem, &bytes(p.mem_bytes()));
            set_if_changed(&k.up, &hm(p.age_secs));
            let on = selected == Some((k.pid, k.start));
            if on {
                k.row.add_css_class("hx-selected");
            } else {
                k.row.remove_css_class("hx-selected");
            }
            k.up.set_visible(!on);
            k.end.set_visible(on);
        }
    }

    fn kid(self: &Rc<Self>, a: &Analysis, pid: i32, flat: bool) -> Kid {
        let p = &a.snap.procs[&pid];
        let attr = &a.attrs[&pid];
        let row = gtk::Box::new(gtk::Orientation::Horizontal, 12);
        row.add_css_class("hx-kid");
        if flat {
            row.add_css_class("hx-flat");
        }
        let names = gtk::Box::new(gtk::Orientation::Vertical, 0);
        names.set_hexpand(true);
        let name = label(p.info.exe_name(), "hx-kid-name", 0.0);
        name.set_ellipsize(gtk::pango::EllipsizeMode::End);
        let what = attr
            .rule
            .map(|r| r.title.to_string())
            .unwrap_or_else(|| attr.source.kind.label().to_string());
        let sub = label(&format!("{what} · {pid}"), "hx-meta", 0.0);
        sub.set_ellipsize(gtk::pango::EllipsizeMode::End);
        names.append(&name);
        names.append(&sub);
        let cpu = label("", "hx-kid-num", 1.0);
        cpu.set_width_chars(7);
        let mem = label("", "hx-kid-mem", 1.0);
        mem.set_width_chars(8);
        let right = gtk::Box::new(gtk::Orientation::Horizontal, 0);
        right.set_size_request(64, -1);
        right.set_halign(gtk::Align::End);
        let up = label("", "hx-kid-num", 1.0);
        up.set_hexpand(true);
        let end = gtk::Button::with_label("结束");
        end.add_css_class("hx-round");
        end.add_css_class("hx-hot");
        end.set_halign(gtk::Align::End);
        end.set_hexpand(true);
        end.set_valign(gtk::Align::Center);
        end.set_visible(false);
        right.append(&up);
        right.append(&end);
        row.append(&names);
        row.append(&cpu);
        row.append(&mem);
        row.append(&right);
        let start = p.info.start_ticks;
        let weak = Rc::downgrade(self);
        end.connect_clicked(move |_| {
            if let Some(v) = weak.upgrade() {
                v.end_selected();
            }
        });
        let click = gtk::GestureClick::new();
        let weak = Rc::downgrade(self);
        click.connect_released(move |_, _, _, _| {
            if let Some(v) = weak.upgrade() {
                if let Some(data) = v.latest.borrow().clone() {
                    v.detail.show(&data.analysis, pid, start);
                }
                v.refresh(false);
            }
        });
        row.add_controller(click);
        Kid {
            pid,
            start,
            row,
            cpu,
            mem,
            up,
            end,
        }
    }
}

impl std::fmt::Debug for ProcsView {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        f.write_str("ProcsView")
    }
}
