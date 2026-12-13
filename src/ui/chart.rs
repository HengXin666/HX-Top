//! Line charts: one 1.75 px line per series with a flat low-opacity fill, faint dashed guides, no axes

use std::cell::RefCell;
use std::collections::{HashMap, VecDeque};
use std::rc::Rc;

use adw::prelude::*;
use gtk::cairo;

use crate::ui::palette::Tone;

pub const POINTS: usize = 85;

/// Every series the app keeps, by key, so a page shows its last 84 s the moment it opens
pub type History = Rc<RefCell<HashMap<String, VecDeque<f64>>>>;

pub fn push(h: &History, key: &str, v: f64) {
    let mut h = h.borrow_mut();
    let q = h
        .entry(key.to_string())
        .or_insert_with(|| VecDeque::with_capacity(POINTS));
    if q.len() == POINTS {
        q.pop_front();
    }
    q.push_back(v);
}

pub fn last(h: &History, key: &str) -> Option<f64> {
    h.borrow().get(key).and_then(|q| q.back().copied())
}

pub fn peak(h: &History, key: &str) -> f64 {
    h.borrow()
        .get(key)
        .map_or(0.0, |q| q.iter().copied().fold(0.0, f64::max))
}

pub fn mean(h: &History, key: &str) -> f64 {
    h.borrow()
        .get(key)
        .map_or(0.0, |q| q.iter().sum::<f64>() / q.len().max(1) as f64)
}

#[derive(Debug, Clone)]
pub struct Line {
    pub key: String,
    pub tone: Tone,
    pub fill: bool,
    pub width: f64,
}

impl Line {
    pub fn main(key: &str) -> Self {
        Self {
            key: key.into(),
            tone: Tone::Accent,
            fill: true,
            width: 1.75,
        }
    }
    pub fn second(key: &str) -> Self {
        Self {
            key: key.into(),
            tone: Tone::Neutral,
            fill: false,
            width: 1.25,
        }
    }
}

#[derive(Clone)]
pub struct Chart {
    pub area: gtk::DrawingArea,
    pub lines: Rc<RefCell<Vec<Line>>>,
    /// Top of the scale; None scales to the highest value shown
    pub max: Rc<std::cell::Cell<Option<f64>>>,
}

impl Chart {
    pub fn new(
        hist: &History,
        lines: Vec<Line>,
        max: Option<f64>,
        height: i32,
        guides: bool,
    ) -> Self {
        let area = gtk::DrawingArea::new();
        area.set_content_height(height);
        area.set_hexpand(true);
        let lines = Rc::new(RefCell::new(lines));
        let max = Rc::new(std::cell::Cell::new(max));
        let (l, m, h) = (lines.clone(), max.clone(), hist.clone());
        area.set_draw_func(move |_, cr, w, ht| {
            draw(
                cr,
                f64::from(w),
                f64::from(ht),
                &l.borrow(),
                &h.borrow(),
                m.get(),
                guides,
            );
        });
        Self { area, lines, max }
    }

    pub fn set_lines(&self, lines: Vec<Line>) {
        *self.lines.borrow_mut() = lines;
        self.area.queue_draw();
    }

    pub fn redraw(&self) {
        if self.area.is_mapped() {
            self.area.queue_draw();
        }
    }
}

fn rgb(t: Tone) -> (f64, f64, f64) {
    let (r, g, b) = t.rgb(adw::StyleManager::default().is_dark());
    (
        f64::from(r) / 255.0,
        f64::from(g) / 255.0,
        f64::from(b) / 255.0,
    )
}

fn draw(
    cr: &cairo::Context,
    w: f64,
    h: f64,
    lines: &[Line],
    hist: &HashMap<String, VecDeque<f64>>,
    max: Option<f64>,
    guides: bool,
) {
    let empty = VecDeque::new();
    let series: Vec<(&Line, &VecDeque<f64>)> = lines
        .iter()
        .map(|l| (l, hist.get(&l.key).unwrap_or(&empty)))
        .collect();
    if guides {
        let (r, g, b) = rgb(Tone::Line);
        cr.set_source_rgb(r, g, b);
        cr.set_line_width(1.0);
        cr.set_dash(&[2.0, 4.0], 0.0);
        for f in [0.25, 0.5, 0.75] {
            let y = (h * f).round() + 0.5;
            cr.move_to(0.0, y);
            cr.line_to(w, y);
        }
        let _ = cr.stroke();
        cr.set_dash(&[], 0.0);
    }
    let top = max
        .unwrap_or_else(|| {
            series
                .iter()
                .flat_map(|(_, v)| v.iter().copied())
                .fold(0.0, f64::max)
                * 1.15
        })
        .max(1e-9);
    for (s, values) in &series {
        let n = values.len();
        if n < 2 {
            continue;
        }
        // right aligned: the newest point sits at the right edge, the window holds POINTS samples
        let step = w / (POINTS - 1) as f64;
        let x0 = w - step * (n - 1) as f64;
        let pts: Vec<(f64, f64)> = values
            .iter()
            .enumerate()
            .map(|(i, v)| (x0 + step * i as f64, h - v.min(top) / top * (h - 4.0) - 2.0))
            .collect();
        cr.move_to(pts[0].0, pts[0].1);
        for i in 0..n - 1 {
            let p0 = pts[i.saturating_sub(1)];
            let (p1, p2) = (pts[i], pts[i + 1]);
            let p3 = pts[(i + 2).min(n - 1)];
            let t = 0.16;
            cr.curve_to(
                p1.0 + (p2.0 - p0.0) * t,
                p1.1 + (p2.1 - p0.1) * t,
                p2.0 - (p3.0 - p1.0) * t,
                p2.1 - (p3.1 - p1.1) * t,
                p2.0,
                p2.1,
            );
        }
        let (r, g, b) = rgb(s.tone);
        if s.fill {
            let path = cr.copy_path();
            cr.line_to(w, h);
            cr.line_to(x0, h);
            cr.close_path();
            cr.set_source_rgba(r, g, b, 0.14);
            let _ = cr.fill();
            if let Ok(p) = path {
                cr.append_path(&p);
            }
        }
        cr.set_source_rgb(r, g, b);
        cr.set_line_width(s.width);
        cr.set_line_join(cairo::LineJoin::Round);
        let _ = cr.stroke();
    }
}
