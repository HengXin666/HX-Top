//! Overview page: a summary card of what is worth a look, four metric cards, the problems that
//! matter most, network and the five biggest groups by memory

use std::cell::{Cell, RefCell};
use std::collections::HashMap;
use std::rc::Rc;
use std::time::{Duration, Instant};

use adw::prelude::*;
use gtk::glib;

use crate::hx::machine::{self, Machine};
use crate::hx::storage::{self, mounts};
use crate::utils::units::convert_temperature;

use super::hx_metric::{Chart, Metric};
use super::hx_overview_lists::{Lists, hero_text};
use super::hx_overview_parts::{rate, set_if_changed, size, split_unit};
use super::hx_page::ResHxPage;
use super::hx_render::HxData;

/// Disk space and uptime change slowly; read them this often
const SLOW_EVERY: Duration = Duration::from_secs(30);

/// "3 小时 59 分", "2 天 5 小时", "12 分钟"
fn uptime(secs: f64) -> String {
    let s = secs as u64;
    match s {
        0..3600 => format!("{} 分钟", s / 60),
        3600..86400 => format!("{} 小时 {} 分", s / 3600, s % 3600 / 60),
        _ => format!("{} 天 {} 小时", s / 86400, s % 86400 / 3600),
    }
}

/// One upstream refresh, reduced to what the overview shows
#[derive(Default)]
pub struct Tick {
    /// (idle, total) jiffies per logical CPU
    pub cpu: Option<Vec<Option<(u64, u64)>>>,
    pub cpu_temp: Option<f64>,
    /// mean clock of all logical CPUs in Hz
    pub cpu_hz: Option<f64>,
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
    pub temp: Option<f64>,
}

/// cumulative (a, b) counters and when they were read
type IoSample = (Option<u64>, Option<u64>, Instant);

pub struct IoTick {
    pub name: String,
    pub a: Option<u64>,
    pub b: Option<u64>,
}

/// (avail, used fraction) of the filesystem holding /home, and the root's avail when it differs
#[derive(Clone, Copy, Default)]
struct Space {
    home_avail: u64,
    home_used: f64,
    root_avail: Option<u64>,
}

pub struct Overview {
    pub root: gtk::ScrolledWindow,
    /// host, processor and uptime; shown in the page header
    pub meta: gtk::Label,
    machine: Machine,
    slow_at: Cell<Option<Instant>>,
    cpu: Metric,
    mem: Metric,
    gpu: Metric,
    disk: Metric,
    lists: Rc<Lists>,
    net_rx: (gtk::Label, gtk::Label),
    net_tx: (gtk::Label, gtk::Label),
    net_iface: gtk::Label,
    prev_cpu: RefCell<Vec<Option<(u64, u64)>>>,
    prev_io: RefCell<HashMap<String, IoSample>>,
    space: Rc<Cell<Option<Space>>>,
    disk_write: Cell<f64>,
}

fn net_value(caption: &str) -> (gtk::Box, gtk::Label, gtk::Label) {
    let col = gtk::Box::new(gtk::Orientation::Vertical, 0);
    col.set_hexpand(true);
    let line = gtk::Box::new(gtk::Orientation::Horizontal, 0);
    let num = gtk::Label::new(Some("-"));
    num.add_css_class("hx-net-num");
    num.set_valign(gtk::Align::End);
    let unit = gtk::Label::new(None);
    unit.add_css_class("hx-net-unit");
    unit.set_valign(gtk::Align::End);
    line.append(&num);
    line.append(&unit);
    let cap = gtk::Label::new(Some(caption));
    cap.set_xalign(0.0);
    cap.add_css_class("hx-meta");
    col.append(&line);
    col.append(&cap);
    (col, num, unit)
}

