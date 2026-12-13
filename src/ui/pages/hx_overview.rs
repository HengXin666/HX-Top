//! Overview page: CPU, memory by origin group, GPU, disks, network and the top problems on one screen

use std::cell::{Cell, RefCell};
use std::collections::HashMap;
use std::rc::Rc;
use std::time::{Duration, Instant};

use adw::prelude::*;
use gtk::glib;

use crate::hx::format::bytes;
use crate::hx::shares::{TOP_GROUPS, group_shares};
use crate::ui::palette::{Rgb, Series};
use crate::ui::widgets::graph::ResGraph;

use super::hx_page::ResHxPage;
use super::hx_render::{self, HxData};

const TOP_PROBLEMS: usize = 4;
/// A network interface stays listed this long after its last byte of traffic
const NIC_QUIET: Duration = Duration::from_secs(30);
const _: () = assert!(Series::ALL.len() >= TOP_GROUPS);

/// Series color of the i-th memory group as cairo floats; past the top groups, None (drawn in the text color)
fn group_rgb(i: usize) -> Option<(f64, f64, f64)> {
    Series::ALL
        .get(i)
        .filter(|_| i < TOP_GROUPS)
        .map(|s| unit(s.rgb(adw::StyleManager::default().is_dark())))
}

fn unit((r, g, b): Rgb) -> (f64, f64, f64) {
    (
        f64::from(r) / 255.0,
        f64::from(g) / 255.0,
        f64::from(b) / 255.0,
    )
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

/// The stat strip above the cards: one cell per headline number
struct Stats {
    cpu: gtk::Label,
    mem: gtk::Label,
    swap: gtk::Label,
    procs: gtk::Label,
    problems: gtk::Label,
    problems_cell: gtk::Box,
}

impl Stats {
    fn new(row: &gtk::Box) -> Self {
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
            c.add_css_class("hx-label");
            b.append(&v);
            b.append(&c);
            row.append(&b);
            (b, v)
        };
        let (_, cpu) = cell("处理器");
        let (_, mem) = cell("内存");
        let (_, swap) = cell("交换");
        let (_, procs) = cell("进程");
        let (problems_cell, problems) = cell("需要处理");
        Self {
            cpu,
            mem,
            swap,
            procs,
            problems,
            problems_cell,
        }
    }
}

/// One upstream refresh, reduced to what the overview shows
#[derive(Default)]
pub struct Tick {
    /// (idle, total) jiffies per logical CPU
    pub cpu: Option<Vec<Option<(u64, u64)>>>,
    /// (total, available, swap total, swap free) in bytes
    pub mem: Option<(u64, u64, u64, u64)>,
    pub gpus: Vec<GpuTick>,
    /// cumulative (read, written) bytes per physical disk
    pub disks: Vec<IoTick>,
    /// cumulative (received, sent) bytes per physical interface
    pub nics: Vec<IoTick>,
}

pub struct GpuTick {
    pub name: String,
    pub usage: Option<f64>,
    pub used_vram: Option<u64>,
    pub total_vram: Option<u64>,
}

/// cumulative (a, b) counters and when they were read
type IoSample = (Option<u64>, Option<u64>, Instant);

pub struct IoTick {
    pub name: String,
    pub a: Option<u64>,
    pub b: Option<u64>,
}

pub struct Overview {
    pub root: gtk::ScrolledWindow,
    stats: Stats,
    cpu_meta: gtk::Label,
    cpu_graph: ResGraph,
    heat: gtk::DrawingArea,
    heat_values: Rc<RefCell<Vec<f64>>>,
    bar: gtk::DrawingArea,
    /// fraction of the full bar per segment: top groups, then other processes
    bar_values: Rc<RefCell<Vec<f64>>>,
    legend: gtk::Grid,
    legend_names: RefCell<Vec<String>>,
    /// per legend entry: the entry (for its tooltip) and its size label
    legend_labels: RefCell<Vec<(gtk::Box, gtk::Label)>>,
    gpu_list: gtk::Box,
    disk_list: gtk::Box,
    net_list: gtk::Box,
    /// device line per key: the whole row (to hide it) and its value label
    lines: RefCell<HashMap<String, (gtk::Box, gtk::Label)>>,
    /// when each interface last moved a byte
    nic_seen: RefCell<HashMap<String, Instant>>,
    net_empty: gtk::Label,
    prev_cpu: RefCell<Vec<Option<(u64, u64)>>>,
    prev_io: RefCell<HashMap<String, IoSample>>,
    mem: Cell<Option<(u64, u64, u64, u64)>>,
    /// (label, bytes) for the top groups plus "other"
    shares: RefCell<Vec<(String, u64)>>,
    problems: adw::PreferencesGroup,
    problem_rows: RefCell<Vec<adw::ActionRow>>,
    problem_layout: RefCell<String>,
    pub more_button: gtk::Button,
}

