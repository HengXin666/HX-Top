//! A device page: switch between devices of one kind, the big chart with the stat grid, a list and the info box

use std::cell::{Cell, RefCell};
use std::rc::{Rc, Weak};

use adw::prelude::*;

use super::overview::{BigChart, Cell as StatCell, grid};
use super::{Head, Page};
use crate::hx::devices::Info;
use crate::ui::chart::Line;
use crate::ui::kit::{self, hbox, label, set, vbox};
use crate::ui::model::{Ctx, Model};
use crate::ui::palette::Tone;

pub struct Stat {
    pub key: &'static str,
    pub value: String,
    pub unit: String,
    pub sub: String,
    pub bad: bool,
}

pub fn stat(
    key: &'static str,
    value: impl Into<String>,
    unit: impl Into<String>,
    sub: impl Into<String>,
) -> Stat {
    Stat {
        key,
        value: value.into(),
        unit: unit.into(),
        sub: sub.into(),
        bad: false,
    }
}

pub struct Item {
    pub name: String,
    pub sub: String,
    pub value: String,
    pub frac: f64,
}

/// What a kind of device supplies to its page
/// The chart lines and the top of their scale
pub type Lines = (Vec<Line>, Option<f64>);

pub struct Spec {
    pub id: &'static str,
    pub kick: &'static str,
    pub title: &'static str,
    pub legend: &'static [(&'static str, &'static str)],
    pub axis: &'static str,
    pub list_title: &'static str,
    pub list_desc: &'static str,
    /// Names of the devices of this kind, for the switch
    pub names: fn(&Model) -> Vec<String>,
    pub desc: fn(&Model, usize) -> String,
    pub lines: fn(&Model, usize) -> Lines,
    pub big: fn(&Model, usize) -> (String, String),
    pub stats: fn(&Model, usize) -> Vec<Stat>,
    pub items: fn(&Model, usize) -> Vec<Item>,
    pub info: fn(&Model, usize) -> Info,
}

pub struct DevicePage {
    spec: Spec,
    root: gtk::ScrolledWindow,
    seg: gtk::Box,
    seg_names: RefCell<Vec<String>>,
    index: Cell<usize>,
    big: BigChart,
    cells: Vec<StatCell>,
    list_head: kit::Section,
    list: gtk::Box,
    info: gtk::Box,
    info_key: RefCell<String>,
    lines_key: RefCell<String>,
    ctx: Rc<Ctx>,
    me: RefCell<Weak<Self>>,
}

impl DevicePage {
    pub fn new(ctx: &Rc<Ctx>, spec: Spec) -> Rc<Self> {
        let page = vbox(0, &[]);
        page.append(&kit::section("占用", "每秒采样, 窗口在后台时降频", None).root);
        let row = hbox(16, &[]);
        let big = BigChart::new(ctx, Vec::new(), Some(100.0), spec.legend, 150, spec.axis);
        row.append(&big.root);
        let cells: Vec<StatCell> = (0..6).map(|_| StatCell::new("")).collect();
        row.append(&grid(&cells.iter().collect::<Vec<_>>()));
        page.append(&row);
        let low = hbox(28, &[]);
        low.set_margin_top(22);
        let left = vbox(0, &[]);
        left.set_hexpand(true);
        let list_head = kit::section(spec.list_title, spec.list_desc, None);
        left.append(&list_head.root);
        let list = vbox(0, &[]);
        left.append(&list);
        low.append(&left);
        let right = vbox(0, &[]);
        right.set_hexpand(true);
        right.append(&kit::section("信息", "读不到的项写明原因", None).root);
        let info = vbox(0, &["card"]);
        right.append(&info);
        low.append(&right);
        page.append(&low);
        let this = Rc::new(Self {
            spec,
            root: kit::scroller(&page),
            seg: hbox(0, &["seg"]),
            seg_names: RefCell::new(Vec::new()),
            index: Cell::new(0),
            big,
            cells,
            list_head,
            list,
            info,
            info_key: RefCell::new(String::new()),
            lines_key: RefCell::new(String::new()),
            ctx: ctx.clone(),
            me: RefCell::new(Weak::new()),
        });
        *this.me.borrow_mut() = Rc::downgrade(&this);
        this
    }

