//! The six device kinds as tables of what each page shows, and the list of every page in nav order

use std::rc::Rc;
use std::sync::Arc;

use super::Page;
use super::device::{DevicePage, Item, Spec, Stat, stat};
use super::overview::{rate, split};
use crate::hx::format::{bytes, cores, hours_min};
use crate::hx::shares::group_label;
use crate::ui::chart::{self, Line};
use crate::ui::model::Ctx;

fn pink() -> &'static str {
    crate::ui::kit::pink()
}

fn opt(v: Option<f64>, f: impl Fn(f64) -> String) -> String {
    v.map_or_else(|| "—".to_string(), f)
}

fn cpu() -> Spec {
    Spec {
        id: "cpu",
        kick: "CPU · プロセッサ",
        title: "处理器",
        legend: &[],
        axis: "每秒一个点 · 纵轴 0–100%",
        list_title: "最忙的进程",
        list_desc: "按占用的核排序, 1 核 = 一个线程跑满",
        names: |m| m.dev.cpu.iter().map(|c| c.name.clone()).collect(),
        desc: |m, _| {
            let c = m.dev.cpu.as_ref().expect("named");
            format!("{} · {} 线程", c.name, c.threads.len())
        },
        lines: |_, _| (vec![Line::main("cpu")], Some(100.0)),
        big: |m, _| {
            let c = m.dev.cpu.as_ref().expect("named");
            let h = &m.hist;
            let n = c.threads.len().max(1) as f64;
            (
                format!("{:.1} / {} 核", c.total * n, c.threads.len()),
                format!(
                    "在忙的核 · 峰值 <span foreground=\"{}\">{:.1} 核</span> · 平均 {:.1} 核 · 占 {:.0}%",
                    pink(),
                    chart::peak(h, "cpu") / 100.0 * n,
                    chart::mean(h, "cpu") / 100.0 * n,
                    c.total * 100.0
                ),
            )
        },
        stats: |m, _| {
            let c = m.dev.cpu.as_ref().expect("named");
            let full = c.threads.iter().filter(|t| **t > 0.9).count();
            let idle = c.threads.iter().filter(|t| **t < 0.05).count();
            let load = std::fs::read_to_string("/proc/loadavg").unwrap_or_default();
            let l: Vec<&str> = load.split_whitespace().take(3).collect();
            vec![
                stat(
                    "频率",
                    opt(c.ghz, |g| format!("{g:.2}")),
                    " GHz",
                    "所有线程平均",
                ),
                stat("温度", opt(c.temp, |t| format!("{t:.0}")), "°C", "封装温度"),
                stat(
                    "满载线程",
                    full.to_string(),
                    format!(" / {}", c.threads.len()),
                    format!("{idle} 个几乎闲着"),
                ),
                stat(
                    "负载",
                    l.first().copied().unwrap_or("—"),
                    "",
                    format!(
                        "5 分钟 {} · 15 分钟 {}",
                        l.get(1).unwrap_or(&"—"),
                        l.get(2).unwrap_or(&"—")
                    ),
                ),
                stat(
                    "进程",
                    m.hx.as_ref()
                        .map_or(0, |h| h.analysis.snap.procs.len())
                        .to_string(),
                    " 个",
                    "正在运行",
                ),
                stat(
                    "开机",
                    crate::hx::machine::uptime_secs()
                        .map_or("—".into(), |s| format!("{:.1}", s / 3600.0)),
                    " 时",
                    "已开机",
                ),
            ]
        },
        items: |m, _| {
            let Some(h) = &m.hx else {
                return Vec::new();
            };
            let a = &h.analysis;
            let mut pids: Vec<i32> = a.snap.procs.keys().copied().collect();
            pids.sort_by(|x, y| {
                crate::hx::procs_model::cpu_of(a, *y)
                    .total_cmp(&crate::hx::procs_model::cpu_of(a, *x))
            });
            let top = pids
                .first()
                .map_or(1.0, |p| crate::hx::procs_model::cpu_of(a, *p))
                .max(1.0);
            pids.iter()
                .take(5)
                .map(|pid| {
                    let cpu = crate::hx::procs_model::cpu_of(a, *pid);
                    let at = &a.attrs[pid];
                    Item {
                        name: at.rule.map_or_else(
                            || a.snap.procs[pid].info.exe_name().to_string(),
                            |r| r.title.to_string(),
                        ),
                        sub: at.source.display(),
                        value: cores(cpu),
                        frac: cpu / top,
                    }
                })
                .collect()
        },
        info: |m, _| {
            m.dev
                .cpu
                .as_ref()
                .map(|c| c.info.clone())
                .unwrap_or_default()
        },
    }
}

