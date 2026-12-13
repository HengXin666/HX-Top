//! 总览: the mascot says how things are, the live chart and stat grid, what needs handling, who uses the most

use std::cell::RefCell;
use std::rc::Rc;
use std::time::Instant;

use adw::prelude::*;

use super::{Head, Page};
use crate::hx::format::bytes;
use crate::hx::problems::{Problem, ProblemKind};
use crate::hx::rules::Safety;
use crate::hx::shares::group_label;
use crate::ui::chart::{self, Chart, Line};
use crate::ui::dialogs;
use crate::ui::kit::{self, hbox, label, set, vbox};
use crate::ui::mascot::{Crop, Mascot};
use crate::ui::model::{Ctx, Model};
use crate::ui::palette::Tone;

pub fn split(s: &str) -> (String, String) {
    match s.split_once(' ') {
        Some((n, u)) => (n.to_string(), u.to_string()),
        None => (s.to_string(), String::new()),
    }
}

pub fn kind_short(k: ProblemKind) -> &'static str {
    match k {
        ProblemKind::IdleHeavy => "闲置占用",
        ProblemKind::Duplicate => "重复运行",
        ProblemKind::SustainedCpu => "一直很忙",
        ProblemKind::Crashes => "反复崩溃",
    }
}

pub fn uptime_text(secs: f64) -> String {
    let s = secs as u64;
    if s >= 86400 {
        format!("{} 天 {} 时", s / 86400, s % 86400 / 3600)
    } else {
        format!("{} 时 {} 分", s / 3600, s % 3600 / 60)
    }
}

/// Problems the "end what is safe" button ends
pub fn safe_problems(ps: &[Problem]) -> Vec<&Problem> {
    ps.iter()
        .filter(|p| p.safety == Some(Safety::Safe) && !p.end_pids.is_empty())
        .collect()
}

/// One cell of the stat grid: label, big number with unit, a grey line under it
pub struct Cell {
    pub root: gtk::Box,
    pub value: gtk::Label,
    pub unit: gtk::Label,
    pub sub: gtk::Label,
    pub key: gtk::Label,
}

impl Cell {
    pub fn new(key: &str) -> Self {
        let root = vbox(2, &["cell"]);
        root.set_hexpand(true);
        let key = label(key, &["l"]);
        root.append(&key);
        let line = hbox(0, &[]);
        let value = label("—", &["big", "round"]);
        let unit = label("", &["big-u"]);
        unit.set_valign(gtk::Align::End);
        unit.set_margin_bottom(4);
        line.append(&value);
        line.append(&unit);
        root.append(&line);
        let sub = label("", &["s"]);
        sub.set_ellipsize(gtk::pango::EllipsizeMode::End);
        root.append(&sub);
        Self {
            root,
            value,
            unit,
            sub,
            key,
        }
    }

    pub fn set(&self, v: &str, u: &str, s: &str, bad: bool) {
        set(&self.value, v);
        set(&self.unit, u);
        set(&self.sub, s);
        kit::toggle_class(&self.sub, "bad", bad);
    }
}

/// A 2-column grid of cells with hairlines between them, as the blog's stats box
pub fn grid(cells: &[&Cell]) -> gtk::Box {
    let card = kit::card(&[]);
    card.set_size_request(420, -1);
    card.set_hexpand(false);
    let g = gtk::Grid::new();
    g.set_column_homogeneous(true);
    g.set_vexpand(true);
    let rows = cells.len().div_ceil(2);
    for (i, c) in cells.iter().enumerate() {
        let (col, row) = ((i % 2) as i32, (i / 2) as i32);
        if col == 0 {
            c.root.add_css_class("r");
        }
        if (row as usize) < rows - 1 {
            c.root.add_css_class("b");
        }
        c.root.set_vexpand(true);
        g.attach(&c.root, col, row, 1, 1);
    }
    card.append(&g);
    card
}

/// The big chart card: a number, its label, an optional legend, the chart and the time axis
pub struct BigChart {
    pub root: gtk::Box,
    pub value: gtk::Label,
    pub caption: gtk::Label,
    pub chart: Chart,
}