/// A card with a small section label on the left and a meta value on the right of its header
fn card(title: &str) -> (gtk::Box, gtk::Box, gtk::Label) {
    let outer = gtk::Box::new(gtk::Orientation::Vertical, 0);
    outer.add_css_class("card");
    outer.add_css_class("hx-card");
    let body = gtk::Box::new(gtk::Orientation::Vertical, 8);
    body.set_margin_top(14);
    body.set_margin_bottom(16);
    body.set_margin_start(16);
    body.set_margin_end(16);
    let header = gtk::Box::new(gtk::Orientation::Horizontal, 8);
    let heading = gtk::Label::new(Some(title));
    heading.set_xalign(0.0);
    heading.set_hexpand(true);
    heading.add_css_class("hx-label");
    let meta = gtk::Label::new(None);
    meta.set_xalign(1.0);
    meta.add_css_class("hx-meta");
    header.append(&heading);
    header.append(&meta);
    body.append(&header);
    outer.append(&body);
    (outer, body, meta)
}

fn set_if_changed(label: &gtk::Label, text: &str) {
    if label.text().as_str() != text {
        label.set_text(text);
    }
}

/// A size whose number and unit never wrap onto separate lines
fn size(b: u64) -> String {
    bytes(b).replace(' ', "\u{a0}")
}

/// "35 / 62 GB" when both sides share a unit, else "512 MB / 2.0 GB"
fn used_of(used: u64, total: u64) -> String {
    let (u, t) = (size(used), size(total));
    match (u.split_once('\u{a0}'), t.split_once('\u{a0}')) {
        (Some((un, uu)), Some((_, tu))) if uu == tu => format!("{un}\u{a0}/\u{a0}{t}"),
        _ => format!("{u}\u{a0}/\u{a0}{t}"),
    }
}

fn rate(v: f64) -> String {
    format!("{}/s", size(v as u64))
}

