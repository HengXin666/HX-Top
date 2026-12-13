//! Small building blocks every v7 page is made of: labels, buttons, tags, section heads, tiles, glyphs

use std::cell::RefCell;
use std::collections::HashMap;
use std::f64::consts::PI;
use std::path::Path;

use adw::prelude::*;
use gtk::{cairo, glib};

use crate::hx::desktop;

pub fn label(text: &str, classes: &[&str]) -> gtk::Label {
    let l = gtk::Label::new(Some(text));
    l.set_xalign(0.0);
    for c in classes {
        l.add_css_class(c);
    }
    l
}

/// A label that ellipsizes at the end instead of widening its parent
pub fn elabel(text: &str, classes: &[&str]) -> gtk::Label {
    let l = label(text, classes);
    l.set_ellipsize(gtk::pango::EllipsizeMode::End);
    // natural width stays small so a long text never widens its parent
    l.set_max_width_chars(6);
    l.set_hexpand(true);
    l
}

pub fn set(l: &gtk::Label, text: &str) {
    if l.label() != text {
        l.set_label(text);
    }
}

pub fn hbox(spacing: i32, classes: &[&str]) -> gtk::Box {
    let b = gtk::Box::new(gtk::Orientation::Horizontal, spacing);
    for c in classes {
        b.add_css_class(c);
    }
    b
}

pub fn vbox(spacing: i32, classes: &[&str]) -> gtk::Box {
    let b = gtk::Box::new(gtk::Orientation::Vertical, spacing);
    for c in classes {
        b.add_css_class(c);
    }
    b
}

pub fn spacer() -> gtk::Box {
    let b = hbox(0, &[]);
    b.set_hexpand(true);
    b
}

pub fn clear(b: &gtk::Box) {
    while let Some(c) = b.first_child() {
        b.remove(&c);
    }
}

pub fn toggle_class(w: &impl IsA<gtk::Widget>, class: &str, on: bool) {
    if on {
        w.add_css_class(class);
    } else {
        w.remove_css_class(class);
    }
}

pub fn btn(text: &str, classes: &[&str]) -> gtk::Button {
    let b = gtk::Button::with_label(text);
    b.add_css_class("btn");
    for c in classes {
        b.add_css_class(c);
    }
    b
}

pub fn glyph_btn(g: Glyph, text: &str, classes: &[&str]) -> gtk::Button {
    let b = btn("", classes);
    let inner = hbox(6, &[]);
    inner.set_halign(gtk::Align::Center);
    inner.append(&glyph(g, 14));
    inner.append(&gtk::Label::new(Some(text)));
    b.set_child(Some(&inner));
    b
}

pub fn tag(text: &str, tone: &str) -> gtk::Label {
    let l = label(text, &["tag"]);
    l.set_valign(gtk::Align::Center);
    if !tone.is_empty() {
        l.add_css_class(tone);
    }
    l
}

pub struct Section {
    pub root: gtk::Box,
    pub count: gtk::Label,
    pub desc: gtk::Label,
}

/// The blog's section head: bold title, grey count, description at the right, an optional action
pub fn section(title: &str, desc: &str, action: Option<&gtk::Button>) -> Section {
    let root = hbox(8, &["sh"]);
    root.append(&label(title, &["sh-t"]));
    let count = label("", &["sh-c", "mono"]);
    count.set_valign(gtk::Align::End);
    root.append(&count);
    root.append(&spacer());
    let desc = label(desc, &["sh-d"]);
    root.append(&desc);
    if let Some(a) = action {
        a.add_css_class("sh-a");
        a.add_css_class("flat");
        root.append(a);
    }
    Section { root, count, desc }
}

pub fn card(classes: &[&str]) -> gtk::Box {
    let b = vbox(0, &["card"]);
    for c in classes {
        b.add_css_class(c);
    }
    b.set_overflow(gtk::Overflow::Hidden);
    b
}

pub fn scroller(child: &impl IsA<gtk::Widget>) -> gtk::ScrolledWindow {
    let s = gtk::ScrolledWindow::new();
    s.set_hscrollbar_policy(gtk::PolicyType::Never);
    s.set_child(Some(child));
    s.set_vexpand(true);
    s
}

/// Safety tag text and tone
pub fn safety_tag(s: Option<crate::hx::rules::Safety>) -> gtk::Label {
    use crate::hx::rules::Safety;
    match s {
        Some(Safety::Safe) => tag("可以关", "pk"),
        Some(Safety::Caution) => tag("确认后再关", ""),
        Some(Safety::Keep) => tag("别关", ""),
        None => tag("不认识", ""),
    }
}

/// Line icons drawn with the widget's own text color, so they follow light and dark
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Glyph {
    Search,
    Chev,
    Copy,
    Power,
    Down,
    Refresh,
    Trash,
    Folder,
    Check,
}