fn memory() -> Spec {
    Spec {
        id: "memory",
        kick: "MEMORY · メモリ",
        title: "内存",
        legend: &[("a", "内存"), ("n", "交换")],
        axis: "每秒一个点 · 纵轴 0–100%",
        list_title: "占用最多",
        list_desc: "按来源合计内存加交换",
        names: |m| m.dev.mem.iter().map(|_| "内存".to_string()).collect(),
        desc: |m, _| {
            let x = m.dev.mem.expect("named");
            format!("共 {} · 交换 {}", bytes(x.total), bytes(x.swap_total))
        },
        lines: |_, _| (vec![Line::second("swap"), Line::main("mem")], Some(100.0)),
        big: |m, _| {
            let x = m.dev.mem.expect("named");
            let peak = chart::peak(&m.hist, "mem") / 100.0 * x.total as f64;
            (
                format!("{} / {}", bytes(x.used()), bytes(x.total)),
                format!(
                    "已用 · 还能用 {} · 峰值 <span foreground=\"{}\">{}</span>",
                    bytes(x.avail),
                    pink(),
                    bytes(peak as u64)
                ),
            )
        },
        stats: |m, _| {
            let x = m.dev.mem.expect("named");
            let (u, _) = split(&bytes(x.used()));
            let (a, au) = split(&bytes(x.avail));
            let (s, _) = split(&bytes(x.swap_used()));
            let swap_pct = x.swap_used() as f64 / x.swap_total.max(1) as f64 * 100.0;
            let mut sw = stat(
                "交换",
                s,
                format!(" / {}", bytes(x.swap_total)),
                format!("剩 {}", bytes(x.swap_free)),
            );
            sw.bad = swap_pct > 50.0;
            vec![
                stat("已用", u, format!(" / {}", bytes(x.total)), "不含缓存"),
                stat("可用", a, format!(" {au}"), "含可回收的缓存"),
                sw,
                {
                    let peak = chart::peak(&m.hist, "swap") / 100.0 * x.swap_total as f64;
                    let (v, u) = split(&bytes(peak as u64));
                    stat("交换峰值", v, format!(" {u}"), "84 秒内")
                },
                stat(
                    "来源",
                    m.hx.as_ref()
                        .map_or(0, |h| h.analysis.groups.len())
                        .to_string(),
                    " 组",
                    "见来源页",
                ),
                stat(
                    "进程",
                    m.hx.as_ref()
                        .map_or(0, |h| h.analysis.snap.procs.len())
                        .to_string(),
                    " 个",
                    "正在运行",
                ),
            ]
        },
        items: |m, _| {
            let Some(h) = &m.hx else {
                return Vec::new();
            };
            let a = &h.analysis;
            let mut gs: Vec<_> = a.groups.iter().collect();
            gs.sort_by_key(|g| std::cmp::Reverse(g.rss_bytes + g.swap_bytes));
            let top = gs.first().map_or(1, |g| g.rss_bytes + g.swap_bytes).max(1);
            gs.iter()
                .take(5)
                .map(|g| Item {
                    name: group_label(a, g),
                    sub: g.source.kind.label().into(),
                    value: bytes(g.rss_bytes + g.swap_bytes),
                    frac: (g.rss_bytes + g.swap_bytes) as f64 / top as f64,
                })
                .collect()
        },
        info: |m, _| {
            let x = m.dev.mem.unwrap_or_default();
            Arc::new(vec![
                ("总量".into(), bytes(x.total)),
                ("交换总量".into(), bytes(x.swap_total)),
                ("来自".into(), "/proc/meminfo".into()),
            ])
        },
    }
}

