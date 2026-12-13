use adw::prelude::WidgetExt;
use gtk::glib::{self};
use gtk::prelude::GtkWindowExt;
use gtk::subclass::prelude::*;
use log::trace;

use crate::application::Application;
use crate::ui::palette::Series;
use crate::utils::settings::SETTINGS;

const MAX_DATA_POINTS: u32 = 600;
/// Matches .graph / .small-graph border-radius in style.css
const GRAPH_RADIUS: f32 = 10.0;

mod imp {
    use std::cell::{Cell, RefCell};
    use std::collections::VecDeque;

    use adw::prelude::{SnapshotExt, WidgetExt};
    use gtk::{
        cairo, glib,
        subclass::{
            prelude::{ObjectImpl, ObjectSubclass, ObjectSubclassExt},
            widget::WidgetImpl,
        },
    };

    use crate::ui::palette::Series;
    use crate::utils::settings::SETTINGS;

    use super::{GRAPH_RADIUS, MAX_DATA_POINTS, fraction_ceiling, monotone_tangents};

    #[derive(Debug)]
    pub struct ResGraph {
        pub data_points: RefCell<VecDeque<f64>>,
        pub max_y: Cell<Option<f64>>,
        pub fraction_scale: Cell<bool>,
        pub series: Cell<Series>,
    }

    impl Default for ResGraph {
        fn default() -> Self {
            let mut empty_deque = VecDeque::with_capacity(MAX_DATA_POINTS as usize);
            for _ in 0..MAX_DATA_POINTS {
                empty_deque.push_back(0.0);
            }

            Self {
                data_points: RefCell::new(empty_deque),
                max_y: Cell::new(Some(1.0)),
                fraction_scale: Cell::new(false),
                series: Cell::default(),
            }
        }
    }

    #[glib::object_subclass]
    impl ObjectSubclass for ResGraph {
        const NAME: &'static str = "ResGraph";
        type Type = super::ResGraph;
        type ParentType = gtk::Widget;
    }

    impl ObjectImpl for ResGraph {}

    impl WidgetImpl for ResGraph {
        fn snapshot(&self, snapshot: &gtk::Snapshot) {
            let obj = self.obj();
            let (w, h) = (obj.width() as f32, obj.height() as f32);
            if w <= 0.0 || h <= 0.0 {
                return;
            }
            let bounds = gtk::graphene::Rect::new(0.0, 0.0, w, h);
            let corner = gtk::graphene::Size::new(GRAPH_RADIUS, GRAPH_RADIUS);
            snapshot.push_rounded_clip(&gtk::gsk::RoundedRect::new(
                bounds, corner, corner, corner, corner,
            ));
            let cr = snapshot.append_cairo(&bounds);
            self.plot(&cr, f64::from(w), f64::from(h));
            snapshot.pop();
        }
    }