fn draw_glyph(g: Glyph, cr: &cairo::Context) {
    let line = |pts: &[(f64, f64)]| {
        cr.move_to(pts[0].0, pts[0].1);
        for p in &pts[1..] {
            cr.line_to(p.0, p.1);
        }
    };
    match g {
        Glyph::Search => {
            cr.arc(11.0, 11.0, 6.5, 0.0, 2.0 * PI);
            cr.move_to(20.0, 20.0);
            cr.line_to(15.8, 15.8);
        }
        Glyph::Chev => line(&[(9.0, 6.0), (15.0, 12.0), (9.0, 18.0)]),
        Glyph::Copy => {
            cr.rectangle(8.0, 8.0, 12.0, 12.0);
            line(&[
                (16.0, 8.0),
                (16.0, 4.0),
                (4.0, 4.0),
                (4.0, 16.0),
                (8.0, 16.0),
            ]);
        }
        Glyph::Power => {
            line(&[(12.0, 3.0), (12.0, 11.0)]);
            cr.new_sub_path();
            cr.arc(12.0, 13.0, 8.0, -PI / 4.0 - 0.1, PI + PI / 4.0 + 0.1);
        }
        Glyph::Down => {
            line(&[(12.0, 4.0), (12.0, 16.0)]);
            line(&[(6.0, 11.0), (12.0, 17.0), (18.0, 11.0)]);
            line(&[(5.0, 20.0), (19.0, 20.0)]);
        }
        Glyph::Refresh => {
            cr.arc(12.0, 12.0, 8.0, -PI / 4.0, 1.75 * PI - 0.3);
            line(&[(20.0, 4.0), (20.0, 8.5), (15.5, 8.5)]);
        }
        Glyph::Trash => {
            line(&[(4.0, 7.0), (20.0, 7.0)]);
            line(&[(6.0, 7.0), (7.0, 20.0), (17.0, 20.0), (18.0, 7.0)]);
            line(&[(9.0, 7.0), (9.0, 4.0), (15.0, 4.0), (15.0, 7.0)]);
            line(&[(10.0, 11.0), (10.0, 17.0)]);
            line(&[(14.0, 11.0), (14.0, 17.0)]);
        }
        Glyph::Folder => line(&[
            (3.0, 6.0),
            (9.0, 6.0),
            (11.0, 8.0),
            (21.0, 8.0),
            (21.0, 19.0),
            (3.0, 19.0),
            (3.0, 6.0),
        ]),
        Glyph::Check => line(&[(5.0, 12.5), (9.5, 17.0), (19.0, 7.5)]),
    }
}

pub fn glyph(g: Glyph, size: i32) -> gtk::DrawingArea {
    let d = gtk::DrawingArea::new();
    d.set_content_width(size);
    d.set_content_height(size);
    d.set_valign(gtk::Align::Center);
    d.set_draw_func(move |w, cr, width, _| {
        let c = w.color();
        cr.set_source_rgba(
            f64::from(c.red()),
            f64::from(c.green()),
            f64::from(c.blue()),
            f64::from(c.alpha()),
        );
        let s = f64::from(width) / 24.0;
        cr.scale(s, s);
        cr.set_line_width(if g == Glyph::Check { 3.0 } else { 1.9 });
        cr.set_line_cap(cairo::LineCap::Round);
        cr.set_line_join(cairo::LineJoin::Round);
        draw_glyph(g, cr);
        let _ = cr.stroke();
    });
    d
}

/// The fold chevron: turns 90° when open
pub fn chevron(size: i32) -> gtk::DrawingArea {
    let d = glyph(Glyph::Chev, size);
    d.add_css_class("chev");
    d
}

pub fn set_open(chev: &gtk::DrawingArea, open: bool) {
    chev.set_draw_func(move |w, cr, width, height| {
        let c = w.color();
        cr.set_source_rgba(
            f64::from(c.red()),
            f64::from(c.green()),
            f64::from(c.blue()),
            f64::from(c.alpha()),
        );
        cr.translate(f64::from(width) / 2.0, f64::from(height) / 2.0);
        if open {
            cr.rotate(PI / 2.0);
        }
        let s = f64::from(width) / 24.0;
        cr.scale(s, s);
        cr.translate(-12.0, -12.0);
        cr.set_line_width(2.0);
        cr.set_line_cap(cairo::LineCap::Round);
        cr.set_line_join(cairo::LineJoin::Round);
        draw_glyph(Glyph::Chev, cr);
        let _ = cr.stroke();
    });
}

thread_local! {
    static ICONS: RefCell<HashMap<String, Option<String>>> = RefCell::new(HashMap::new());
}

/// The theme icon for this hint, if the theme has one; cached per hint
fn icon_name(hint: &str) -> Option<String> {
    if let Some(found) = ICONS.with(|c| c.borrow().get(hint).cloned()) {
        return found;
    }
    let theme = gtk::gdk::Display::default().map(|d| gtk::IconTheme::for_display(&d));
    let from_desktop = desktop::desktop_icon(hint).filter(|icon| {
        if icon.starts_with('/') {
            Path::new(icon).is_file()
        } else {
            theme.as_ref().is_some_and(|t| t.has_icon(icon))
        }
    });
    let found = from_desktop.or_else(|| {
        let t = theme?;
        desktop::candidates(hint)
            .into_iter()
            .filter(|n| !n.is_empty() && n.chars().all(|c| c.is_ascii_graphic()))
            .find(|n| t.has_icon(n))
    });
    ICONS.with(|c| c.borrow_mut().insert(hint.to_string(), found.clone()));
    found
}

