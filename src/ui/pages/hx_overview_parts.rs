//! Building blocks of the overview page: cards, the stat strip, cairo drawings and value formats

use adw::prelude::*;

use crate::hx::format::bytes;
use crate::hx::shares::TOP_GROUPS;
use crate::ui::palette::{Rgb, Series};

const _: () = assert!(Series::ALL.len() >= TOP_GROUPS);

/// Series color of the i-th memory group as cairo floats; past the top groups, None (drawn in the text color)
pub fn group_rgb(i: usize) -> Option<(f64, f64, f64)> {
    Series::ALL
        .get(i)
        .filter(|_| i < TOP_GROUPS)
        .map(|s| unit(s.rgb(adw::StyleManager::default().is_dark())))
}

pub fn unit((r, g, b): Rgb) -> (f64, f64, f64) {
    (
        f64::from(r) / 255.0,
        f64::from(g) / 255.0,
        f64::from(b) / 255.0,
    )
}

fn set_fg(cr: &gtk::cairo::Context, fg: &gtk::gdk::RGBA, alpha: f64) {
    cr.set_source_rgba(fg.red().into(), fg.green().into(), fg.blue().into(), alpha);
}

/// Rounded rectangle path
fn rounded(cr: &gtk::cairo::Context, x: f64, y: f64, w: f64, h: f64, r: f64) {
    let r = r.min(w / 2.0).min(h / 2.0);
    let q = std::f64::consts::FRAC_PI_2;
    cr.new_sub_path();
    cr.arc(x + w - r, y + r, r, -q, 0.0);
    cr.arc(x + w - r, y + h - r, r, 0.0, q);
    cr.arc(x + r, y + h - r, r, q, 2.0 * q);
    cr.arc(x + r, y + r, r, 2.0 * q, 3.0 * q);
    cr.close_path();
}

/// HX-UI HeatCalendar: an idle core is a muted cell, a busy one mixes the accent from 25 % to 100 %;
/// cell edges sit on whole pixels so every cell and gap looks the same width
pub fn draw_heat(area: &gtk::DrawingArea, cr: &gtk::cairo::Context, w: i32, h: i32, v: &[f64]) {
    if v.is_empty() {
        return;
    }
    let (r, g, b) = unit(Series::Pink.rgb(adw::StyleManager::default().is_dark()));
    let fg = area.color();
    let gap = 3.0;
    let n = v.len() as f64;
    let step = (f64::from(w) + gap) / n;
    for (i, u) in v.iter().enumerate() {
        let u = u.clamp(0.0, 1.0);
        if u < 0.02 {
            set_fg(cr, &fg, 0.07);
        } else {
            cr.set_source_rgba(r, g, b, 0.25 + 0.75 * u);
        }
        let x0 = (i as f64 * step).round();
        let x1 = ((i + 1) as f64 * step).round() - gap;
        rounded(cr, x0, 0.0, (x1 - x0).max(1.0), f64::from(h), 3.0);
        let _ = cr.fill();
    }
}

/// A pill track; each group a segment, split by a 2 px gap
pub fn draw_bar(area: &gtk::DrawingArea, cr: &gtk::cairo::Context, w: i32, h: i32, values: &[f64]) {
    let (w, h) = (f64::from(w), f64::from(h));
    let fg = area.color();
    rounded(cr, 0.0, 0.0, w, h, h / 2.0);
    cr.clip();
    set_fg(cr, &fg, 0.07);
    let _ = cr.paint();
    let mut x = 0.0;
    for (i, frac) in values.iter().enumerate() {
        let seg = frac * w;
        if seg <= 0.0 {
            continue;
        }
        match group_rgb(i) {
            Some((r, g, b)) => cr.set_source_rgb(r, g, b),
            None => set_fg(cr, &fg, 0.28),
        }
        cr.rectangle(x, 0.0, (seg - 2.0).max(1.0), h);
        let _ = cr.fill();
        x += seg;
    }
}