impl Overview {
    pub fn new() -> Rc<Self> {
        let content = gtk::Box::new(gtk::Orientation::Vertical, 18);
        content.add_css_class("hx-page-content");

        let machine = Machine::read();
        let meta = gtk::Label::new(None);
        meta.set_xalign(0.0);
        meta.set_ellipsize(gtk::pango::EllipsizeMode::End);
        meta.add_css_class("hx-page-meta");

        let lists = Lists::new();

        let cpu = Metric::new("processor-symbolic", "处理器", Chart::Bars(true));
        let mem = Metric::new("memory-symbolic", "内存", Chart::Meter(false));
        let gpu = Metric::new("gpu-symbolic", "显卡", Chart::Bars(false));
        let disk = Metric::new("ssd-symbolic", "磁盘", Chart::Meter(true));
        gpu.root.set_visible(false);
        let grid = gtk::Box::new(gtk::Orientation::Horizontal, 16);
        grid.set_homogeneous(true);
        grid.set_vexpand(false);
        for m in [&cpu, &mem, &gpu, &disk] {
            grid.append(&m.root);
        }

        // network card
        let net = gtk::Box::new(gtk::Orientation::Vertical, 8);
        net.add_css_class("card");
        net.add_css_class("hx-card-body");
        let head = gtk::Box::new(gtk::Orientation::Horizontal, 8);
        head.add_css_class("hx-metric-label");
        let icon = gtk::Image::from_icon_name("ethernet-symbolic");
        icon.set_pixel_size(16);
        let title = gtk::Label::new(Some("网络"));
        title.set_xalign(0.0);
        title.set_hexpand(true);
        let net_iface = gtk::Label::new(None);
        net_iface.add_css_class("hx-metric-right");
        head.append(&icon);
        head.append(&title);
        head.append(&net_iface);
        let two = gtk::Box::new(gtk::Orientation::Horizontal, 12);
        two.set_homogeneous(true);
        let (rx_col, rx_num, rx_unit) = net_value("下行");
        let (tx_col, tx_num, tx_unit) = net_value("上行");
        two.append(&rx_col);
        two.append(&tx_col);
        net.append(&head);
        net.append(&two);

        let side = gtk::Box::new(gtk::Orientation::Vertical, 16);
        side.set_size_request(340, -1);
        side.set_hexpand(false);
        side.append(&net);
        side.append(&lists.top_card);

        let cols = gtk::Box::new(gtk::Orientation::Horizontal, 16);
        lists.problem_card.set_hexpand(true);
        cols.append(&lists.problem_card);
        cols.append(&side);

        content.append(&lists.hero);
        content.append(&grid);
        content.append(&cols);

        let clamp = adw::Clamp::builder()
            .maximum_size(1480)
            .tightening_threshold(1200)
            .child(&content)
            .build();
        let root = gtk::ScrolledWindow::builder()
            .hscrollbar_policy(gtk::PolicyType::Never)
            .child(&clamp)
            .build();

        let overview = Rc::new(Self {
            root,
            meta,
            machine,
            slow_at: Cell::default(),
            cpu,
            mem,
            gpu,
            disk,
            lists,
            net_rx: (rx_num, rx_unit),
            net_tx: (tx_num, tx_unit),
            net_iface,
            prev_cpu: RefCell::default(),
            prev_io: RefCell::default(),
            space: Rc::default(),
            disk_write: Cell::new(0.0),
        });
        overview.slow_update();
        overview
    }

    /// Called when "查看全部" or a problem's look button is pressed
    pub fn connect_more(&self, f: impl Fn() + 'static) {
        *self.lists.more.borrow_mut() = Some(Rc::new(f));
    }