/// A square tile: the app's icon when the theme or its .desktop entry has one, else a monogram
pub fn tile(hints: &[&str], name: &str, size: i32) -> gtk::Widget {
    let b = hbox(0, &["tile"]);
    b.set_size_request(size, size);
    b.set_valign(gtk::Align::Center);
    b.set_halign(gtk::Align::Center);
    b.set_hexpand(false);
    if let Some(icon) = hints.iter().find_map(|h| icon_name(h)) {
        let img = if icon.starts_with('/') {
            gtk::Image::from_file(&icon)
        } else {
            gtk::Image::from_icon_name(&icon)
        };
        img.set_pixel_size(size * 3 / 4);
        img.set_hexpand(true);
        b.append(&img);
    } else {
        let mono = if name.starts_with("容器") {
            "Ct".to_string()
        } else {
            desktop::monogram(name, 2)
        };
        let l = gtk::Label::new(Some(&mono));
        l.set_hexpand(true);
        let attrs = gtk::pango::AttrList::new();
        attrs.insert(gtk::pango::AttrSize::new_size_absolute(
            (size * 2 / 5).max(9) * gtk::pango::SCALE,
        ));
        l.set_attributes(Some(&attrs));
        b.append(&l);
    }
    b.upcast()
}

/// A thin bar: `frac` of the width filled in one tone, the rest a track
pub struct Meter {
    pub area: gtk::DrawingArea,
    state: std::rc::Rc<std::cell::Cell<(f64, crate::ui::palette::Tone)>>,
}

impl Meter {
    pub fn new(height: i32) -> Self {
        let area = gtk::DrawingArea::new();
        area.set_content_height(height);
        area.set_hexpand(true);
        let state = std::rc::Rc::new(std::cell::Cell::new((
            0.0_f64,
            crate::ui::palette::Tone::Accent,
        )));
        let s = state.clone();
        area.set_draw_func(move |w, cr, width, height| {
            let dark = adw::StyleManager::default().is_dark();
            let (frac, tone) = s.get();
            let (wf, hf) = (f64::from(width), f64::from(height));
            let r = hf / 2.0;
            let c = w.color();
            cr.set_source_rgba(
                f64::from(c.red()),
                f64::from(c.green()),
                f64::from(c.blue()),
                0.07,
            );
            rounded(cr, 0.0, 0.0, wf, hf, r);
            let _ = cr.fill();
            let fw = (wf * frac.clamp(0.0, 1.0)).max(if frac > 0.0 { hf } else { 0.0 });
            if fw > 0.0 {
                let (rr, gg, bb) = tone.rgb(dark);
                cr.set_source_rgb(
                    f64::from(rr) / 255.0,
                    f64::from(gg) / 255.0,
                    f64::from(bb) / 255.0,
                );
                rounded(cr, 0.0, 0.0, fw, hf, r);
                let _ = cr.fill();
            }
        });
        Self { area, state }
    }

    pub fn set(&self, frac: f64, tone: crate::ui::palette::Tone) {
        let old = self.state.get();
        if (old.0 - frac).abs() > 0.002 || old.1 != tone {
            self.state.set((frac, tone));
            self.area.queue_draw();
        }
    }
}

pub fn rounded(cr: &cairo::Context, x: f64, y: f64, w: f64, h: f64, r: f64) {
    let r = r.min(w / 2.0).min(h / 2.0);
    cr.new_sub_path();
    cr.arc(x + w - r, y + r, r, -PI / 2.0, 0.0);
    cr.arc(x + w - r, y + h - r, r, 0.0, PI / 2.0);
    cr.arc(x + r, y + h - r, r, PI / 2.0, PI);
    cr.arc(x + r, y + r, r, PI, 1.5 * PI);
    cr.close_path();
}

/// Run `f` on a click anywhere in `w`
pub fn on_click(w: &impl IsA<gtk::Widget>, f: impl Fn() + 'static) {
    let g = gtk::GestureClick::new();
    g.connect_released(move |_, _, _, _| f());
    w.add_controller(g);
}

pub fn idle(f: impl FnOnce() + 'static) {
    glib::idle_add_local_once(f);
}

/// Pink as text: the deeper one on light so it keeps 4.5:1
pub fn pink() -> &'static str {
    if adw::StyleManager::default().is_dark() {
        "#ff88ff"
    } else {
        "#b81fb9"
    }
}

/// Change a button's text whether it holds a plain label or a glyph and a label
pub fn set_btn_text(b: &gtk::Button, text: &str) {
    match b.child().and_downcast::<gtk::Box>() {
        Some(inner) => {
            let mut c = inner.first_child();
            while let Some(w) = c {
                if let Some(l) = w.downcast_ref::<gtk::Label>() {
                    set(l, text);
                }
                c = w.next_sibling();
            }
        }
        None => {
            if b.label().as_deref() != Some(text) {
                b.set_label(text);
            }
        }
    }
}