impl BigChart {
    pub fn new(
        ctx: &Ctx,
        lines: Vec<Line>,
        max: Option<f64>,
        legend: &[(&str, &str)],
        height: i32,
        axis: &str,
    ) -> Self {
        let root = kit::card(&[]);
        root.set_hexpand(true);
        let inner = vbox(0, &[]);
        inner.set_margin_top(14);
        inner.set_margin_bottom(12);
        inner.set_margin_start(18);
        inner.set_margin_end(18);
        let top = hbox(10, &[]);
        let value = label("—", &["huge", "round"]);
        top.append(&value);
        let caption = label("", &["fs12", "t2"]);
        caption.set_use_markup(true);
        caption.set_valign(gtk::Align::Center);
        caption.set_margin_top(4);
        top.append(&caption);
        top.append(&kit::spacer());
        for (cls, name) in legend {
            let l = hbox(0, &[]);
            l.set_valign(gtk::Align::Center);
            let sw = hbox(0, &["legend", cls]);
            sw.set_valign(gtk::Align::Center);
            l.append(&sw);
            l.append(&label(name, &["fs12", "t3"]));
            l.set_margin_start(14);
            top.append(&l);
        }
        inner.append(&top);
        let chart = Chart::new(&ctx.model.borrow().hist, lines, max, height, true);
        chart.area.set_margin_top(10);
        chart.area.set_vexpand(true);
        inner.append(&chart.area);
        let ax = hbox(0, &[]);
        ax.set_margin_top(6);
        ax.append(&label("84 秒前", &["mono", "t3", "fs11"]));
        ax.append(&kit::spacer());
        ax.append(&label(axis, &["mono", "t3", "fs11"]));
        ax.append(&kit::spacer());
        ax.append(&label("现在", &["mono", "t3", "fs11"]));
        inner.append(&ax);
        root.append(&inner);
        Self {
            root,
            value,
            caption,
            chart,
        }
    }
}

pub struct Overview {
    ctx: Rc<Ctx>,
    root: gtk::ScrolledWindow,
    kanban: Mascot,
    hero_t: gtk::Label,
    hero_s: gtk::Label,
    end_safe: gtk::Button,
    big: BigChart,
    cells: [Cell; 6],
    prob_head: kit::Section,
    prob_list: gtk::Box,
    top_list: gtk::Box,
    built: RefCell<(String, Option<Instant>)>,
}

impl Overview {
    pub fn new(ctx: &Rc<Ctx>) -> Rc<Self> {
        let page = vbox(0, &[]);
        let hero = hbox(0, &["card", "hero"]);
        hero.set_overflow(gtk::Overflow::Hidden);
        let pic = gtk::Overlay::new();
        pic.set_size_request(176, 140);
        let kanban = Mascot::new(crate::ui::mascot::Mood::Idle, Crop::Bust, 164);
        kanban.image.set_halign(gtk::Align::Start);
        kanban.image.set_valign(gtk::Align::Start);
        kanban.image.set_margin_start(10);
        kanban.image.set_margin_top(4);
        let fill = hbox(0, &[]);
        fill.set_size_request(176, 140);
        pic.set_child(Some(&fill));
        pic.add_overlay(&kanban.image);
        pic.set_overflow(gtk::Overflow::Hidden);
        pic.set_valign(gtk::Align::End);
        hero.append(&pic);
        let bubble = vbox(0, &["bubble"]);
        bubble.set_valign(gtk::Align::Center);
        bubble.set_size_request(560, -1);
        bubble.append(&label("いまのようす · 现在", &["kick", "round", "fs11"]));
        let hero_t = label("", &["hero-t"]);
        hero_t.set_use_markup(true);
        bubble.append(&hero_t);
        let hero_s = label("", &["hero-s"]);
        hero_s.set_wrap(true);
        bubble.append(&hero_s);
        hero.append(&bubble);
        hero.append(&kit::spacer());
        let acts = vbox(8, &[]);
        acts.set_valign(gtk::Align::Center);
        let end_safe = kit::btn("结束可以关的项", &["pri"]);
        let to_problems = kit::btn("查看问题清单", &["gh"]);
        acts.append(&end_safe);
        acts.append(&to_problems);
        hero.append(&acts);
        page.append(&hero);

        let now = kit::section("现在", "每秒采样 · 窗口在后台时降频, 最小化时停", None);
        now.root.set_margin_top(20);
        page.append(&now.root);
        let row = hbox(16, &[]);
        let big = BigChart::new(
            ctx,
            vec![Line::second("gpu"), Line::main("cpu")],
            Some(100.0),
            &[("a", "处理器"), ("n", "显卡")],
            132,
            "每秒一个点 · 纵轴 0–100%",
        );
        row.append(&big.root);
        let cells = [
            Cell::new("内存"),
            Cell::new("交换"),
            Cell::new("显卡"),
            Cell::new("/home 剩"),
            Cell::new("处理器温度"),
            Cell::new("网络"),
        ];
        row.append(&grid(&cells.iter().collect::<Vec<_>>()));
        page.append(&row);

        let lists = hbox(28, &[]);
        lists.set_margin_top(20);
        let left = vbox(0, &[]);
        left.set_hexpand(true);
        let all = gtk::Button::with_label("全部 →");
        let prob_head = kit::section("需要处理", "按占用排序", Some(&all));
        left.append(&prob_head.root);
        let prob_list = vbox(0, &["lst"]);
        left.append(&prob_list);
        let right = vbox(0, &[]);
        right.set_hexpand(true);
        right.set_size_request(380, -1);
        right.append(&kit::section("占用最多", "按来源合计内存加交换", None).root);
        let top_list = vbox(0, &[]);
        right.append(&top_list);
        lists.append(&left);
        lists.append(&right);
        lists.set_homogeneous(false);
        page.append(&lists);

        let this = Rc::new(Self {
            ctx: ctx.clone(),
            root: kit::scroller(&page),
            kanban,
            hero_t,
            hero_s,
            end_safe,
            big,
            cells,
            prob_head,
            prob_list,
            top_list,
            built: RefCell::new((String::new(), None)),
        });
        let c = ctx.clone();
        to_problems.connect_clicked(move |_| c.go("problems"));
        let c = ctx.clone();
        all.connect_clicked(move |_| c.go("problems"));
        let c = ctx.clone();
        this.end_safe.connect_clicked(move |_| {
            let m = c.model.borrow();
            let Some(h) = m.hx.clone() else {
                return;
            };
            drop(m);
            let pids: Vec<i32> = safe_problems(&h.problems)
                .iter()
                .flat_map(|p| p.end_pids.iter().copied())
                .collect();
            dialogs::confirm_kill(&c, &h.analysis, &pids, "都标着可以关");
        });
        this
    }