    impl ResGraph {
        /// Smooth line over a soft fill that fades out downwards; faint horizontal grid only
        fn plot(&self, cr: &cairo::Context, w: f64, h: f64) {
            let obj = self.obj();
            let fg = obj.color();
            let (r, g, b) = self
                .series
                .get()
                .rgb(adw::StyleManager::default().is_dark());
            let (r, g, b) = (
                f64::from(r) / 255.0,
                f64::from(g) / 255.0,
                f64::from(b) / 255.0,
            );

            if SETTINGS.show_graph_grids() {
                cr.set_source_rgba(fg.red().into(), fg.green().into(), fg.blue().into(), 0.06);
                cr.set_line_width(1.0);
                for i in 1..4 {
                    let y = (h * f64::from(i) / 4.0).round() + 0.5;
                    cr.move_to(0.0, y);
                    cr.line_to(w, y);
                }
                let _ = cr.stroke();
            }

            let data = self.data_points.borrow();
            if data.len() < 2 {
                return;
            }
            let shown = (SETTINGS.graph_data_points() as usize).clamp(2, data.len());
            let ys: Vec<f64> = data.range(data.len() - shown..).copied().collect();
            let peak = ys.iter().copied().fold(0.0, f64::max);
            let y_max = if self.fraction_scale.get() {
                fraction_ceiling(peak)
            } else {
                self.max_y
                    .get()
                    .unwrap_or(if peak == 0.0 { f64::EPSILON } else { peak })
            };

            let line = if obj.height() < 100 { 1.5 } else { 2.0 };
            let top = line;
            let dx = w / (shown - 1) as f64;
            let pts: Vec<(f64, f64)> = ys
                .iter()
                .enumerate()
                .map(|(i, v)| {
                    let y = h - (h - top) * (v / y_max).clamp(0.0, 1.0);
                    (i as f64 * dx, y)
                })
                .collect();
            let m = monotone_tangents(&pts);

            cr.move_to(pts[0].0, pts[0].1);
            for i in 1..pts.len() {
                let (x0, y0) = pts[i - 1];
                let (x1, y1) = pts[i];
                let t = (x1 - x0) / 3.0;
                cr.curve_to(x0 + t, y0 + m[i - 1] * t, x1 - t, y1 - m[i] * t, x1, y1);
            }
            let path = cr.copy_path();

            cr.line_to(w, h);
            cr.line_to(0.0, h);
            cr.close_path();
            let fill = cairo::LinearGradient::new(0.0, 0.0, 0.0, h);
            fill.add_color_stop_rgba(0.0, r, g, b, 0.28);
            fill.add_color_stop_rgba(1.0, r, g, b, 0.02);
            let _ = cr.set_source(&fill);
            let _ = cr.fill();

            if let Ok(path) = path {
                cr.append_path(&path);
            }
            cr.set_source_rgb(r, g, b);
            cr.set_line_width(line);
            cr.set_line_join(cairo::LineJoin::Round);
            cr.set_line_cap(cairo::LineCap::Round);
            let _ = cr.stroke();
        }
    }
}

/// Red to pink, orange to gold, green, teal and blue to blue, violet to purple
fn hue_family(r: u8, g: u8, b: u8) -> Series {
    let (r, g, b) = (f64::from(r), f64::from(g), f64::from(b));
    let (max, min) = (r.max(g).max(b), r.min(g).min(b));
    if max - min < 1.0 {
        return Series::Pink;
    }
    let c = max - min;
    let hue = if max == r {
        60.0 * ((g - b) / c).rem_euclid(6.0)
    } else if max == g {
        60.0 * ((b - r) / c + 2.0)
    } else {
        60.0 * ((r - g) / c + 4.0)
    };
    match hue {
        h if !(15.0..330.0).contains(&h) => Series::Pink,
        h if h < 70.0 => Series::Gold,
        h if h < 165.0 => Series::Green,
        h if h < 260.0 => Series::Blue,
        _ => Series::Purple,
    }
}

/// Top of a fraction graph: the smallest of 10, 25, 50 and 100 % that leaves the peak some headroom
fn fraction_ceiling(peak: f64) -> f64 {
    [0.1, 0.25, 0.5, 1.0]
        .into_iter()
        .find(|c| peak * 1.15 <= *c)
        .unwrap_or(1.0)
}

/// Monotone cubic slopes (as d3 curveMonotoneX): smooth, and never overshoots the samples,
/// so an idle 0 % stays on the floor and a full 100 % never leaves the plot
fn monotone_tangents(p: &[(f64, f64)]) -> Vec<f64> {
    let s: Vec<f64> = p
        .windows(2)
        .map(|w| (w[1].1 - w[0].1) / (w[1].0 - w[0].0))
        .collect();
    let mut m = Vec::with_capacity(p.len());
    m.push(s[0]);
    for w in s.windows(2) {
        let (a, b) = (w[0], w[1]);
        let mid = (a + b) / 2.0;
        m.push((a.signum() + b.signum()) * a.abs().min(b.abs()).min(0.5 * mid.abs()));
    }
    m.push(s[s.len() - 1]);
    m
}

glib::wrapper! {
    pub struct ResGraph(ObjectSubclass<imp::ResGraph>)
        @extends gtk::Widget,
        @implements gtk::Buildable, gtk::ConstraintTarget, gtk::Accessible;
}

impl Default for ResGraph {
    fn default() -> Self {
        Self::new()
    }
}

impl ResGraph {
    pub fn new() -> Self {
        trace!("Creating ResGraph GObject…");

        glib::Object::new::<Self>()
    }

    pub fn set_series(&self, series: Series) {
        self.imp().series.set(series);
        self.queue_draw_if_not_suspended();
    }