fn gpu() -> Spec {
    Spec {
        id: "gpu",
        kick: "GPU · グラフィックス",
        title: "显卡",
        legend: &[("a", "使用率 %"), ("n", "显存 %")],
        axis: "每秒一个点 · 纵轴 0–100%",
        list_title: "各项占用",
        list_desc: "驱动给出的数字",
        names: |m| m.dev.gpus.iter().map(|g| g.name.clone()).collect(),
        desc: |m, i| {
            let g = &m.dev.gpus[i];
            let drv = g
                .info
                .iter()
                .find(|(k, _)| k == "驱动")
                .map(|(_, v)| v.clone())
                .unwrap_or_default();
            format!("{} · 驱动 {drv}", g.name)
        },
        lines: |m, i| {
            let id = &m.dev.gpus[i].id;
            (
                vec![
                    Line::second(&format!("vram:{id}")),
                    Line::main(&format!("gpu:{id}")),
                ],
                Some(100.0),
            )
        },
        big: |m, i| {
            let g = &m.dev.gpus[i];
            let busy = opt(g.usage, |u| format!("使用率 {:.0}%", u * 100.0));
            let mut extra = Vec::new();
            if let Some(p) = g.power {
                extra.push(format!("{p:.0} W"));
            }
            if let Some(c) = g.clock {
                extra.push(format!("{:.0} MHz", c / 1e6));
            }
            if let Some(t) = g.temp {
                extra.push(format!("{t:.0}°C"));
            }
            match (g.vram_used, g.vram_total) {
                (Some(u), Some(t)) => (
                    format!("{} / {}", bytes(u), bytes(t)),
                    format!(
                        "显存 · <span foreground=\"{}\">{}</span> · {busy}",
                        pink(),
                        extra.join(" · ")
                    ),
                ),
                _ => (
                    extra.first().cloned().unwrap_or_else(|| "—".into()),
                    format!("{} · {busy}", extra.join(" · ")),
                ),
            }
        },
        stats: |m, i| {
            let g = &m.dev.gpus[i];
            let tk = format!("gtemp:{}", g.id);
            let pk = format!("gpow:{}", g.id);
            let vram = match (g.vram_used, g.vram_total) {
                (Some(u), Some(t)) => {
                    let (v, _) = split(&bytes(u));
                    stat(
                        "显存",
                        v,
                        format!(" / {}", bytes(t)),
                        format!("剩 {}", bytes(t.saturating_sub(u))),
                    )
                }
                _ => stat("显存", "—", "", "驱动没有给出"),
            };
            vec![
                vram,
                stat(
                    "温度",
                    opt(g.temp, |t| format!("{t:.0}")),
                    "°C",
                    format!("84 秒内最高 {:.0}°C", chart::peak(&m.hist, &tk)),
                ),
                stat(
                    "功耗",
                    opt(g.power, |p| format!("{p:.1}")),
                    " W",
                    format!("峰值 {:.1} W", chart::peak(&m.hist, &pk)),
                ),
                stat(
                    "核心频率",
                    opt(g.clock, |c| format!("{:.0}", c / 1e6)),
                    " MHz",
                    opt(g.vram_clock, |c| format!("显存 {:.0} MHz", c / 1e6)),
                ),
                stat(
                    "视频编码",
                    match g.encode {
                        Some(e) if e > 0.0 => "在用",
                        Some(_) => "闲着",
                        None => "—",
                    },
                    "",
                    opt(g.encode, |e| format!("引擎占用 {:.0}%", e * 100.0)),
                ),
                stat(
                    "视频解码",
                    match g.decode {
                        Some(e) if e > 0.0 => "在用",
                        Some(_) => "闲着",
                        None => "—",
                    },
                    "",
                    opt(g.decode, |e| format!("引擎占用 {:.0}%", e * 100.0)),
                ),
            ]
        },
        items: |m, i| {
            let g = &m.dev.gpus[i];
            let mut out = Vec::new();
            if let (Some(u), Some(t)) = (g.vram_used, g.vram_total) {
                out.push(Item {
                    name: "显存".into(),
                    sub: format!("共 {} · 剩 {}", bytes(t), bytes(t.saturating_sub(u))),
                    value: bytes(u),
                    frac: u as f64 / t.max(1) as f64,
                });
            }
            if let Some(p) = g.power {
                let pk = chart::peak(&m.hist, &format!("gpow:{}", g.id))
                    .max(p)
                    .max(1.0);
                out.push(Item {
                    name: "功耗".into(),
                    sub: format!("84 秒内最高 {pk:.0} W"),
                    value: format!("{p:.1} W"),
                    frac: p / pk,
                });
            }
            out.push(Item {
                name: "使用率".into(),
                sub: opt(g.clock, |c| format!("图形和计算 · 核心 {:.0} MHz", c / 1e6)),
                value: opt(g.usage, |u| format!("{:.0}%", u * 100.0)),
                frac: g.usage.unwrap_or(0.0),
            });
            for (n, v) in [("视频编码", g.encode), ("视频解码", g.decode)] {
                if let Some(v) = v {
                    out.push(Item {
                        name: n.into(),
                        sub: "媒体引擎".into(),
                        value: if v > 0.0 { "在用" } else { "闲着" }.into(),
                        frac: v,
                    });
                }
            }
            out
        },
        info: |m, i| m.dev.gpus[i].info.clone(),
    }
}