    fn hero(&self, m: &Model) {
        self.kanban.set(m.mood);
        let home = m.home_fs();
        let full = home.is_some_and(|f| f.is_full());
        let Some(h) = &m.hx else {
            set(&self.hero_t, "正在看一眼…");
            return;
        };
        let n = h.problems.len();
        let safe = safe_problems(&h.problems);
        let freed: u64 = safe.iter().map(|p| p.rss_bytes + p.swap_bytes).sum();
        let tail = if full { ", /home 快满了" } else { "" };
        let title = if n == 0 {
            format!("都挺好, 没有要处理的{tail}")
        } else {
            format!(
                "有 <span foreground=\"{}\">{n}</span> 项值得看一眼{tail}",
                kit::pink()
            )
        };
        if self.hero_t.label() != title {
            self.hero_t.set_markup(&title);
        }
        let mut sub = Vec::new();
        if !safe.is_empty() {
            sub.push(format!(
                "其中 {} 项可以直接关, 能腾出 {}",
                safe.len(),
                bytes(freed)
            ));
        } else if n == 0 {
            sub.push(format!(
                "{} 个进程里没有闲着占内存, 重复运行或一直很忙的",
                h.analysis.snap.procs.len()
            ));
        }
        if let Some(f) = home {
            sub.push(format!("/home 只剩 {}", bytes(f.avail)));
        }
        set(&self.hero_s, &sub.join("; "));
        set_btn(&self.end_safe, &format!("结束可以关的 {} 项", safe.len()));
        self.end_safe.set_visible(!safe.is_empty());
    }

