//! The profile column: the mascot's avatar, the wordmark, what is running, the TOC nav with live values

use std::collections::HashMap;
use std::rc::Rc;

use adw::prelude::*;

use crate::hx::origin::SourceKind;
use crate::hx::shares::group_label;
use crate::ui::kit::{self, hbox, label, set, vbox};
use crate::ui::mascot::{Crop, Mascot, Mood};
use crate::ui::model::{Ctx, Model};

pub const NAV: [(&str, &str); 12] = [
    ("overview", "总览"),
    ("problems", "问题清单"),
    ("origins", "来源"),
    ("processes", "进程"),
    ("apps", "应用"),
    ("storage", "存储"),
    ("cpu", "处理器"),
    ("memory", "内存"),
    ("gpu", "显卡"),
    ("disk", "磁盘"),
    ("network", "网络"),
    ("battery", "电池"),
];

pub struct Sidebar {
    pub root: gtk::Box,
    avatar: Mascot,
    host: gtk::Label,
    chips: gtk::Box,
    rows: HashMap<&'static str, (gtk::Button, gtk::Label)>,
    bat: gtk::Label,
    bat_key: gtk::Label,
}

pub fn compact_rate(b: f64) -> String {
    if b >= 1024.0 * 1024.0 {
        format!("{:.1}M", b / 1048576.0)
    } else {
        format!("{:.0}K", b / 1024.0)
    }
}

impl Sidebar {
    pub fn new(ctx: &Rc<Ctx>) -> Self {
        let root = vbox(0, &["side"]);
        root.set_size_request(256, -1);
        root.set_hexpand(false);
        let prof = vbox(0, &["prof"]);
        let top = hbox(12, &[]);
        let ava = gtk::Overlay::new();
        ava.add_css_class("ava");
        ava.set_size_request(52, 52);
        ava.set_overflow(gtk::Overflow::Hidden);
        ava.set_valign(gtk::Align::Center);
        let avatar = Mascot::new(Mood::Idle, Crop::Head, 62);
        avatar.image.set_halign(gtk::Align::Center);
        avatar.image.set_valign(gtk::Align::Start);
        avatar.image.set_margin_top(1);
        let fill = hbox(0, &[]);
        fill.set_size_request(52, 52);
        ava.set_child(Some(&fill));
        ava.add_overlay(&avatar.image);
        top.append(&ava);
        let words = vbox(6, &[]);
        words.set_valign(gtk::Align::Center);
        words.append(&label("HX-Top", &["wm", "round"]));
        words.append(&label("きょうも かるく いこう", &["tagline", "round"]));
        top.append(&words);
        prof.append(&top);
        let host = label("", &["host"]);
        host.set_ellipsize(gtk::pango::EllipsizeMode::End);
        host.set_max_width_chars(10);
        prof.append(&host);
        let chips = hbox(5, &[]);
        chips.set_margin_top(9);
        prof.append(&chips);
        let handle = gtk::WindowHandle::new();
        handle.set_child(Some(&prof));
        root.append(&handle);

        let nav = vbox(0, &[]);
        nav.set_margin_top(16);
        nav.set_vexpand(true);
        let mut rows = HashMap::new();
        for (i, (id, name)) in NAV.iter().enumerate() {
            if i == 0 {
                let g = label("页面", &["grp", "round"]);
                g.set_margin_top(2);
                nav.append(&g);
            } else if i == 6 {
                nav.append(&label("设备 · デバイス", &["grp", "round"]));
            }
            let b = gtk::Button::new();
            b.add_css_class("nav-row");
            let inner = hbox(0, &[]);
            let line = hbox(0, &["nav-line"]);
            line.set_valign(gtk::Align::Center);
            inner.append(&line);
            inner.append(&label(name, &[]));
            inner.append(&kit::spacer());
            let v = label("", &["v", "mono"]);
            inner.append(&v);
            b.set_child(Some(&inner));
            let c = ctx.clone();
            let id_s: &'static str = id;
            b.connect_clicked(move |_| c.go(id_s));
            nav.append(&b);
            rows.insert(*id, (b, v));
        }
        root.append(&nav);

        let foot = gtk::Grid::new();
        foot.add_css_class("foot");
        foot.set_row_spacing(4);
        foot.set_column_spacing(10);
        let bat_key = label("电池", &[]);
        let bat = label("", &["fv", "mono"]);
        bat.set_hexpand(true);
        bat.set_xalign(1.0);
        foot.attach(&bat_key, 0, 0, 1, 1);
        foot.attach(&bat, 1, 0, 1, 1);
        foot.attach(&label("采集", &[]), 0, 1, 1, 1);
        let rate = label("每秒 · 后台降频", &["fv"]);
        rate.set_xalign(1.0);
        foot.attach(&rate, 1, 1, 1, 1);
        root.append(&foot);

        Self {
            root,
            avatar,
            host,
            chips,
            rows,
            bat,
            bat_key,
        }
    }