fn disk() -> Spec {
    Spec {
        id: "disk",
        kick: "DISK · ディスク",
        title: "磁盘",
        legend: &[("a", "读"), ("n", "写")],
        axis: "每秒一个点 · 纵轴随最大值",
        list_title: "上面的文件系统",
        list_desc: "挂载点和用量",
        names: |m| m.dev.disks.iter().map(|d| d.name.clone()).collect(),
        desc: |m, i| {
            let d = &m.dev.disks[i];
            format!("/dev/{} · {}", d.id, d.kind)
        },
        lines: |m, i| {
            let id = &m.dev.disks[i].id;
            (
                vec![
                    Line::second(&format!("dw:{id}")),
                    Line::main(&format!("dr:{id}")),
                ],
                None,
            )
        },
        big: |m, i| {
            let d = &m.dev.disks[i];
            let free: u64 = m
                .dev
                .fs
                .iter()
                .filter(|f| f.device.contains(&d.id))
                .map(|f| f.avail)
                .sum();
            (
                format!("读 {} · 写 {}", rate(d.a), rate(d.b)),
                format!(
                    "现在的读写 · 剩 <span foreground=\"{}\">{}</span>{}",
                    pink(),
                    bytes(free),
                    opt(d.busy, |b| format!(" · 忙碌 {:.0}% 的时间", b * 100.0))
                ),
            )
        },
        stats: |m, i| {
            let d = &m.dev.disks[i];
            let (r, ru) = split(&rate(d.a));
            let (w, wu) = split(&rate(d.b));
            let fs: Vec<_> = m
                .dev
                .fs
                .iter()
                .filter(|f| f.device.contains(&d.id))
                .collect();
            let used: u64 = fs.iter().map(|f| f.used).sum();
            let total: u64 = fs.iter().map(|f| f.total).sum();
            vec![
                stat(
                    "读",
                    r,
                    format!(" {ru}"),
                    format!(
                        "峰值 {}",
                        rate(chart::peak(&m.hist, &format!("dr:{}", d.id)))
                    ),
                ),
                stat(
                    "写",
                    w,
                    format!(" {wu}"),
                    format!(
                        "峰值 {}",
                        rate(chart::peak(&m.hist, &format!("dw:{}", d.id)))
                    ),
                ),
                {
                    let free: u64 = fs.iter().map(|f| f.avail).sum();
                    let (v, u) = split(&bytes(free));
                    stat(
                        "剩余",
                        v,
                        format!(" {u}"),
                        opt(d.busy, |b| format!("忙碌 {:.0}% 的时间", b * 100.0)),
                    )
                },
                stat(
                    "已用",
                    split(&bytes(used)).0,
                    format!(" / {}", bytes(total)),
                    format!("{} 个文件系统", fs.len()),
                ),
                stat(
                    "读过",
                    split(&bytes(d.total_a)).0,
                    format!(" {}", split(&bytes(d.total_a)).1),
                    "开机以来",
                ),
                stat(
                    "写过",
                    split(&bytes(d.total_b)).0,
                    format!(" {}", split(&bytes(d.total_b)).1),
                    "开机以来",
                ),
            ]
        },
        items: |m, i| {
            let d = &m.dev.disks[i];
            m.dev
                .fs
                .iter()
                .filter(|f| f.device.contains(&d.id))
                .map(|f| Item {
                    name: f.mount.clone(),
                    sub: f.fs_type.clone(),
                    value: format!("剩 {}", bytes(f.avail)),
                    frac: f.used_fraction(),
                })
                .collect()
        },
        info: |m, i| m.dev.disks[i].info.clone(),
    }
}