    fn stats(&self, m: &Model) {
        let d = &m.dev;
        let h = &m.hist;
        if let Some(c) = &d.cpu {
            let n = c.threads.len().max(1) as f64;
            set(&self.big.value, &format!("{:.1} 核", c.total * n));
            let cap = format!(
                "处理器在忙的核 · 共 {} 线程 · 峰值 <span foreground=\"{}\">{:.1} 核</span>",
                c.threads.len(),
                kit::pink(),
                chart::peak(h, "cpu") / 100.0 * n
            );
            if self.big.caption.label() != cap {
                self.big.caption.set_markup(&cap);
            }
        }
        self.big.chart.redraw();
        let [mem, swap, gpu, home, temp, net] = &self.cells;
        if let Some(x) = &d.mem {
            let (u, _) = split(&bytes(x.used()));
            mem.set(
                &u,
                &format!(" / {}", bytes(x.total)),
                &format!("可用 {}", bytes(x.avail)),
                false,
            );
            let (s, _) = split(&bytes(x.swap_used()));
            let pct = x.swap_used() as f64 / x.swap_total.max(1) as f64 * 100.0;
            let heavy = pct > 50.0;
            let note = if heavy { ", 换出偏多" } else { "" };
            swap.set(
                &s,
                &format!(" / {}", bytes(x.swap_total)),
                &format!("剩 {}{note}", bytes(x.swap_free)),
                heavy,
            );
        }
        match d
            .gpus
            .iter()
            .max_by(|a, b| a.usage.unwrap_or(0.0).total_cmp(&b.usage.unwrap_or(0.0)))
        {
            Some(g) => {
                set(&gpu.key, "显卡");
                let mut s = Vec::new();
                s.extend(g.power.map(|p| format!("{p:.0} W")));
                s.extend(g.temp.map(|t| format!("{t:.0}°C")));
                s.extend(g.usage.map(|u| format!("忙 {:.0}%", u * 100.0)));
                match (g.vram_used, g.vram_total) {
                    (Some(u), Some(t)) => {
                        set(&gpu.key, "显存");
                        let (v, _) = split(&bytes(u));
                        gpu.set(&v, &format!(" / {}", bytes(t)), &s.join(" · "), false);
                    }
                    _ => {
                        let (v, u) = s
                            .first()
                            .map_or(("—".to_string(), String::new()), |x| split(x));
                        gpu.set(
                            &v,
                            &format!(" {u}"),
                            &s[1.min(s.len())..].join(" · "),
                            false,
                        );
                    }
                }
            }
            None => {
                set(&gpu.key, "进程");
                let n = m.hx.as_ref().map_or(0, |h| h.analysis.snap.procs.len());
                gpu.set(&n.to_string(), " 个", "没有找到显卡", false);
            }
        }
        if let Some(f) = m.home_fs() {
            let (v, u) = split(&bytes(f.avail));
            home.set(
                &v,
                &format!(" {u}"),
                &format!("剩余 · 共 {}", bytes(f.total)),
                f.is_full(),
            );
        }
        if let Some(c) = &d.cpu {
            let load = std::fs::read_to_string("/proc/loadavg")
                .ok()
                .and_then(|s| s.split_whitespace().next().map(str::to_string))
                .unwrap_or_default();
            let t = c
                .temp
                .map(|t| format!("{t:.0}"))
                .unwrap_or_else(|| "—".into());
            temp.set(
                &t,
                "°C",
                &format!("{} 线程 · 负载 {load}", c.threads.len()),
                false,
            );
        }
        let (rx, tx) = (
            chart::last(h, "rx").unwrap_or(0.0),
            chart::last(h, "tx").unwrap_or(0.0),
        );
        let (v, u) = split(&rate(rx));
        net.set(
            &v,
            &format!(" {u}"),
            &format!("下行 · 上行 {}", rate(tx)),
            false,
        );
    }

    fn lists(&self, m: &Model) {
        let Some(h) = &m.hx else {
            return;
        };
        let a = &h.analysis;
        let key: String = h
            .problems
            .iter()
            .take(5)
            .map(|p| format!("{}{}|", p.name, p.count))
            .collect();
        let mut built = self.built.borrow_mut();
        let stale = built.1.is_none_or(|t| t.elapsed().as_secs() >= 15);
        if built.0 == key && !stale {
            return;
        }
        *built = (key, Some(Instant::now()));
        set(&self.prob_head.count, &h.problems.len().to_string());
        kit::clear(&self.prob_list);
        if h.problems.is_empty() {
            let r = hbox(14, &["row"]);
            r.append(&label("没有要处理的, 一切正常", &["t3", "fs13"]));
            self.prob_list.append(&r);
        }
        for p in h.problems.iter().take(5) {
            self.prob_list.append(&problem_row(&self.ctx, p, false));
        }
        kit::clear(&self.top_list);
        let mut groups: Vec<_> = a.groups.iter().collect();
        groups.sort_by_key(|g| std::cmp::Reverse(g.rss_bytes + g.swap_bytes));
        let max = groups
            .first()
            .map_or(1, |g| g.rss_bytes + g.swap_bytes)
            .max(1);
        for (i, g) in groups.iter().take(5).enumerate() {
            let total = g.rss_bytes + g.swap_bytes;
            let name = group_label(a, g);
            let r = hbox(12, &["trow"]);
            let hint = g.source.name.clone();
            r.append(&kit::tile(&[&hint, &name], &name, 26));
            let col = vbox(6, &[]);
            col.set_hexpand(true);
            let line = hbox(8, &[]);
            let n = label(&name, &["tn"]);
            n.set_ellipsize(gtk::pango::EllipsizeMode::End);
            line.append(&n);
            let kind = g
                .workspace
                .project
                .as_deref()
                .and_then(|p| p.file_name())
                .map_or_else(
                    || g.source.kind.label().to_string(),
                    |p| p.to_string_lossy().into_owned(),
                );
            let k = kit::elabel(&kind, &["tk"]);
            line.append(&k);
            line.append(&label(&bytes(total), &["val", "mono"]));
            col.append(&line);
            let meter = kit::Meter::new(4);
            meter.set(
                total as f64 / max as f64,
                if i == 0 { Tone::Accent } else { Tone::Neutral },
            );
            col.append(&meter.area);
            r.append(&col);
            self.top_list.append(&r);
        }
    }
}