impl Overview {
    pub fn new() -> Rc<Self> {
        let content = gtk::Box::new(gtk::Orientation::Vertical, 16);
        content.set_margin_top(16);
        content.set_margin_bottom(24);
        content.set_margin_start(24);
        content.set_margin_end(24);

        let strip = gtk::Box::new(gtk::Orientation::Horizontal, 1);
        strip.add_css_class("hx-stats");
        let stats = Stats::new(&strip);

        let (cpu_card, cpu_body, cpu_meta) = card("处理器");
        let cpu_graph = ResGraph::new();
        cpu_graph.set_height_request(72);
        cpu_graph.set_locked_max_y(Some(1.0));
        cpu_graph.set_series(Series::Pink);
        cpu_graph.add_css_class("small-graph");
        let heat = gtk::DrawingArea::new();
        heat.set_content_height(14);
        heat.set_tooltip_text(Some("每个逻辑核心一格, 越亮越忙"));
        cpu_body.append(&cpu_graph);
        cpu_body.append(&heat);

        let (mem_card, mem_body, mem_meta) = card("内存与交换");
        mem_meta.set_text("按来源");
        let bar = gtk::DrawingArea::new();
        bar.set_content_height(12);
        bar.set_margin_top(4);
        bar.set_margin_bottom(4);
        let legend = gtk::Grid::new();
        legend.set_column_homogeneous(true);
        legend.set_column_spacing(24);
        legend.set_row_spacing(4);
        mem_body.append(&bar);
        mem_body.append(&legend);

        let row1 = gtk::Box::new(gtk::Orientation::Horizontal, 16);
        row1.set_homogeneous(true);
        row1.append(&cpu_card);
        row1.append(&mem_card);

        let (gpu_card, gpu_list, _) = card("显卡");
        let (disk_card, disk_list, _) = card("磁盘读写");
        let (net_card, net_list, _) = card("网络");
        let net_empty = gtk::Label::new(Some("没有正在收发数据的网卡"));
        net_empty.set_xalign(0.0);
        net_empty.add_css_class("hx-dim");
        net_list.append(&net_empty);
        let row2 = gtk::Box::new(gtk::Orientation::Horizontal, 16);
        row2.set_homogeneous(true);
        row2.append(&gpu_card);
        row2.append(&disk_card);
        row2.append(&net_card);

        let more_button = gtk::Button::with_label("全部问题");
        more_button.add_css_class("flat");
        more_button.add_css_class("hx-link");
        let problems = adw::PreferencesGroup::builder()
            .title("需要处理")
            .header_suffix(&more_button)
            .build();
        content.append(&strip);
        content.append(&row1);
        content.append(&row2);
        content.append(&problems);

        let clamp = adw::Clamp::builder()
            .maximum_size(1200)
            .tightening_threshold(900)
            .child(&content)
            .build();
        let root = gtk::ScrolledWindow::builder()
            .hscrollbar_policy(gtk::PolicyType::Never)
            .child(&clamp)
            .build();

        let heat_values: Rc<RefCell<Vec<f64>>> = Rc::default();
        let values = heat_values.clone();
        heat.set_draw_func(move |area, cr, w, h| {
            let v = values.borrow();
            if v.is_empty() {
                return;
            }
            // HX-UI HeatCalendar: an idle core is a muted cell, a busy one mixes the accent from 25 % to 100 %
            let (r, g, b) = unit(Series::Pink.rgb(adw::StyleManager::default().is_dark()));
            let fg = area.color();
            let gap = 3.0;
            let cell = (f64::from(w) + gap) / v.len() as f64;
            for (i, u) in v.iter().enumerate() {
                let u = u.clamp(0.0, 1.0);
                if u < 0.02 {
                    cr.set_source_rgba(fg.red().into(), fg.green().into(), fg.blue().into(), 0.07);
                } else {
                    cr.set_source_rgba(r, g, b, 0.25 + 0.75 * u);
                }
                rounded(
                    cr,
                    i as f64 * cell,
                    0.0,
                    (cell - gap).max(1.0),
                    f64::from(h),
                    3.0,
                );
                let _ = cr.fill();
            }
        });

        let bar_values: Rc<RefCell<Vec<f64>>> = Rc::default();
        let values = bar_values.clone();
        bar.set_draw_func(move |area, cr, w, h| {
            // a pill track; each group a segment, split by a hairline of the card color
            let (w, h) = (f64::from(w), f64::from(h));
            let fg = area.color();
            rounded(cr, 0.0, 0.0, w, h, h / 2.0);
            cr.clip();
            cr.set_source_rgba(fg.red().into(), fg.green().into(), fg.blue().into(), 0.07);
            let _ = cr.paint();
            let mut x = 0.0;
            for (i, frac) in values.borrow().iter().enumerate() {
                let seg = frac * w;
                if seg <= 0.0 {
                    continue;
                }
                match group_rgb(i) {
                    Some((r, g, b)) => cr.set_source_rgb(r, g, b),
                    None => cr.set_source_rgba(
                        fg.red().into(),
                        fg.green().into(),
                        fg.blue().into(),
                        0.28,
                    ),
                }
                cr.rectangle(x, 0.0, (seg - 2.0).max(1.0), h);
                let _ = cr.fill();
                x += seg;
            }
        });

        Rc::new(Self {
            root,
            stats,
            cpu_meta,
            cpu_graph,
            heat,
            heat_values,
            bar,
            bar_values,
            legend,
            legend_names: RefCell::default(),
            legend_labels: RefCell::default(),
            gpu_list,
            disk_list,
            net_list,
            lines: RefCell::default(),
            nic_seen: RefCell::default(),
            net_empty,
            prev_cpu: RefCell::default(),
            prev_io: RefCell::default(),
            mem: Cell::default(),
            shares: RefCell::default(),
            problems,
            problem_rows: RefCell::default(),
            problem_layout: RefCell::default(),
            more_button,
        })
    }

    /// A device in one of the lists: its name on one line and the value below, so a long name
    /// never squeezes the value; created on first use and updated in place after
    fn line(&self, list: &gtk::Box, key: &str, name: &str, value: &str) -> gtk::Box {
        let mut lines = self.lines.borrow_mut();
        let (row, label) = lines.entry(key.to_string()).or_insert_with(|| {
            let row = gtk::Box::new(gtk::Orientation::Vertical, 2);
            let n = gtk::Label::new(Some(name));
            n.set_xalign(0.0);
            n.set_ellipsize(gtk::pango::EllipsizeMode::End);
            n.set_tooltip_text(Some(name));
            n.add_css_class("hx-dim");
            n.add_css_class("caption");
            let v = gtk::Label::new(None);
            v.set_xalign(0.0);
            v.set_ellipsize(gtk::pango::EllipsizeMode::End);
            v.add_css_class("hx-num");
            row.append(&n);
            row.append(&v);
            list.append(&row);
            (row, v)
        });
        set_if_changed(label, value);
        row.clone()
    }

