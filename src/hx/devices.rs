//! Device sampling for the GUI: CPU, memory, GPUs, disks, network and batteries as plain numbers;
//! rates are worked out here so the UI thread only stores and draws them

use std::collections::HashMap;
use std::path::PathBuf;
use std::sync::Arc;
use std::time::Instant;

use super::names;
use super::storage::mounts::{self, Filesystem};
use crate::utils::battery::{Battery, BatteryData};
use crate::utils::cpu::{CpuData, CpuInfo};
use crate::utils::drive::{Drive, DriveData};
use crate::utils::gpu::{Gpu, GpuData};
use crate::utils::memory::MemoryData;
use crate::utils::network::{NetworkData, NetworkInterface};

pub type Info = Arc<Vec<(String, String)>>;

#[derive(Debug, Clone, Default)]
pub struct CpuSample {
    pub total: f64,
    pub threads: Vec<f64>,
    pub temp: Option<f64>,
    pub ghz: Option<f64>,
    pub name: String,
    pub info: Info,
}

#[derive(Debug, Clone, Copy, Default)]
pub struct MemSample {
    pub total: u64,
    pub avail: u64,
    pub swap_total: u64,
    pub swap_free: u64,
}

impl MemSample {
    pub fn used(&self) -> u64 {
        self.total.saturating_sub(self.avail)
    }
    pub fn swap_used(&self) -> u64 {
        self.swap_total.saturating_sub(self.swap_free)
    }
}

#[derive(Debug, Clone, Default)]
pub struct GpuSample {
    pub id: String,
    pub name: String,
    pub usage: Option<f64>,
    pub vram_used: Option<u64>,
    pub vram_total: Option<u64>,
    pub temp: Option<f64>,
    pub power: Option<f64>,
    pub clock: Option<f64>,
    pub vram_clock: Option<f64>,
    pub encode: Option<f64>,
    pub decode: Option<f64>,
    pub info: Info,
}

/// A disk or a network interface: `a` is read or download, `b` write or upload, in bytes per second
#[derive(Debug, Clone, Default)]
pub struct IoSample {
    pub id: String,
    pub name: String,
    pub kind: String,
    pub a: f64,
    pub b: f64,
    pub total_a: u64,
    pub total_b: u64,
    /// Fraction of time the disk was busy
    pub busy: Option<f64>,
    pub info: Info,
}

#[derive(Debug, Clone, Default)]
pub struct BatSample {
    pub id: String,
    pub name: String,
    pub charge: Option<f64>,
    pub power: Option<f64>,
    pub health: Option<f64>,
    /// Wh left and Wh when full, from energy_* or charge_* × voltage
    pub energy: Option<f64>,
    pub energy_full: Option<f64>,
    pub state: String,
    pub charging: bool,
    pub info: Info,
}

#[derive(Debug, Clone, Default)]
pub struct Devices {
    pub cpu: Option<CpuSample>,
    pub mem: Option<MemSample>,
    pub gpus: Vec<GpuSample>,
    pub disks: Vec<IoSample>,
    pub nics: Vec<IoSample>,
    pub bats: Vec<BatSample>,
    pub fs: Arc<Vec<Filesystem>>,
}

#[derive(Default)]
struct Prev {
    cpu: Vec<Option<(u64, u64)>>,
    io: HashMap<PathBuf, (Instant, u64, u64, u64)>,
}

/// Which device kinds to read; the CLI switches turn kinds off
#[derive(Debug, Clone, Copy)]
pub struct Enabled {
    pub cpu: bool,
    pub mem: bool,
    pub gpu: bool,
    pub disk: bool,
    pub net: bool,
    pub bat: bool,
}

pub struct DeviceWorker {
    on: Enabled,
    logical: usize,
    gpus: Vec<Gpu>,
    prev: Prev,
    infos: HashMap<String, Info>,
    cpu_name: String,
    fs: Arc<Vec<Filesystem>>,
    fs_at: Option<Instant>,
}

fn kv(pairs: &[(&str, Option<String>)]) -> Info {
    Arc::new(
        pairs
            .iter()
            .map(|(k, v)| {
                (
                    k.to_string(),
                    v.clone().unwrap_or_else(|| "驱动没有给出".to_string()),
                )
            })
            .collect(),
    )
}

fn rate(prev: Option<&(Instant, u64, u64, u64)>, now: Instant, a: u64, b: u64) -> (f64, f64) {
    match prev {
        Some((t, pa, pb, _)) => {
            let dt = now.duration_since(*t).as_secs_f64().max(0.001);
            (
                a.saturating_sub(*pa) as f64 / dt,
                b.saturating_sub(*pb) as f64 / dt,
            )
        }
        None => (0.0, 0.0),
    }
}

