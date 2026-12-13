//! Overview metric card: icon and name with a faint value at the right, a large light numeral with
//! its unit, one faint line, and a cairo chart at the bottom (history bars or a meter)

use std::cell::RefCell;
use std::collections::VecDeque;
use std::rc::Rc;

use adw::prelude::*;

use super::hx_overview_parts::{draw_bars, draw_meter, set_if_changed};

/// Bars kept for the history charts
pub const SLOTS: usize = 48;

#[derive(Clone, Copy, PartialEq, Eq)]
pub enum Chart {
    /// History bars; true draws them pink
    Bars(bool),
    /// A meter with a line of two values under it; true fills it pink
    Meter(bool),
}

pub struct Metric {
    pub root: gtk::Box,
    right: gtk::Label,
    num: gtk::Label,
    unit: gtk::Label,
    sub: gtk::Label,
    area: gtk::DrawingArea,
    foot_left: gtk::Label,
    foot_right: gtk::Label,
    history: Rc<RefCell<VecDeque<f64>>>,
    frac: Rc<RefCell<f64>>,
}

fn faint(text: &str, xalign: f32) -> gtk::Label {
    let l = gtk::Label::new(Some(text));
    l.set_xalign(xalign);
    l.set_ellipsize(gtk::pango::EllipsizeMode::End);
    l.add_css_class("hx-metric-sub");
    l
}

impl Metric {
    pub fn new(icon: &str, label: &str, chart: Chart) -> Self {
        let root = gtk::Box::new(gtk::Orientation::Vertical, 0);
        root.add_css_class("card");
        root.add_css_class("hx-metric");
        root.set_hexpand(true);
        root.set_vexpand(false);

        let head = gtk::Box::new(gtk::Orientation::Horizontal, 8);
        head.add_css_class("hx-metric-label");
        let img = gtk::Image::from_icon_name(icon);
        img.set_pixel_size(16);
        let name = gtk::Label::new(Some(label));
        name.set_xalign(0.0);
        name.set_hexpand(true);
        let right = gtk::Label::new(None);
        right.set_xalign(1.0);
        right.add_css_class("hx-metric-right");
        head.append(&img);
        head.append(&name);
        head.append(&right);

        let line = gtk::Box::new(gtk::Orientation::Horizontal, 0);
        line.set_margin_top(6);
        let num = gtk::Label::new(Some("-"));
        num.add_css_class("hx-metric-num");
        num.set_valign(gtk::Align::End);
        let unit = gtk::Label::new(None);
        unit.add_css_class("hx-metric-unit");
        unit.set_valign(gtk::Align::End);
        line.append(&num);
        line.append(&unit);
        if chart == Chart::Meter(true) {
            num.add_css_class("hx-pink");
        }

        let sub = faint("", 0.0);

        let area = gtk::DrawingArea::new();
        let history: Rc<RefCell<VecDeque<f64>>> = Rc::default();
        let frac = Rc::new(RefCell::new(0.0));
        let foot = gtk::Box::new(gtk::Orientation::Horizontal, 8);
        let foot_left = faint("", 0.0);
        foot_left.set_hexpand(true);
        let foot_right = faint("", 1.0);
        foot.append(&foot_left);
        foot.append(&foot_right);
        match chart {
            Chart::Bars(accent) => {
                area.set_content_height(46);
                let h = history.clone();
                area.set_draw_func(move |a, cr, w, ht| {
                    let v: Vec<f64> = h.borrow().iter().copied().collect();
                    draw_bars(a, cr, w, ht, &v, SLOTS, accent);
                });
                foot.set_visible(false);
            }
            Chart::Meter(accent) => {
                area.set_content_height(8);
                let f = frac.clone();
                area.set_draw_func(move |a, cr, w, ht| {
                    draw_meter(a, cr, w, ht, *f.borrow(), accent)
                });
                foot.set_margin_top(8);
            }
        }
        let spacer = gtk::Box::new(gtk::Orientation::Vertical, 0);
        spacer.set_vexpand(true);
        spacer.set_size_request(-1, 12);

        root.append(&head);
        root.append(&line);
        root.append(&sub);
        root.append(&spacer);
        root.append(&area);
        root.append(&foot);
        Self {
            root,
            right,
            num,
            unit,
            sub,
            area,
            foot_left,
            foot_right,
            history,
            frac,
        }
    }

    pub fn set(&self, right: &str, num: &str, unit: &str, sub: &str) {
        set_if_changed(&self.right, right);
        set_if_changed(&self.num, num);
        set_if_changed(&self.unit, unit);
        set_if_changed(&self.sub, sub);
    }

    pub fn set_foot(&self, left: &str, right: &str) {
        set_if_changed(&self.foot_left, left);
        set_if_changed(&self.foot_right, right);
    }

    pub fn push(&self, v: f64) {
        let mut h = self.history.borrow_mut();
        h.push_back(v);
        while h.len() > SLOTS {
            h.pop_front();
        }
        drop(h);
        self.area.queue_draw();
    }

    pub fn set_frac(&self, v: f64) {
        if (*self.frac.borrow() - v).abs() > 0.0005 {
            *self.frac.borrow_mut() = v;
            self.area.queue_draw();
        }
    }
}