    fn io_rates(&self, key: &str, a: Option<u64>, b: Option<u64>) -> (Option<f64>, Option<f64>) {
        let now = Instant::now();
        let prev = self
            .prev_io
            .borrow_mut()
            .insert(key.to_string(), (a, b, now));
        let Some((pa, pb, t)) = prev else {
            return (None, None);
        };
        let secs = now.duration_since(t).as_secs_f64().max(0.001);
        let r = |new: Option<u64>, old: Option<u64>| Some(new?.saturating_sub(old?) as f64 / secs);
        (r(a, pa), r(b, pb))
    }

    /// Upstream refresh: totals and devices, every UI tick
    pub fn apply_tick(&self, tick: Tick) {
        if let Some(cpu) = tick.cpu {
            let prev = self.prev_cpu.replace(cpu.clone());
            let fractions: Vec<f64> = cpu
                .iter()
                .zip(prev.iter().chain(std::iter::repeat(&None)))
                .map(|(new, old)| match (new, old) {
                    (Some((ni, nt)), Some((oi, ot))) => {
                        let total = nt.saturating_sub(*ot) as f64;
                        let idle = ni.saturating_sub(*oi) as f64;
                        if total > 0.0 { 1.0 - idle / total } else { 0.0 }
                    }
                    _ => 0.0,
                })
                .collect();
            if !prev.is_empty() && !fractions.is_empty() {
                let total = fractions.iter().sum::<f64>() / fractions.len() as f64;
                set_if_changed(&self.stats.cpu, &format!("{:.0}%", total * 100.0));
                set_if_changed(&self.cpu_meta, &format!("{} 个逻辑核心", fractions.len()));
                self.cpu_graph.push_data_point(total);
                *self.heat_values.borrow_mut() = fractions;
                self.heat.queue_draw();
            }
        }

        if let Some(mem) = tick.mem {
            self.mem.set(Some(mem));
            self.update_bar();
        }

        for g in &tick.gpus {
            let mut parts = Vec::new();
            if let Some(u) = g.usage {
                parts.push(format!("{:.0}%", u * 100.0));
            }
            if let (Some(used), Some(total)) = (g.used_vram, g.total_vram) {
                parts.push(format!("显存 {}", used_of(used, total)));
            }
            let value = if parts.is_empty() {
                "-".to_string()
            } else {
                parts.join("  ")
            };
            self.line(&self.gpu_list, &format!("gpu|{}", g.name), &g.name, &value);
        }
        for d in &tick.disks {
            let (r, w) = self.io_rates(&format!("disk|{}", d.name), d.a, d.b);
            let value = match (r, w) {
                (Some(r), Some(w)) => format!("读 {}  写 {}", rate(r), rate(w)),
                _ => "-".into(),
            };
            self.line(
                &self.disk_list,
                &format!("disk|{}", d.name),
                &d.name,
                &value,
            );
        }
        let now = Instant::now();
        let mut any_nic = false;
        for n in &tick.nics {
            let (rx, tx) = self.io_rates(&format!("nic|{}", n.name), n.a, n.b);
            let value = match (rx, tx) {
                (Some(rx), Some(tx)) => {
                    if rx + tx > 0.0 {
                        self.nic_seen.borrow_mut().insert(n.name.clone(), now);
                    }
                    format!("↓ {}  ↑ {}", rate(rx), rate(tx))
                }
                _ => "-".into(),
            };
            // interfaces without recent traffic (unplugged ports, idle adapters) only add noise
            let active = self
                .nic_seen
                .borrow()
                .get(&n.name)
                .is_some_and(|t| now.duration_since(*t) < NIC_QUIET);
            let row = self.line(&self.net_list, &format!("nic|{}", n.name), &n.name, &value);
            row.set_visible(active);
            any_nic |= active;
        }
        self.net_empty.set_visible(!any_nic);
    }

    fn update_bar(&self) {
        let Some((total, available, swap_total, swap_free)) = self.mem.get() else {
            return;
        };
        let used_ram = total.saturating_sub(available);
        let used_swap = swap_total.saturating_sub(swap_free);
        set_if_changed(&self.stats.mem, &used_of(used_ram, total));
        set_if_changed(&self.stats.swap, &used_of(used_swap, swap_total));
        // segment widths split the used part of RAM plus swap by each group's share of process memory
        let shares = self.shares.borrow();
        let summed: u64 = shares.iter().map(|(_, b)| b).sum();
        let capacity = (total + swap_total).max(1) as f64;
        let used = (used_ram + used_swap) as f64;
        *self.bar_values.borrow_mut() = if summed == 0 {
            // before the first origin data: everything in the grey "other" slot
            let mut v = vec![0.0; TOP_GROUPS];
            v.push(used / capacity);
            v
        } else {
            shares
                .iter()
                .map(|(_, b)| *b as f64 / summed as f64 * used / capacity)
                .collect()
        };
        self.bar.queue_draw();
    }