fn network() -> Spec {
    Spec {
        id: "network",
        kick: "NETWORK · ネットワーク",
        title: "网络",
        legend: &[("a", "下行"), ("n", "上行")],
        axis: "每秒一个点 · 纵轴随最大值",
        list_title: "所有网卡",
        list_desc: "下行速度",
        names: |m| m.dev.nics.iter().map(|n| n.name.clone()).collect(),
        desc: |m, i| {
            let n = &m.dev.nics[i];
            format!("{} · {}", n.name, n.kind)
        },
        lines: |m, i| {
            let id = &m.dev.nics[i].id;
            (
                vec![
                    Line::second(&format!("tx:{id}")),
                    Line::main(&format!("rx:{id}")),
                ],
                None,
            )
        },
        big: |m, i| {
            let n = &m.dev.nics[i];
            let (v, u) = split(&rate(n.a));
            (
                format!("{v} {u}"),
                format!(
                    "下行 · 上行 <span foreground=\"{}\">{}</span>",
                    pink(),
                    rate(n.b)
                ),
            )
        },
        stats: |m, i| {
            let n = &m.dev.nics[i];
            let (r, ru) = split(&rate(n.a));
            let (t, tu) = split(&rate(n.b));
            vec![
                stat(
                    "下行",
                    r,
                    format!(" {ru}"),
                    format!(
                        "峰值 {}",
                        rate(chart::peak(&m.hist, &format!("rx:{}", n.id)))
                    ),
                ),
                stat(
                    "上行",
                    t,
                    format!(" {tu}"),
                    format!(
                        "峰值 {}",
                        rate(chart::peak(&m.hist, &format!("tx:{}", n.id)))
                    ),
                ),
                stat(
                    "收到",
                    split(&bytes(n.total_a)).0,
                    format!(" {}", split(&bytes(n.total_a)).1),
                    "开机以来",
                ),
                stat(
                    "发出",
                    split(&bytes(n.total_b)).0,
                    format!(" {}", split(&bytes(n.total_b)).1),
                    "开机以来",
                ),
                stat(
                    "平均下行",
                    split(&rate(chart::mean(&m.hist, &format!("rx:{}", n.id)))).0,
                    format!(
                        " {}",
                        split(&rate(chart::mean(&m.hist, &format!("rx:{}", n.id)))).1
                    ),
                    "84 秒内",
                ),
                stat("网卡", m.dev.nics.len().to_string(), " 块", "不含虚拟网卡"),
            ]
        },
        items: |m, _| {
            let top = m.dev.nics.iter().map(|n| n.a).fold(1.0, f64::max);
            m.dev
                .nics
                .iter()
                .map(|n| Item {
                    name: n.name.clone(),
                    sub: format!("上行 {}", rate(n.b)),
                    value: rate(n.a),
                    frac: n.a / top,
                })
                .collect()
        },
        info: |m, i| m.dev.nics[i].info.clone(),
    }
}