/// The legend dot of the i-th memory group
pub fn legend_dot(i: usize) -> gtk::DrawingArea {
    let dot = gtk::DrawingArea::new();
    dot.set_content_width(8);
    dot.set_content_height(8);
    dot.set_valign(gtk::Align::Center);
    dot.set_draw_func(move |area, cr, w, h| {
        match group_rgb(i) {
            Some((r, g, b)) => cr.set_source_rgb(r, g, b),
            None => set_fg(cr, &area.color(), 0.28),
        }
        cr.arc(
            f64::from(w) / 2.0,
            f64::from(h) / 2.0,
            f64::from(w.min(h)) / 2.0,
            0.0,
            std::f64::consts::TAU,
        );
        let _ = cr.fill();
    });
    dot
}

/// The strip under the machine line: one cell per device, value over its name
pub struct Stats {
    pub cpu: gtk::Label,
    pub mem: gtk::Label,
    pub gpu: gtk::Label,
    pub gpu_cell: gtk::Box,
    pub disk: gtk::Label,
    pub disk_caption: gtk::Label,
    pub disk_cell: gtk::Box,
    pub procs: gtk::Label,
}

impl Stats {
    pub fn new(row: &gtk::Box) -> Self {
        let cell = |caption: &str| {
            let b = gtk::Box::new(gtk::Orientation::Vertical, 2);
            b.set_hexpand(true);
            b.add_css_class("hx-stat");
            let v = gtk::Label::new(Some("-"));
            v.set_xalign(0.0);
            v.set_ellipsize(gtk::pango::EllipsizeMode::End);
            v.add_css_class("hx-stat-value");
            let c = gtk::Label::new(Some(caption));
            c.set_xalign(0.0);
            c.set_ellipsize(gtk::pango::EllipsizeMode::End);
            c.add_css_class("hx-stat-caption");
            b.append(&v);
            b.append(&c);
            row.append(&b);
            (b, v, c)
        };
        let (_, cpu, _) = cell("处理器");
        let (_, mem, _) = cell("内存");
        let (gpu_cell, gpu, _) = cell("显卡");
        gpu_cell.set_visible(false);
        let (disk_cell, disk, disk_caption) = cell("磁盘");
        let (_, procs, _) = cell("进程");
        Self {
            cpu,
            mem,
            gpu,
            gpu_cell,
            disk,
            disk_caption,
            disk_cell,
            procs,
        }
    }
}

/// A WeChat IME style card: a 15 px heading with a meta value on its right, a hairline, then the
/// body, which takes the card's spare height so a graph in it can grow
pub fn card(title: &str) -> (gtk::Box, gtk::Box, gtk::Label) {
    let outer = gtk::Box::new(gtk::Orientation::Vertical, 0);
    outer.add_css_class("card");
    outer.add_css_class("hx-card");
    let header = gtk::Box::new(gtk::Orientation::Horizontal, 8);
    header.add_css_class("hx-card-head");
    let heading = gtk::Label::new(Some(title));
    heading.set_xalign(0.0);
    heading.set_hexpand(true);
    heading.add_css_class("hx-card-title");
    let meta = gtk::Label::new(None);
    meta.set_xalign(1.0);
    meta.set_ellipsize(gtk::pango::EllipsizeMode::Start);
    meta.add_css_class("hx-meta");
    header.append(&heading);
    header.append(&meta);
    let body = gtk::Box::new(gtk::Orientation::Vertical, 8);
    body.set_vexpand(true);
    body.add_css_class("hx-card-body");
    outer.append(&header);
    outer.append(&gtk::Separator::new(gtk::Orientation::Horizontal));
    outer.append(&body);
    (outer, body, meta)
}

pub fn set_if_changed(label: &gtk::Label, text: &str) {
    if label.text().as_str() != text {
        label.set_text(text);
    }
}

/// A size whose number and unit never wrap onto separate lines
pub fn size(b: u64) -> String {
    bytes(b).replace(' ', "\u{a0}")
}

/// "35 / 62 GB" when both sides share a unit, else "512 MB / 2.0 GB"
pub fn used_of(used: u64, total: u64) -> String {
    let (u, t) = (size(used), size(total));
    match (u.split_once('\u{a0}'), t.split_once('\u{a0}')) {
        (Some((un, uu)), Some((_, tu))) if uu == tu => format!("{un}\u{a0}/\u{a0}{t}"),
        _ => format!("{u}\u{a0}/\u{a0}{t}"),
    }
}

pub fn rate(v: f64) -> String {
    format!("{}/s", size(v as u64))
}