    pub fn set_active(&self, id: &str) {
        for (k, (b, _)) in &self.rows {
            kit::toggle_class(b, "on", *k == id);
        }
    }

    fn value(&self, id: &str, text: &str, bad: bool) {
        if let Some((_, v)) = self.rows.get(id) {
            set(v, text);
            kit::toggle_class(v, "bad", bad);
        }
    }

    pub fn update(&self, m: &Model) {
        self.avatar.set(m.mood);
        let procs = m.hx.as_ref().map(|h| h.analysis.snap.procs.len());
        let mut host = vec![m.machine.host.clone(), m.machine.os.clone()];
        host.extend(procs.map(|n| format!("{n} 个进程")));
        set(&self.host, &host.join(" · "));

        if let Some(h) = &m.hx {
            let a = &h.analysis;
            self.value("problems", &h.problems.len().to_string(), false);
            self.value("origins", &a.groups.len().to_string(), false);
            self.value("processes", &a.snap.procs.len().to_string(), false);
            if m.ticks % 15 == 1 || self.chips.first_child().is_none() {
                kit::clear(&self.chips);
                self.chips.append(&label("在跑", &["running-lab"]));
                let mut seen = Vec::new();
                for g in a.groups.iter().filter(|g| {
                    matches!(
                        g.source.kind,
                        SourceKind::App | SourceKind::Ide | SourceKind::Agent
                    )
                }) {
                    let mut name = group_label(a, g);
                    if name.chars().count() > 10 {
                        name = name.chars().take(9).collect::<String>() + "…";
                    }
                    if seen.contains(&name) {
                        continue;
                    }
                    seen.push(name.clone());
                    let chip = label(&name, &["chip"]);
                    chip.set_valign(gtk::Align::Center);
                    self.chips.append(&chip);
                    if seen.len() == 3 {
                        break;
                    }
                }
            }
        }
        if let Some(fs) = m.home_fs() {
            self.value(
                "storage",
                &format!("剩 {}", crate::hx::format::bytes(fs.avail)),
                fs.is_full(),
            );
        }
        let d = &m.dev;
        if let Some(c) = &d.cpu {
            let busy = c.total * c.threads.len() as f64;
            self.value("cpu", &format!("{busy:.1} 核"), false);
        }
        if let Some(mem) = &d.mem {
            self.value("memory", &crate::hx::format::bytes(mem.used()), false);
        }
        // the busiest GPU's VRAM, else its power draw
        let gpu = d
            .gpus
            .iter()
            .max_by(|a, b| a.usage.unwrap_or(0.0).total_cmp(&b.usage.unwrap_or(0.0)))
            .and_then(|g| {
                g.vram_used
                    .map(crate::hx::format::bytes)
                    .or_else(|| g.power.map(|p| format!("{p:.0} W")))
            });
        self.value("gpu", &gpu.unwrap_or_default(), false);
        self.value("disk", &format!("{} 块", d.disks.len()), false);
        self.value(
            "network",
            &compact_rate(d.nics.iter().map(|n| n.a).sum()),
            false,
        );
        let bat = d.bats.first();
        let bat_text = |b: &crate::hx::devices::BatSample| {
            b.energy
                .map(|e| format!("{e:.0} Wh"))
                .or_else(|| b.charge.map(|c| format!("{:.0}%", c * 100.0)))
                .unwrap_or_default()
        };
        self.value("battery", &bat.map(bat_text).unwrap_or_default(), false);
        for (id, shown) in [("gpu", !d.gpus.is_empty()), ("battery", bat.is_some())] {
            if let Some((b, _)) = self.rows.get(id) {
                b.set_visible(shown);
            }
        }
        self.bat_key.set_visible(bat.is_some());
        self.bat.set_visible(bat.is_some());
        if let Some(b) = bat {
            let left = crate::ui::pages::devices::time_left(b);
            let st = match (b.charging, left) {
                (true, Some(t)) => format!("接电 · {t} 充满"),
                (true, None) => "接电".to_string(),
                (false, Some(t)) => format!("还能用 {t}"),
                (false, None) => "未充电".to_string(),
            };
            set(&self.bat, &format!("{} · {st}", bat_text(b)));
        }
    }
}
