//! Building blocks of the overview page: cards, cairo drawings and value formats

use adw::prelude::*;

use crate::hx::format::bytes;
use crate::ui::palette::{Rgb, Series};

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
pub fn rounded(cr: &gtk::cairo::Context, x: f64, y: f64, w: f64, h: f64, r: f64) {
    let r = r.min(w / 2.0).min(h / 2.0);
    let q = std::f64::consts::FRAC_PI_2;
    cr.new_sub_path();
    cr.arc(x + w - r, y + r, r, -q, 0.0);
    cr.arc(x + w - r, y + h - r, r, 0.0, q);
    cr.arc(x + r, y + h - r, r, q, 2.0 * q);
    cr.arc(x + r, y + r, r, 2.0 * q, 3.0 * q);
    cr.close_path();
}

fn pink() -> (f64, f64, f64) {
    unit(Series::Pink.rgb(adw::StyleManager::default().is_dark()))
}

/// History as thin bars, newest at the right; a bar's opacity grows with its value. Pink for the
/// processor, the text color for the GPU; an empty slot is a 2 px dot so the strip reads as a scale
pub fn draw_bars(
    area: &gtk::DrawingArea,
    cr: &gtk::cairo::Context,
    w: i32,
    h: i32,
    values: &[f64],
    slots: usize,
    accent: bool,
) {
    let (w, h) = (f64::from(w), f64::from(h));
    let gap = 2.0;
    let step = (w + gap) / slots.max(1) as f64;
    let bar = (step - gap).max(1.0);
    let fg = area.color();
    let (r, g, b) = pink();
    let skip = slots.saturating_sub(values.len());
    for (i, v) in values.iter().rev().take(slots).rev().enumerate() {
        let v = v.clamp(0.0, 1.0);
        let x = ((skip + i) as f64 * step).round();
        let bh = (v * h).max(2.0);
        let alpha = if accent {
            0.35 + 0.65 * v
        } else {
            0.3 + 0.6 * v
        };
        if accent {
            cr.set_source_rgba(r, g, b, alpha);
        } else {
            set_fg(cr, &fg, alpha * 0.85);
        }
        rounded(cr, x, h - bh, bar, bh, 1.0);
        let _ = cr.fill();
    }
}

/// A flat 8 px meter: the used part in pink or in the text color on a faint track
pub fn draw_meter(
    area: &gtk::DrawingArea,
    cr: &gtk::cairo::Context,
    w: i32,
    h: i32,
    frac: f64,
    accent: bool,
) {
    let (w, h) = (f64::from(w), f64::from(h));
    let fg = area.color();
    rounded(cr, 0.0, 0.0, w, h, 4.0);
    cr.clip();
    set_fg(cr, &fg, 0.08);
    let _ = cr.paint();
    let filled = (frac.clamp(0.0, 1.0) * w).round();
    if filled > 0.0 {
        if accent {
            let (r, g, b) = pink();
            cr.set_source_rgb(r, g, b);
        } else {
            set_fg(cr, &fg, 0.88);
        }
        cr.rectangle(0.0, 0.0, filled, h);
        let _ = cr.fill();
    }
}

/// A card with a 15 px heading and a meta value on its right, then the body, which takes the
/// card's spare height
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
    outer.append(&body);
    (outer, body, meta)
}

pub fn set_if_changed(label: &gtk::Label, text: &str) {
    if label.text().as_str() != text {
        label.set_text(text);
    }
}

pub fn set_markup_if_changed(label: &gtk::Label, markup: &str) {
    if label.label().as_str() != markup {
        label.set_markup(markup);
    }
}

/// A size whose number and unit never wrap onto separate lines
pub fn size(b: u64) -> String {
    bytes(b).replace(' ', "\u{a0}")
}

/// "29.9 GB" -> ("29.9", "GB"); a value without a unit keeps an empty one
pub fn split_unit(s: &str) -> (String, String) {
    match s.replace('\u{a0}', " ").split_once(' ') {
        Some((n, u)) => (n.to_string(), u.to_string()),
        None => (s.to_string(), String::new()),
    }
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

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn values_split_into_number_and_unit() {
        assert_eq!(split_unit("29.9\u{a0}GB"), ("29.9".into(), "GB".into()));
        assert_eq!(split_unit("407 KB/s"), ("407".into(), "KB/s".into()));
        assert_eq!(split_unit("34"), ("34".into(), String::new()));
    }
}