impl DeviceWorker {
    pub fn new(on: Enabled) -> Self {
        let info = CpuInfo::get().unwrap_or_default();
        let logical = info.logical_cpus.unwrap_or_else(num_cpus::get);
        let model = info.model_name.clone().unwrap_or_default();
        let mut infos = HashMap::new();
        infos.insert(
            "cpu".to_string(),
            kv(&[
                ("型号", info.model_name.clone()),
                ("架构", info.architecture.clone()),
                ("逻辑核心", info.logical_cpus.map(|n| n.to_string())),
                ("物理核心", info.physical_cpus.map(|n| n.to_string())),
                ("插槽", info.sockets.map(|n| n.to_string())),
                ("虚拟化", info.virtualization.clone()),
                (
                    "最高频率",
                    info.max_speed.map(|hz| format!("{:.2} GHz", hz / 1e9)),
                ),
            ]),
        );
        let gpus = if on.gpu {
            Gpu::get_gpus().unwrap_or_default()
        } else {
            Vec::new()
        };
        Self {
            on,
            logical,
            gpus,
            prev: Prev::default(),
            infos,
            cpu_name: names::cpu(&model),
            fs: Arc::new(Vec::new()),
            fs_at: None,
        }
    }

    fn info(&mut self, id: &str, make: impl FnOnce() -> Info) -> Info {
        self.infos
            .entry(id.to_string())
            .or_insert_with(make)
            .clone()
    }

    pub fn sample(&mut self) -> Devices {
        let now = Instant::now();
        let cpu = self.on.cpu.then(|| self.cpu());
        let mem = self
            .on
            .mem
            .then(MemoryData::new)
            .and_then(Result::ok)
            .map(|m| MemSample {
                total: m.total_mem as u64,
                avail: m.available_mem as u64,
                swap_total: m.total_swap as u64,
                swap_free: m.free_swap as u64,
            });
        let gpus = self.gpus.clone().iter().map(|g| self.gpu(g)).collect();
        let disks = if self.on.disk {
            self.disks(now)
        } else {
            Vec::new()
        };
        let nics = if self.on.net {
            self.nics(now)
        } else {
            Vec::new()
        };
        let bats = if self.on.bat { self.bats() } else { Vec::new() };
        if self.fs_at.is_none_or(|t| t.elapsed().as_secs() >= 30) {
            self.fs = Arc::new(mounts::list());
            self.fs_at = Some(now);
        }
        Devices {
            cpu,
            mem,
            gpus,
            disks,
            nics,
            bats,
            fs: self.fs.clone(),
        }
    }

    fn cpu(&mut self) -> CpuSample {
        let data = CpuData::new(self.logical);
        let new: Vec<Option<(u64, u64)>> = data
            .new_thread_usages
            .iter()
            .map(|u| u.as_ref().ok().copied())
            .collect();
        let threads: Vec<f64> = new
            .iter()
            .zip(self.prev.cpu.iter().chain(std::iter::repeat(&None)))
            .map(|(n, o)| match (n, o) {
                (Some((ni, nt)), Some((oi, ot))) => {
                    let total = nt.saturating_sub(*ot) as f64;
                    let idle = ni.saturating_sub(*oi) as f64;
                    if total > 0.0 {
                        (1.0 - idle / total).clamp(0.0, 1.0)
                    } else {
                        0.0
                    }
                }
                _ => 0.0,
            })
            .collect();
        self.prev.cpu = new;
        let total = if threads.is_empty() {
            0.0
        } else {
            threads.iter().sum::<f64>() / threads.len() as f64
        };
        let f: Vec<u64> = data.frequencies.iter().flatten().copied().collect();
        CpuSample {
            total,
            threads,
            temp: data.temperature.ok().map(f64::from),
            ghz: (!f.is_empty()).then(|| f.iter().sum::<u64>() as f64 / f.len() as f64 / 1e9),
            name: self.cpu_name.clone(),
            info: self.infos["cpu"].clone(),
        }
    }

    fn gpu(&mut self, gpu: &Gpu) -> GpuSample {
        let d = GpuData::new(gpu);
        let id = gpu.gpu_identifier().to_string();
        let full = gpu.name().unwrap_or_else(|_| "显卡".into());
        let info = self.info(&format!("gpu-{id}"), || {
            kv(&[
                ("名称", Some(full.clone())),
                ("驱动", Some(gpu.driver().to_string())),
                ("显存总量", d.total_vram.map(super::format::bytes)),
                ("功耗上限", d.power_cap.map(|w| format!("{w:.0} W"))),
                ("位置", Some(id.clone())),
            ])
        });
        GpuSample {
            name: names::gpu(&full),
            id,
            usage: d.usage_fraction,
            vram_used: d.used_vram,
            vram_total: d.total_vram,
            temp: d.temperature,
            power: d.power_usage,
            clock: d.clock_speed,
            vram_clock: d.vram_speed,
            encode: d.encode_fraction,
            decode: d.decode_fraction,
            info,
        }
    }