    /// Uptime and disk space, every SLOW_EVERY; the disks are read off the main thread
    fn slow_update(&self) {
        if self.slow_at.get().is_some_and(|t| t.elapsed() < SLOW_EVERY) {
            return;
        }
        self.slow_at.set(Some(Instant::now()));
        let mut meta: Vec<String> = [&self.machine.host, &self.machine.cpu]
            .into_iter()
            .filter(|s| !s.is_empty())
            .cloned()
            .collect();
        if let Some(up) = machine::uptime_secs() {
            meta.push(format!("已开机 {}", uptime(up)));
        }
        set_if_changed(&self.meta, &meta.join(" · "));

        let space = self.space.clone();
        glib::spawn_future_local(async move {
            let found = gtk::gio::spawn_blocking(|| {
                let list = mounts::list();
                let home = mounts::containing(&list, &storage::home()?)?.clone();
                let root = mounts::containing(&list, std::path::Path::new("/"))
                    .filter(|r| r.mount != home.mount)
                    .map(|r| r.avail);
                Some(Space {
                    home_avail: home.avail,
                    home_used: home.used_fraction(),
                    root_avail: root,
                })
            })
            .await
            .ok()
            .flatten();
            if found.is_some() {
                space.set(found);
            }
        });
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

    /// Upstream refresh: the metric cards and network, every UI tick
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
                let mut sub = vec![format!("{} 线程", fractions.len())];
                sub.extend(tick.cpu_hz.map(|hz| format!("{:.1} GHz", hz / 1e9)));
                let temp = tick.cpu_temp.map(convert_temperature).unwrap_or_default();
                self.cpu.set(
                    &temp,
                    &format!("{:.0}", total * 100.0),
                    "%",
                    &sub.join(" · "),
                );
                self.cpu.push(total);
            }
        }

        if let Some((total, available, swap_total, swap_free)) = tick.mem {
            let used = total.saturating_sub(available);
            let (n, u) = split_unit(&size(used));
            let swap = if swap_total > 0 {
                format!("交换 {}", size(swap_total.saturating_sub(swap_free)))
            } else {
                String::new()
            };
            let frac = used as f64 / total.max(1) as f64;
            self.mem.set(
                &swap,
                &n,
                &u,
                &format!("共 {} · {:.0}%", size(total), frac * 100.0),
            );
            self.mem.set_frac(frac);
            self.mem
                .set_foot(&format!("已用 {n}"), &format!("可用 {}", size(available)));
        }

        // the GPU card follows the busiest GPU that reports usage
        let gpu = tick
            .gpus
            .iter()
            .filter(|g| g.usage.is_some())
            .max_by(|a, b| a.usage.unwrap_or(0.0).total_cmp(&b.usage.unwrap_or(0.0)));
        self.gpu.root.set_visible(gpu.is_some());
        if let Some(g) = gpu {
            let usage = g.usage.unwrap_or(0.0);
            let mut sub = vec![crate::hx::names::gpu(&g.name)];
            if let (Some(used), Some(total)) = (g.used_vram, g.total_vram) {
                sub.push(format!(
                    "显存 {} / {}",
                    split_unit(&size(used)).0,
                    size(total)
                ));
            }
            let temp = g.temp.map(convert_temperature).unwrap_or_default();
            self.gpu.set(
                &temp,
                &format!("{:.0}", usage * 100.0),
                "%",
                &sub.join(" · "),
            );
            self.gpu.push(usage);
        }

        let mut write = 0.0;
        for d in &tick.disks {
            let (_, w) = self.io_rates(&format!("disk|{}", d.name), d.a, d.b);
            write += w.unwrap_or(0.0);
        }
        self.disk_write.set(write);
        self.slow_update();
        self.update_disk();

        let mut busiest: Option<(&str, f64, f64)> = None;
        for n in &tick.nics {
            if let (Some(rx), Some(tx)) = self.io_rates(&format!("nic|{}", n.name), n.a, n.b) {
                if busiest.is_none_or(|(_, r, t)| rx + tx > r + t) {
                    busiest = Some((&n.name, rx, tx));
                }
            }
        }
        if let Some((name, rx, tx)) = busiest {
            set_if_changed(&self.net_iface, name);
            for ((num, unit), v) in [(&self.net_rx, rx), (&self.net_tx, tx)] {
                let (n, u) = split_unit(&rate(v));
                set_if_changed(num, &n);
                set_if_changed(unit, &u);
            }
        }
    }

    fn update_disk(&self) {
        let Some(s) = self.space.get() else {
            return;
        };
        let (n, u) = split_unit(&size(s.home_avail));
        self.disk.set(
            &format!("写 {}", rate(self.disk_write.get())),
            &n,
            &u,
            "/home 剩余",
        );
        self.disk.set_frac(s.home_used);
        let right = s
            .root_avail
            .map(|r| format!("/ 剩 {}", size(r)))
            .unwrap_or_default();
        self.disk
            .set_foot(&format!("/home 已用 {:.0}%", s.home_used * 100.0), &right);
    }

    /// Origin data: the summary, the top problems and the top groups, every few seconds
    pub fn apply_hx(&self, page: &ResHxPage, data: &Rc<HxData>) {
        let home = self.space.get().map(|s| s.home_avail);
        self.lists
            .set_hero(&hero_text(&data.problems, home), data.problems.len());
        self.lists.apply(page, data);
    }
}

impl std::fmt::Debug for Overview {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        f.write_str("Overview")
    }
}