fn battery() -> Spec {
    Spec {
        id: "battery",
        kick: "BATTERY · バッテリー",
        title: "电池",
        legend: &[],
        axis: "每秒一个点 · 纵轴 电量 0–100%",
        list_title: "状态",
        list_desc: "电源管理给出的数字",
        names: |m| m.dev.bats.iter().map(|b| b.name.clone()).collect(),
        desc: |m, i| {
            let b = &m.dev.bats[i];
            format!("{} · {}", b.name, b.state)
        },
        lines: |m, i| {
            (
                vec![Line::main(&format!("bat:{}", m.dev.bats[i].id))],
                Some(100.0),
            )
        },
        big: |m, i| {
            let b = &m.dev.bats[i];
            let left = time_left(b).map_or(String::new(), |t| format!(" · {t}"));
            match (b.energy, b.energy_full) {
                (Some(e), Some(f)) => (
                    format!("{e:.1} / {f:.1} Wh"),
                    format!(
                        "剩余电量 · <span foreground=\"{}\">{}</span>{left} · {}",
                        pink(),
                        opt(b.power, |p| format!("{p:.1} W")),
                        opt(b.charge, |c| format!("{:.0}%", c * 100.0))
                    ),
                ),
                _ => (
                    opt(b.charge, |c| format!("{:.0}%", c * 100.0)),
                    format!("电量 · {}{left}", b.state),
                ),
            }
        },
        stats: |m, i| {
            let b = &m.dev.bats[i];
            let rows: Vec<Stat> = vec![
                stat(
                    "剩余",
                    opt(b.energy, |e| format!("{e:.1}")),
                    format!(" / {} Wh", opt(b.energy_full, |f| format!("{f:.1}"))),
                    opt(b.charge, |c| format!("{} · {:.0}%", b.state, c * 100.0)),
                ),
                stat(
                    if b.charging {
                        "充满还要"
                    } else {
                        "还能用"
                    },
                    time_left(b).unwrap_or_else(|| "—".into()),
                    "",
                    "按现在的功率估算",
                ),
                stat(
                    "功率",
                    opt(b.power, |p| format!("{p:.1}")),
                    " W",
                    match (b.charging, b.power) {
                        (_, Some(p)) if p < 0.1 => "没有充放电",
                        (true, _) => "在充电",
                        (false, _) => "在放电",
                    },
                ),
                stat(
                    "满电容量",
                    opt(b.energy_full, |f| format!("{f:.1}")),
                    " Wh",
                    opt(b.health, |h| format!("设计容量的 {:.0}%", h * 100.0)),
                ),
                stat("接电", if b.charging { "是" } else { "否" }, "", ""),
                stat("电池", m.dev.bats.len().to_string(), " 块", ""),
            ];
            rows
        },
        items: |m, i| {
            let b = &m.dev.bats[i];
            vec![
                Item {
                    name: "剩余电量".into(),
                    sub: opt(b.charge, |c| format!("{} · {:.0}%", b.state, c * 100.0)),
                    value: opt(b.energy, |e| format!("{e:.1} Wh")),
                    frac: b.charge.unwrap_or(0.0),
                },
                Item {
                    name: "满电容量".into(),
                    sub: opt(b.health, |h| format!("设计容量的 {:.0}%", h * 100.0)),
                    value: opt(b.energy_full, |f| format!("{f:.1} Wh")),
                    frac: b.health.unwrap_or(0.0),
                },
            ]
        },
        info: |m, i| m.dev.bats[i].info.clone(),
    }
}

/// Time to empty while discharging, or to full while charging, at the current power draw
pub fn time_left(b: &crate::hx::devices::BatSample) -> Option<String> {
    let p = b.power.filter(|p| *p > 0.1)?;
    let e = b.energy?;
    let h = if b.charging {
        (b.energy_full? - e).max(0.0) / p
    } else {
        e / p
    };
    (h > 0.0 && h < 48.0).then(|| hours_min(h))
}

/// Every page in nav order
pub fn all(ctx: &Rc<Ctx>) -> Vec<Rc<dyn Page>> {
    let mut v: Vec<Rc<dyn Page>> = vec![
        super::overview::Overview::new(ctx),
        super::problems::Problems::new(ctx),
        super::origins::Origins::new(ctx),
        super::processes::Processes::new(ctx),
        super::apps::Apps::new(ctx),
        super::storage::Storage::new(ctx),
    ];
    for spec in [cpu(), memory(), gpu(), disk(), network(), battery()] {
        v.push(DevicePage::new(ctx, spec));
    }
    v
}
