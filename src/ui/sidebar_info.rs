//! Live text on the sidebar tiles, built from the data the refresh thread already gathered

use std::collections::HashMap;
use std::time::{Duration, Instant};

use crate::hx::format::bytes;
use crate::hx::names;
use crate::hx::storage::mounts::{self, Filesystem};
use crate::ui::pages::hx_overview_parts::{rate, used_of};
use crate::utils::cpu::CpuData;
use crate::utils::drive::DriveData;
use crate::utils::gpu::GpuData;
use crate::utils::memory::MemoryData;
use crate::utils::network::NetworkData;
use crate::utils::units::convert_temperature;

/// statvfs on the mounted filesystems is the only read of its own here, so it runs rarely
const MOUNTS_EVERY: Duration = Duration::from_secs(30);
/// Roughly what fits on one 12 px meta line at the sidebar's width, Han counted double
const META_BUDGET: usize = 40;

pub type Info = (String, String);

#[derive(Debug, Default)]
pub struct SidebarInfo {
    counters: HashMap<String, (Instant, u64, u64)>,
    mounts: Vec<Filesystem>,
    mounts_at: Option<Instant>,
}

fn width(s: &str) -> usize {
    s.chars()
        .map(|c| {
            if c.is_ascii() || c == '·' || c == '\u{a0}' {
                1
            } else {
                2
            }
        })
        .sum()
}

/// Joins the parts with " · " in order, leaving out a later part that would not fit
pub fn fit(parts: &[String]) -> String {
    let mut out = String::new();
    for p in parts.iter().filter(|p| !p.is_empty()) {
        if out.is_empty() {
            out.push_str(p);
        } else if width(&out) + 3 + width(p) <= META_BUDGET {
            out.push_str(" · ");
            out.push_str(p);
        }
    }
    out
}

fn pct(f: f64) -> String {
    format!("{:.0}%", (f * 100.0).clamp(0.0, 100.0))
}

/// "3.0/12 GB": the tile has no room for the spaces the overview puts around the slash
fn compact(used: u64, total: u64) -> String {
    used_of(used, total).replace("\u{a0}/\u{a0}", "/")
}

fn ghz(hz: f64) -> String {
    format!("{:.1} GHz", hz / 1e9)
}

impl SidebarInfo {
    fn rates(&mut self, key: &str, a: Option<u64>, b: Option<u64>) -> Option<(f64, f64)> {
        let (a, b) = (a?, b?);
        let now = Instant::now();
        let (t, pa, pb) = self.counters.insert(key.to_string(), (now, a, b))?;
        let dt = now.duration_since(t).as_secs_f64();
        (dt > 0.05).then(|| {
            (
                a.saturating_sub(pa) as f64 / dt,
                b.saturating_sub(pb) as f64 / dt,
            )
        })
    }

    fn mounts(&mut self) -> &[Filesystem] {
        if self.mounts_at.is_none_or(|t| t.elapsed() >= MOUNTS_EVERY) {
            self.mounts = mounts::list();
            self.mounts_at = Some(Instant::now());
        }
        &self.mounts
    }

    pub fn cpu(model: Option<&str>, usage: f64, data: &CpuData) -> Info {
        let freqs: Vec<u64> = data.frequencies.iter().flatten().copied().collect();
        let freq = if freqs.is_empty() {
            String::new()
        } else {
            ghz(freqs.iter().sum::<u64>() as f64 / freqs.len() as f64)
        };
        let temp = data
            .temperature
            .as_ref()
            .ok()
            .map(|t| convert_temperature(f64::from(*t)))
            .unwrap_or_default();
        let name = model.map(names::cpu).unwrap_or_default();
        (pct(usage), fit(&[name, freq, temp]))
    }

    pub fn memory(m: &MemoryData) -> Info {
        let (total, avail) = (m.total_mem as u64, m.available_mem as u64);
        let used = total.saturating_sub(avail);
        let fraction = if total > 0 {
            used as f64 / total as f64
        } else {
            0.0
        };
        let swap = if m.total_swap > 0 {
            let used = m.total_swap.saturating_sub(m.free_swap) as u64;
            format!("交换 {}", bytes(used))
        } else {
            String::new()
        };
        (pct(fraction), fit(&[compact(used, total), swap]))
    }

    /// `usage_known` and `vram_known` are false when the driver gives nothing and only a zero
    /// placeholder would be shown
    pub fn gpu(name: &str, g: &GpuData, usage_known: bool, vram_known: bool) -> Info {
        let value = g
            .usage_fraction
            .filter(|_| usage_known)
            .map(pct)
            .unwrap_or_default();
        let vram = match (g.used_vram, g.total_vram) {
            (Some(u), Some(t)) if vram_known && t > 0 => compact(u, t),
            (Some(u), None) if vram_known && u > 0 => format!("显存 {}", bytes(u)),
            _ => String::new(),
        };
        let temp = g.temperature.map(convert_temperature).unwrap_or_default();
        let clock = g
            .clock_speed
            .filter(|c| *c > 0.0)
            .map(ghz)
            .unwrap_or_default();
        (value, fit(&[names::gpu(name), vram, temp, clock]))
    }

    pub fn drive(&mut self, d: &DriveData) -> Info {
        let sectors = |k: &str| d.disk_stats.get(k).map(|s| *s as u64 * 512);
        let rates = self.rates(
            &d.inner.block_device,
            sectors("read_sectors"),
            sectors("write_sectors"),
        );
        let used = mounts::device_used_fraction(self.mounts(), &d.inner.block_device);
        let model = d
            .inner
            .model
            .as_deref()
            .map(names::disk)
            .unwrap_or_default();
        let (r, w) = rates
            .map(|(r, w)| (format!("读 {}", rate(r)), format!("写 {}", rate(w))))
            .unwrap_or_default();
        (used.map(pct).unwrap_or_default(), fit(&[r, w, model]))
    }

    pub fn nic(&mut self, n: &NetworkData) -> Info {
        let name = n.inner.interface_name.to_string_lossy().into_owned();
        let rates = self.rates(
            &format!("nic:{name}"),
            n.received_bytes.as_ref().ok().map(|b| *b as u64),
            n.sent_bytes.as_ref().ok().map(|b| *b as u64),
        );
        match rates {
            Some((down, up)) => (
                format!("↓ {}", rate(down)),
                fit(&[name, format!("↑ {}", rate(up))]),
            ),
            None => (String::new(), name),
        }
    }

    /// The fullest real filesystem, for the Storage tile
    pub fn storage(&mut self) -> Info {
        let fullest = self
            .mounts()
            .iter()
            .max_by(|a, b| a.used_fraction().total_cmp(&b.used_fraction()))
            .cloned();
        match fullest {
            Some(f) => (
                pct(f.used_fraction()),
                fit(&[format!("{} 剩 {}", f.mount, bytes(f.avail))]),
            ),
            None => (String::new(), String::new()),
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn meta_line_drops_what_does_not_fit() {
        let p = |v: &[&str]| v.iter().map(|s| s.to_string()).collect::<Vec<_>>();
        assert_eq!(fit(&p(&["i9-14900HX", "", "56 °C"])), "i9-14900HX · 56 °C");
        let long = fit(&p(&[
            "RTX 4080 Laptop",
            compact(2900 << 20, 12 << 30).as_str(),
            "52 °C",
            "1.9 GHz",
        ]));
        assert!(width(&long) <= META_BUDGET, "{long}");
        assert_eq!(long, "RTX 4080 Laptop · 2.8/12\u{a0}GB · 52 °C");
    }
}