/// "容器 9cfef700cc43 (pid 2100)" reads as "容器 9cfef700cc43" in a list
pub fn without_pid(s: &str) -> &str {
    match s.rfind(" (pid ") {
        Some(i) if s.ends_with(')') => &s[..i],
        _ => s,
    }
}

pub fn set_btn(b: &gtk::Button, text: &str) {
    if b.label().as_deref() != Some(text) {
        b.set_label(text);
    }
}

pub fn rate(b: f64) -> String {
    if b >= 1048576.0 {
        format!("{:.1} MB/s", b / 1048576.0)
    } else {
        format!("{:.0} KB/s", b / 1024.0)
    }
}

/// A problem in the blog list style: kind, name with its safety tag, where it came from, size, end button
pub fn problem_row(ctx: &Rc<Ctx>, p: &Problem, with_tile: bool) -> gtk::Box {
    let r = hbox(14, &["row"]);
    if with_tile {
        r.append(&kit::tile(&[&p.name], &p.name, 30));
    } else {
        r.append(&label(kind_short(p.kind), &["cat"]));
    }
    let main = vbox(1, &[]);
    main.set_hexpand(true);
    let t = hbox(8, &["t"]);
    let name = label(&p.name, &[]);
    name.set_ellipsize(gtk::pango::EllipsizeMode::End);
    t.append(&name);
    if p.count > 1 && p.kind != ProblemKind::Crashes {
        t.append(&label(&format!("× {}", p.count), &["mono", "t3", "fs12"]));
    }
    t.append(&kit::safety_tag(p.safety));
    main.append(&t);
    let mut sub = vec![without_pid(&p.source).to_string()];
    if p.workspace.chars().any(char::is_alphanumeric) {
        sub.push(p.workspace.clone());
    }
    if p.runtime_secs > 0.0 {
        sub.push(format!("已运行 {}", uptime_text(p.runtime_secs)));
    }
    main.append(&kit::elabel(&sub.join(" · "), &["s"]));
    r.append(&main);
    let val = if p.kind == ProblemKind::SustainedCpu {
        crate::hx::format::cores(p.cpu_percent)
    } else if p.kind == ProblemKind::Crashes {
        format!("{} 次", p.count)
    } else {
        bytes(p.rss_bytes + p.swap_bytes)
    };
    r.append(&label(&val, &["val", "mono"]));
    let end = kit::btn("结束", &["gh", "sm"]);
    end.set_valign(gtk::Align::Center);
    let keep = p.safety == Some(Safety::Keep) || p.end_pids.is_empty();
    if keep {
        end.set_label(if p.end_pids.is_empty() {
            "看看"
        } else {
            "别关"
        });
        end.set_sensitive(!p.end_pids.is_empty() && p.safety != Some(Safety::Keep));
    }
    let pids = p.end_pids.clone();
    let c = ctx.clone();
    end.connect_clicked(move |_| {
        let Some(h) = c.model.borrow().hx.clone() else {
            return;
        };
        dialogs::confirm_kill(&c, &h.analysis, &pids, "");
    });
    r.append(&end);
    r
}

impl Page for Overview {
    fn id(&self) -> &'static str {
        "overview"
    }
    fn root(&self) -> gtk::Widget {
        self.root.clone().upcast()
    }
    fn head(&self, m: &Model) -> Head {
        let mut d = vec![m.machine.host.clone()];
        if let Some(c) = &m.dev.cpu {
            d.push(c.name.clone());
        }
        if let Some(up) = crate::hx::machine::uptime_secs() {
            d.push(format!("已开机 {}", uptime_text(up)));
        }
        Head {
            kick: "OVERVIEW · そうらん",
            title: "总览",
            desc: d.join(" · "),
        }
    }
    fn needs_hx(&self) -> bool {
        true
    }
    fn update(&self, m: &Model) {
        self.hero(m);
        self.stats(m);
        self.lists(m);
    }
}