    /// Origin data: memory shares and the top problems, every few seconds
    pub fn apply_hx(&self, page: &ResHxPage, data: &Rc<HxData>) {
        let shares = group_shares(&data.analysis);
        let names: Vec<String> = shares.iter().map(|(n, _)| n.clone()).collect();
        if *self.legend_names.borrow() != names {
            self.rebuild_legend(&names);
        }
        for ((item, label), (name, b)) in self.legend_labels.borrow().iter().zip(&shares) {
            let value = size(*b);
            set_if_changed(label, &value);
            item.set_tooltip_text(Some(&format!("{name}: {value}")));
        }
        *self.shares.borrow_mut() = shares;
        self.update_bar();

        let top: Vec<_> = data.problems.iter().take(TOP_PROBLEMS).collect();
        let layout: String = top
            .iter()
            .map(|p| format!("{:?}|{}|{:?}\n", p.kind, p.workspace, p.end_pids))
            .collect();
        self.more_button
            .set_label(&format!("全部 {} 项问题", data.problems.len()));
        set_if_changed(
            &self.stats.procs,
            &data.analysis.snap.procs.len().to_string(),
        );
        set_if_changed(&self.stats.problems, &data.problems.len().to_string());
        if data.problems.is_empty() {
            self.stats.problems_cell.remove_css_class("hx-alert");
        } else {
            self.stats.problems_cell.add_css_class("hx-alert");
        }
        if *self.problem_layout.borrow() == layout {
            return;
        }
        for row in self.problem_rows.borrow_mut().drain(..) {
            self.problems.remove(&row);
        }
        let mut rows = Vec::new();
        for p in top {
            let row = hx_render::problem_row(page, &data.analysis, p);
            // one line each here; the Problems page has the full detail
            row.set_subtitle(&glib::markup_escape_text(&format!(
                "{} · 建议: {}",
                p.source, p.recommendation
            )));
            row.set_tooltip_text(Some(&p.recommendation));
            row.set_title_lines(1);
            row.set_subtitle_lines(1);
            self.problems.add(&row);
            rows.push(row);
        }
        if rows.is_empty() {
            let row = adw::ActionRow::builder()
                .title("暂时没有需要处理的进程")
                .build();
            self.problems.add(&row);
            rows.push(row);
        }
        *self.problem_rows.borrow_mut() = rows;
        *self.problem_layout.borrow_mut() = layout;
    }

    fn rebuild_legend(&self, names: &[String]) {
        while let Some(child) = self.legend.first_child() {
            self.legend.remove(&child);
        }
        let mut labels = Vec::new();
        for (i, name) in names.iter().enumerate() {
            let item = gtk::Box::new(gtk::Orientation::Horizontal, 6);
            let dot = gtk::DrawingArea::new();
            dot.set_content_width(8);
            dot.set_content_height(8);
            dot.set_valign(gtk::Align::Center);
            dot.set_draw_func(move |area, cr, w, h| {
                let fg = area.color();
                match group_rgb(i) {
                    Some((r, g, b)) => cr.set_source_rgb(r, g, b),
                    None => cr.set_source_rgba(
                        fg.red().into(),
                        fg.green().into(),
                        fg.blue().into(),
                        0.28,
                    ),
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
            // the name gives way to the size; the full name is in the tooltip
            let name_label = gtk::Label::new(Some(name));
            name_label.set_xalign(0.0);
            name_label.set_ellipsize(gtk::pango::EllipsizeMode::Middle);
            name_label.set_hexpand(true);
            name_label.add_css_class("caption");
            let label = gtk::Label::new(None);
            label.set_xalign(1.0);
            label.add_css_class("caption");
            label.add_css_class("hx-num");
            item.append(&dot);
            item.append(&name_label);
            item.append(&label);
            self.legend
                .attach(&item, (i % 2) as i32, (i / 2) as i32, 1, 1);
            labels.push((item, label));
        }
        *self.legend_names.borrow_mut() = names.to_vec();
        *self.legend_labels.borrow_mut() = labels;
    }
}

impl std::fmt::Debug for Overview {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        f.write_str("Overview")
    }
}