    fn disks(&mut self, now: Instant) -> Vec<IoSample> {
        let mut out = Vec::new();
        for path in Drive::get_sysfs_paths().unwrap_or_default() {
            let d = DriveData::new(&path);
            if d.is_virtual {
                continue;
            }
            let st = |k: &str| d.disk_stats.get(k).map_or(0, |v| *v as u64);
            let (r, w, busy) = (
                st("read_sectors") * 512,
                st("write_sectors") * 512,
                st("io_ticks"),
            );
            let prev = self.prev.io.get(&path);
            let (a, b) = rate(prev, now, r, w);
            let busy_frac = prev.map(|(t, _, _, pb)| {
                let ms = now.duration_since(*t).as_secs_f64() * 1000.0;
                (busy.saturating_sub(*pb) as f64 / ms.max(1.0)).clamp(0.0, 1.0)
            });
            self.prev.io.insert(path.clone(), (now, r, w, busy));
            let dev = d.inner.block_device.clone();
            let model = d.inner.model.clone();
            let name = model
                .as_deref()
                .map(names::disk)
                .unwrap_or_else(|| dev.clone());
            let kind = d.inner.drive_type.to_string();
            let cap = d.capacity.as_ref().ok().copied();
            let info = self.info(&format!("drive-{dev}"), || {
                kv(&[
                    ("型号", model.clone()),
                    ("设备", Some(format!("/dev/{dev}"))),
                    ("类型", Some(kind.clone())),
                    ("容量", cap.map(super::format::bytes)),
                    ("接口", d.link.as_ref().ok().map(ToString::to_string)),
                ])
            });
            out.push(IoSample {
                id: dev,
                name,
                kind,
                a,
                b,
                total_a: r,
                total_b: w,
                busy: busy_frac,
                info,
            });
        }
        out
    }

    fn nics(&mut self, now: Instant) -> Vec<IoSample> {
        let mut out = Vec::new();
        for path in NetworkInterface::get_sysfs_paths().unwrap_or_default() {
            let n = NetworkData::new(&path);
            if n.is_virtual {
                continue;
            }
            let rx = n.received_bytes.as_ref().map_or(0, |b| *b as u64);
            let tx = n.sent_bytes.as_ref().map_or(0, |b| *b as u64);
            let (a, b) = rate(self.prev.io.get(&path), now, rx, tx);
            self.prev.io.insert(path.clone(), (now, rx, tx, 0));
            let iface = n.inner.interface_name.to_string_lossy().into_owned();
            let kind = n.inner.interface_type.to_string();
            let inner = &n.inner;
            let info = self.info(&format!("network-{iface}"), || {
                kv(&[
                    ("名称", Some(n.display_name.clone())),
                    ("接口", Some(iface.clone())),
                    ("类型", Some(kind.clone())),
                    ("驱动", inner.driver_name.clone()),
                    ("速率", inner.speed.map(|s| format!("{s} Mb/s"))),
                    ("硬件地址", inner.hw_address.clone()),
                ])
            });
            out.push(IoSample {
                id: iface.clone(),
                name: iface,
                kind,
                a,
                b,
                total_a: rx,
                total_b: tx,
                busy: None,
                info,
            });
        }
        out
    }

    fn bats(&mut self) -> Vec<BatSample> {
        let mut out = Vec::new();
        for path in Battery::get_sysfs_paths().unwrap_or_default() {
            let b = BatteryData::new(&path);
            let id = path
                .file_name()
                .map(|n| n.to_string_lossy().into_owned())
                .unwrap_or_default();
            let inner = &b.inner;
            let cycles = b.charge_cycles.as_ref().ok().map(ToString::to_string);
            let info = self.info(&format!("battery-{id}"), || {
                kv(&[
                    ("厂商", inner.manufacturer.clone()),
                    ("型号", inner.model_name.clone()),
                    ("技术", Some(inner.technology.to_string())),
                    (
                        "设计容量",
                        inner.design_capacity.map(|wh| format!("{wh:.1} Wh")),
                    ),
                    ("循环次数", cycles),
                ])
            });
            let state = b
                .state
                .as_ref()
                .map(ToString::to_string)
                .unwrap_or_default();
            let charging = matches!(
                b.state.as_ref(),
                Ok(crate::utils::battery::State::Charging | crate::utils::battery::State::Full)
            );
            out.push(BatSample {
                name: inner.display_name(),
                id,
                charge: b.charge.as_ref().ok().copied(),
                power: b.power_usage.as_ref().ok().copied(),
                health: b.health.as_ref().ok().copied(),
                energy: energy_wh(&path, "now"),
                energy_full: energy_wh(&path, "full"),
                state,
                charging,
                info,
            });
        }
        out
    }
}

/// `energy_<which>` in Wh, else `charge_<which>` (µAh) times the design voltage
fn energy_wh(path: &std::path::Path, which: &str) -> Option<f64> {
    let read = |n: &str| -> Option<f64> {
        std::fs::read_to_string(path.join(n))
            .ok()?
            .trim()
            .parse::<f64>()
            .ok()
    };
    if let Some(e) = read(&format!("energy_{which}")) {
        return Some(e / 1e6);
    }
    let c = read(&format!("charge_{which}"))?;
    let v = read("voltage_min_design").or_else(|| read("voltage_now"))?;
    Some(c * v / 1e12)
}
