//! Overview page: the machine and its device strip, what needs attention, then CPU, memory by
//! origin group, GPU, disks and network

use std::cell::{Cell, RefCell};
use std::collections::HashMap;
use std::rc::Rc;
use std::time::{Duration, Instant};

use adw::prelude::*;
use gtk::glib;

use crate::hx::machine::{self, Machine};
use crate::hx::shares::{TOP_GROUPS, group_shares};
use crate::hx::storage::{self, mounts};
use crate::ui::palette::Series;
use crate::ui::widgets::fold::{self, Fold};
use crate::ui::widgets::graph::ResGraph;

use super::hx_overview_parts::{
    Stats, card, draw_bar, draw_heat, legend_dot, rate, set_if_changed, size, used_of,
};
use super::hx_page::ResHxPage;
use super::hx_render::{self, HxData};

const TOP_PROBLEMS: usize = 4;
/// A network interface stays listed this long after its last byte of traffic
const NIC_QUIET: Duration = Duration::from_secs(30);
/// Disk space and uptime change slowly; read them this often
const SLOW_EVERY: Duration = Duration::from_secs(30);

/// Hours are enough: "3 小时", "2 天 5 小时", "12 分钟"
fn uptime(secs: f64) -> String {
    let s = secs as u64;
    match s {
        0..3600 => format!("{} 分钟", s / 60),
        3600..86400 => format!("{} 小时", s / 3600),
        _ => format!("{} 天 {} 小时", s / 86400, s % 86400 / 3600),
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
    machine_meta: gtk::Label,
    machine: Machine,
    slow_at: Cell<Option<Instant>>,
    cpu_meta: gtk::Label,
    mem_meta: gtk::Label,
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
    attention: Fold,
    problems: gtk::ListBox,
    problem_rows: RefCell<Vec<gtk::Widget>>,
    problem_values: RefCell<Vec<gtk::Label>>,
    problem_layout: RefCell<String>,
    pub more_button: gtk::Button,
}

impl Overview {
    pub fn new() -> Rc<Self> {
        let content = gtk::Box::new(gtk::Orientation::Vertical, 16);
        content.add_css_class("hx-page-content");

        let machine = Machine::read();
        let head = gtk::Box::new(gtk::Orientation::Horizontal, 12);
        let host = gtk::Label::new(Some(if machine.host.is_empty() {
            "本机"
        } else {
            &machine.host
        }));
        host.add_css_class("hx-machine");
        let machine_meta = gtk::Label::new(None);
        machine_meta.set_xalign(0.0);
        machine_meta.set_hexpand(true);
        machine_meta.set_ellipsize(gtk::pango::EllipsizeMode::End);
        machine_meta.set_valign(gtk::Align::Baseline);
        host.set_valign(gtk::Align::Baseline);
        machine_meta.add_css_class("hx-meta");
        head.append(&host);
        head.append(&machine_meta);

        let strip = gtk::Box::new(gtk::Orientation::Horizontal, 0);
        strip.add_css_class("hx-stats");
        let stats = Stats::new(&strip);

        let more_button = gtk::Button::with_label("全部问题");
        more_button.add_css_class("flat");
        more_button.add_css_class("hx-link");
        more_button.set_halign(gtk::Align::End);
        let attention = Fold::new("overview/attention", "需要处理", true);
        let problems = fold::list();
        let attention_body = gtk::Box::new(gtk::Orientation::Vertical, 4);
        attention_body.append(&problems);
        attention_body.append(&more_button);
        attention.set_child(&attention_body);

        let (cpu_card, cpu_body, cpu_meta) = card("处理器");
        // only the collected span, stretched from the left edge, on a scale that fits the peak
        let cpu_graph = ResGraph::new();
        cpu_graph.clear_data_points();
        cpu_graph.set_fraction_scale(true);
        cpu_graph.set_height_request(120);
        cpu_graph.set_vexpand(true);
        cpu_graph.set_series(Series::Pink);
        cpu_graph.add_css_class("small-graph");
        let heat = gtk::DrawingArea::new();
        heat.set_content_height(10);
        heat.set_tooltip_text(Some("每格一个逻辑核心"));
        cpu_body.append(&cpu_graph);
        cpu_body.append(&heat);

        let (mem_card, mem_body, mem_meta) = card("内存");
        let bar = gtk::DrawingArea::new();
        bar.set_content_height(10);
        bar.set_margin_bottom(4);
        let legend = gtk::Grid::new();
        legend.set_column_spacing(24);
        legend.set_row_spacing(6);
        mem_body.append(&bar);
        mem_body.append(&legend);

        let row1 = gtk::Box::new(gtk::Orientation::Horizontal, 16);
        row1.set_homogeneous(true);
        // the rows keep their natural height; only the graph inside the CPU card grows to the row
        row1.set_vexpand(false);
        row1.append(&cpu_card);
        row1.append(&mem_card);

        let (gpu_card, gpu_list, _) = card("显卡");
        let (disk_card, disk_list, _) = card("磁盘读写");
        let (net_card, net_list, _) = card("网络");
        let net_empty = gtk::Label::new(Some("没有收发"));
        net_empty.set_xalign(0.0);
        net_empty.add_css_class("hx-dim");
        net_list.append(&net_empty);
        let row2 = gtk::Box::new(gtk::Orientation::Horizontal, 16);
        row2.set_homogeneous(true);
        row2.set_vexpand(false);
        row2.append(&gpu_card);
        row2.append(&disk_card);
        row2.append(&net_card);

        content.append(&head);
        content.append(&strip);
        content.append(&attention.root);
        content.append(&fold::section_label("设备"));
        content.append(&row1);
        content.append(&row2);

        let clamp = adw::Clamp::builder()
            .maximum_size(1240)
            .tightening_threshold(900)
            .child(&content)
            .build();
        let root = gtk::ScrolledWindow::builder()
            .hscrollbar_policy(gtk::PolicyType::Never)
            .child(&clamp)
            .build();

        let heat_values: Rc<RefCell<Vec<f64>>> = Rc::default();
        let values = heat_values.clone();
        heat.set_draw_func(move |area, cr, w, h| draw_heat(area, cr, w, h, &values.borrow()));

        let bar_values: Rc<RefCell<Vec<f64>>> = Rc::default();
        let values = bar_values.clone();
        bar.set_draw_func(move |area, cr, w, h| draw_bar(area, cr, w, h, &values.borrow()));

        let overview = Rc::new(Self {
            root,
            stats,
            machine_meta,
            machine,
            slow_at: Cell::default(),
            cpu_meta,
            mem_meta,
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
            attention,
            problems,
            problem_rows: RefCell::default(),
            problem_values: RefCell::default(),
            problem_layout: RefCell::default(),
            more_button,
        });
        overview.slow_update();
        overview
    }

    /// Uptime and the home disk, every SLOW_EVERY; the disk is read off the main thread
    fn slow_update(&self) {
        if self.slow_at.get().is_some_and(|t| t.elapsed() < SLOW_EVERY) {
            return;
        }
        self.slow_at.set(Some(Instant::now()));
        let mut meta: Vec<String> = [&self.machine.os, &self.machine.cpu]
            .into_iter()
            .filter(|s| !s.is_empty())
            .cloned()
            .collect();
        if let Some(up) = machine::uptime_secs() {
            meta.push(format!("已开机 {}", uptime(up)));
        }
        set_if_changed(&self.machine_meta, &meta.join(" · "));

        let (value, caption, cell) = (
            self.stats.disk.clone(),
            self.stats.disk_caption.clone(),
            self.stats.disk_cell.clone(),
        );
        glib::spawn_future_local(async move {
            let found = gtk::gio::spawn_blocking(|| {
                let list = mounts::list();
                let home = storage::home()?;
                mounts::containing(&list, &home).cloned()
            })
            .await
            .ok()
            .flatten();
            let Some(f) = found else { return };
            set_if_changed(&value, &format!("剩 {}", size(f.avail)));
            set_if_changed(&caption, &format!("磁盘 {}", f.mount));
            if f.is_full() {
                cell.add_css_class("hx-alert");
            } else {
                cell.remove_css_class("hx-alert");
            }
        });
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
            n.add_css_class("hx-device");
            // a value too wide for the card wraps onto a second line rather than losing its end
            let v = gtk::Label::new(None);
            v.set_xalign(0.0);
            v.set_wrap(true);
            v.set_wrap_mode(gtk::pango::WrapMode::WordChar);
            v.add_css_class("hx-num");
            v.add_css_class("hx-card-text");
            row.append(&n);
            row.append(&v);
            list.append(&row);
            (row, v)
        });
        set_if_changed(label, value);
        label.set_visible(!value.is_empty());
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
                set_if_changed(&self.cpu_meta, &format!("{} 线程", fractions.len()));
                self.cpu_graph.push_data_point(total);
                *self.heat_values.borrow_mut() = fractions;
                self.heat.queue_draw();
            }
        }

        if let Some(mem) = tick.mem {
            self.mem.set(Some(mem));
            self.update_bar();
        }

        self.slow_update();
        let busiest = tick
            .gpus
            .iter()
            .filter_map(|g| g.usage)
            .max_by(f64::total_cmp);
        if let Some(u) = busiest {
            set_if_changed(&self.stats.gpu, &format!("{:.0}%", u * 100.0));
        }
        self.stats.gpu_cell.set_visible(busiest.is_some());
        for g in &tick.gpus {
            let mut parts = Vec::new();
            if let Some(u) = g.usage {
                parts.push(format!("{:.0}%", u * 100.0));
            }
            if let (Some(used), Some(total)) = (g.used_vram, g.total_vram) {
                parts.push(format!("显存 {}", used_of(used, total)));
            }
            // a GPU whose driver reports neither usage nor memory shows just its name
            let value = parts.join("  ");
            let row = self.line(&self.gpu_list, &format!("gpu|{}", g.name), &g.name, &value);
            row.set_tooltip_text(parts.is_empty().then_some("这块显卡的驱动不提供占用读数"));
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
        set_if_changed(
            &self.mem_meta,
            &if swap_total > 0 {
                format!("交换 {}", used_of(used_swap, swap_total))
            } else {
                String::new()
            },
        );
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
        let n = data.problems.len();
        self.attention.set_count(n);
        self.more_button.set_label(&format!("全部 {n} 项"));
        self.more_button.set_visible(n > TOP_PROBLEMS);
        set_if_changed(
            &self.stats.procs,
            &data.analysis.snap.procs.len().to_string(),
        );
        if n > 0 {
            self.attention.root.add_css_class("hx-alert");
        } else {
            self.attention.root.remove_css_class("hx-alert");
        }
        if *self.problem_layout.borrow() == layout {
            for (v, p) in self.problem_values.borrow().iter().zip(&top) {
                set_if_changed(v, &hx_render::problem_text(p).2);
            }
            for (row, p) in self.problem_rows.borrow().iter().zip(&top) {
                let (Some(row), (title, subtitle, _)) = (
                    row.downcast_ref::<adw::ActionRow>(),
                    hx_render::problem_text(p),
                ) else {
                    continue;
                };
                if row.title().as_str() != title {
                    row.set_title(&title);
                }
                if row.subtitle().is_none_or(|s| s.as_str() != subtitle) {
                    row.set_subtitle(&subtitle);
                }
            }
            return;
        }
        for row in self.problem_rows.borrow_mut().drain(..) {
            self.problems.remove(&row);
        }
        let mut rows: Vec<gtk::Widget> = Vec::new();
        let mut values = Vec::new();
        for p in top {
            let (row, value) = hx_render::problem_row(page, &data.analysis, p);
            self.problems.append(&row);
            rows.push(row.upcast());
            values.push(value);
        }
        *self.problem_values.borrow_mut() = values;
        if rows.is_empty() {
            let row = adw::ActionRow::builder().title("没有问题").build();
            self.problems.append(&row);
            rows.push(row.upcast());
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
            let dot = legend_dot(i);
            // the name gives way to the size; the full name is in the tooltip
            let name_label = gtk::Label::new(Some(name));
            name_label.set_xalign(0.0);
            name_label.set_ellipsize(gtk::pango::EllipsizeMode::End);
            name_label.set_hexpand(true);
            name_label.add_css_class("hx-card-text");
            let label = gtk::Label::new(None);
            label.set_xalign(1.0);
            label.add_css_class("hx-card-text");
            label.add_css_class("hx-num");
            item.append(&dot);
            item.append(&name_label);
            item.append(&label);
            self.legend.attach(&item, 0, i as i32, 1, 1);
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