    fn switch(&self, m: &Model, names: Vec<String>) {
        if *self.seg_names.borrow() == names {
            return;
        }
        if self.seg_names.borrow().is_empty() && self.spec.id == "gpu" {
            // open on the GPU that reports the most, usually the discrete one
            let best = m
                .dev
                .gpus
                .iter()
                .enumerate()
                .max_by_key(|(_, g)| (g.usage.is_some(), g.vram_total.unwrap_or(0)))
                .map_or(0, |(i, _)| i);
            self.index.set(best);
        }
        kit::clear(&self.seg);
        let mut first: Option<gtk::ToggleButton> = None;
        for (i, n) in names.iter().enumerate() {
            let b = gtk::ToggleButton::with_label(n);
            b.add_css_class("seg-b");
            match &first {
                Some(f) => b.set_group(Some(f)),
                None => first = Some(b.clone()),
            }
            b.set_active(i == self.index.get());
            let w = self.me.borrow().clone();
            b.connect_toggled(move |b| {
                if let (true, Some(p)) = (b.is_active(), w.upgrade()) {
                    p.index.set(i);
                    p.info_key.borrow_mut().clear();
                    let m = p.ctx.model.borrow();
                    p.update(&m);
                }
            });
            self.seg.append(&b);
        }
        self.seg.set_visible(names.len() > 1);
        *self.seg_names.borrow_mut() = names;
    }
}

impl Page for DevicePage {
    fn id(&self) -> &'static str {
        self.spec.id
    }
    fn root(&self) -> gtk::Widget {
        self.root.clone().upcast()
    }
    fn head(&self, m: &Model) -> Head {
        let n = (self.spec.names)(m).len();
        let desc = if n == 0 {
            "没有找到这类设备".into()
        } else {
            (self.spec.desc)(m, self.index.get().min(n - 1))
        };
        Head {
            kick: self.spec.kick,
            title: self.spec.title,
            desc,
        }
    }
    fn extra(&self) -> Option<gtk::Widget> {
        Some(self.seg.clone().upcast())
    }
    fn update(&self, m: &Model) {
        let names = (self.spec.names)(m);
        self.switch(m, names.clone());
        if names.is_empty() {
            return;
        }
        let i = self.index.get().min(names.len() - 1);
        let (lines, max) = (self.spec.lines)(m, i);
        let key: String = lines.iter().map(|l| l.key.as_str()).collect();
        if *self.lines_key.borrow() != key {
            *self.lines_key.borrow_mut() = key;
            self.big.chart.max.set(max);
            self.big.chart.set_lines(lines);
        }
        let (v, cap) = (self.spec.big)(m, i);
        set(&self.big.value, &v);
        if self.big.caption.label() != cap {
            self.big.caption.set_markup(&cap);
        }
        self.big.chart.redraw();
        for (c, s) in self.cells.iter().zip((self.spec.stats)(m, i)) {
            set(&c.key, s.key);
            c.set(&s.value, &s.unit, &s.sub, s.bad);
        }
        let items = (self.spec.items)(m, i);
        set(&self.list_head.count, &items.len().to_string());
        kit::clear(&self.list);
        for (j, it) in items.iter().enumerate() {
            let r = hbox(12, &["trow"]);
            let col = vbox(6, &[]);
            col.set_hexpand(true);
            let line = hbox(8, &[]);
            line.append(&label(&it.name, &["tn"]));
            line.append(&kit::elabel(&it.sub, &["tk"]));
            line.append(&label(&it.value, &["val", "mono"]));
            col.append(&line);
            let meter = kit::Meter::new(4);
            meter.set(it.frac, if j == 0 { Tone::Accent } else { Tone::Neutral });
            col.append(&meter.area);
            r.append(&col);
            self.list.append(&r);
        }
        let info = (self.spec.info)(m, i);
        let ikey: String = info.iter().map(|(k, v)| format!("{k}{v}")).collect();
        if *self.info_key.borrow() != ikey {
            *self.info_key.borrow_mut() = ikey;
            kit::clear(&self.info);
            let inner = vbox(0, &[]);
            inner.set_margin_start(16);
            inner.set_margin_end(16);
            for (j, (k, v)) in info.iter().enumerate() {
                let r = hbox(16, &["ir"]);
                if j + 1 == info.len() {
                    r.add_css_class("end");
                }
                r.append(&label(k, &["t3"]));
                r.append(&kit::spacer());
                let missing = v.contains("没有给出");
                let vl = label(v, if missing { &["t3"][..] } else { &[][..] });
                vl.set_ellipsize(gtk::pango::EllipsizeMode::Middle);
                vl.set_max_width_chars(36);
                if v.is_ascii() {
                    vl.add_css_class("mono");
                }
                r.append(&vl);
                inner.append(&r);
            }
            self.info.append(&inner);
        }
    }
}