    /// Upstream pages pass their device color; it is drawn in the HX series of the same hue family
    pub fn set_graph_color(&self, r: u8, g: u8, b: u8) {
        self.set_series(hue_family(r, g, b));
    }

    pub fn set_locked_max_y(&self, y_max: Option<f64>) {
        let imp = self.imp();
        imp.max_y.set(y_max);
        self.queue_draw_if_not_suspended();
    }

    /// Scale a 0..1 series to a fixed step above its peak instead of the full 100 %
    pub fn set_fraction_scale(&self, on: bool) {
        self.imp().fraction_scale.set(on);
        self.queue_draw_if_not_suspended();
    }

    pub fn get_highest_value(&self) -> f64 {
        let imp = self.imp();

        let start_point = (MAX_DATA_POINTS.saturating_sub(SETTINGS.graph_data_points())) as usize;

        *imp.data_points
            .borrow()
            .range(start_point..(MAX_DATA_POINTS as usize))
            .max_by(|x, y| x.total_cmp(y))
            .unwrap_or(&0.0)
    }

    pub fn push_data_point(&self, data: f64) {
        let imp = self.imp();
        let mut data_points = imp.data_points.borrow_mut();
        if data_points.len() >= MAX_DATA_POINTS as usize {
            data_points.pop_front();
        }
        data_points.push_back(data);
        self.queue_draw_if_not_suspended();
    }

    pub fn data_points(&self) -> Vec<f64> {
        self.imp().data_points.borrow().iter().copied().collect()
    }

    pub fn push_data_points(&self, data: &[f64]) {
        let imp = self.imp();
        let mut data_points = imp.data_points.borrow_mut();
        for data_point in data {
            if data_points.len() >= MAX_DATA_POINTS as usize {
                data_points.pop_front();
            }
            data_points.push_back(*data_point);
        }
        self.queue_draw_if_not_suspended();
    }

    pub fn clear_data_points(&self) {
        self.imp().data_points.borrow_mut().clear();
    }

    pub fn queue_draw_if_not_suspended(&self) {
        if crate::gui::ARGS.no_suspend_pause {
            self.imp().obj().queue_draw();
        } else if Application::try_default()
            .and_then(|app| app.try_main_window())
            .map(|main_window| main_window.is_suspended())
            .unwrap_or_default()
        {
            trace!("Graph refresh skipped due to app being suspended");
        } else {
            self.imp().obj().queue_draw();
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn upstream_device_colors_land_in_hx_series() {
        assert_eq!(hue_family(0x1c, 0x71, 0xd8), Series::Blue);
        assert_eq!(hue_family(0x94, 0x29, 0x7c), Series::Purple);
        assert_eq!(hue_family(0xe0, 0x1b, 0x24), Series::Pink);
        assert_eq!(hue_family(0xe6, 0x61, 0x00), Series::Gold);
        assert_eq!(hue_family(0x34, 0xab, 0xaf), Series::Blue);
        assert_eq!(hue_family(0x26, 0xa2, 0x69), Series::Green);
    }

    #[test]
    fn fraction_scale_fits_the_peak_with_headroom() {
        assert_eq!(fraction_ceiling(0.0), 0.1);
        assert_eq!(fraction_ceiling(0.08), 0.1);
        assert_eq!(fraction_ceiling(0.12), 0.25);
        assert_eq!(fraction_ceiling(0.4), 0.5);
        assert_eq!(fraction_ceiling(0.45), 1.0);
        assert_eq!(fraction_ceiling(0.9), 1.0);
        assert_eq!(fraction_ceiling(1.0), 1.0);
    }

    #[test]
    fn curve_stays_within_samples() {
        let pts: Vec<(f64, f64)> = [0.0, 0.0, 1.0, 1.0, 0.0, 0.5, 0.5]
            .iter()
            .enumerate()
            .map(|(i, y)| (i as f64, *y))
            .collect();
        let m = monotone_tangents(&pts);
        for i in 1..pts.len() {
            let ((x0, y0), (x1, y1)) = (pts[i - 1], pts[i]);
            let t = (x1 - x0) / 3.0;
            let (c0, c1) = (y0 + m[i - 1] * t, y1 - m[i] * t);
            let (lo, hi) = (y0.min(y1), y0.max(y1));
            assert!(
                (lo..=hi).contains(&c0) && (lo..=hi).contains(&c1),
                "segment {i}"
            );
        }
    }
}
