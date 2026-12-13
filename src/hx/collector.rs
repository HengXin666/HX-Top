//! Samples /proc into snapshots and keeps a short CPU history per process

use std::collections::{BTreeMap, HashMap, VecDeque};
use std::time::Instant;

use super::procfs::{self, ProcInfo};

/// How far back the CPU history reaches
pub const HISTORY_SECS: f64 = 300.0;

#[derive(Debug, Clone)]
pub struct Proc {
    pub info: ProcInfo,
    pub age_secs: f64,
    /// Share of one core since the previous sample, None on the first sample
    pub cpu_now: Option<f64>,
    /// Share of one core across the kept history and how many seconds it covers
    pub cpu_window: Option<(f64, f64)>,
    /// Share of one core over the whole lifetime
    pub cpu_lifetime: f64,
}

impl Proc {
    pub fn mem_bytes(&self) -> u64 {
        self.info.rss_bytes + self.info.swap_bytes
    }
}

#[derive(Debug, Clone)]
pub struct Snapshot {
    pub procs: BTreeMap<i32, Proc>,
    pub own_uid: u32,
    pub own_pid: i32,
}

struct Cached {
    start_ticks: u64,
    comm: String,
    cmdline: Vec<String>,
    cgroup: String,
    history: VecDeque<(f64, u64)>,
}

pub struct Collector {
    epoch: Instant,
    hz: f64,
    cache: HashMap<i32, Cached>,
}

impl Default for Collector {
    fn default() -> Self {
        Self::new()
    }
}

impl Collector {
    pub fn new() -> Self {
        Self {
            epoch: Instant::now(),
            hz: procfs::clock_ticks(),
            cache: HashMap::new(),
        }
    }

    pub fn sample(&mut self) -> Snapshot {
        let now = self.epoch.elapsed().as_secs_f64();
        let uptime = procfs::uptime_secs();
        let mut procs = BTreeMap::new();

        for pid in procfs::list_pids() {
            let Some(stat) = procfs::read_stat(pid) else {
                continue;
            };
            // kernel threads have no user-space origin worth showing
            if pid == 2 || stat.ppid == 2 {
                continue;
            }
            let Some((uid, rss_bytes, swap_bytes)) = procfs::read_status(pid) else {
                continue;
            };

            let cached = self
                .cache
                .entry(pid)
                .and_modify(|c| {
                    // exec changes comm but keeps the pid, so the cached cmdline is stale
                    if c.start_ticks != stat.start_ticks || c.comm != stat.comm {
                        *c = Cached::read(pid, stat.start_ticks, &stat.comm);
                    }
                })
                .or_insert_with(|| Cached::read(pid, stat.start_ticks, &stat.comm));

            let cpu_now = cached
                .history
                .back()
                .filter(|(t, _)| now > *t)
                .map(|(t, ticks)| {
                    stat.cpu_ticks.saturating_sub(*ticks) as f64 / self.hz / (now - t)
                });
            cached.history.push_back((now, stat.cpu_ticks));
            while cached
                .history
                .front()
                .is_some_and(|(t, _)| now - t > HISTORY_SECS)
            {
                cached.history.pop_front();
            }
            let cpu_window = match (cached.history.front(), cached.history.back()) {
                (Some((t0, c0)), Some((t1, c1))) if t1 > t0 => {
                    Some((c1.saturating_sub(*c0) as f64 / self.hz / (t1 - t0), t1 - t0))
                }
                _ => None,
            };

            let age_secs = (uptime - stat.start_ticks as f64 / self.hz).max(0.0);
            let cpu_lifetime = if age_secs > 1.0 {
                stat.cpu_ticks as f64 / self.hz / age_secs
            } else {
                0.0
            };

            let info = ProcInfo {
                pid,
                ppid: stat.ppid,
                uid,
                comm: stat.comm,
                cmdline: cached.cmdline.clone(),
                cwd: procfs::read_cwd(pid),
                cgroup: cached.cgroup.clone(),
                state: stat.state,
                rss_bytes,
                swap_bytes,
                cpu_ticks: stat.cpu_ticks,
                start_ticks: stat.start_ticks,
            };
            procs.insert(
                pid,
                Proc {
                    info,
                    age_secs,
                    cpu_now,
                    cpu_window,
                    cpu_lifetime,
                },
            );
        }

        self.cache.retain(|pid, _| procs.contains_key(pid));

        Snapshot {
            procs,
            own_uid: procfs::own_uid(),
            own_pid: std::process::id() as i32,
        }
    }
}

impl Cached {
    fn read(pid: i32, start_ticks: u64, comm: &str) -> Self {
        Self {
            start_ticks,
            comm: comm.to_string(),
            cmdline: procfs::read_cmdline(pid),
            cgroup: procfs::read_cgroup(pid),
            history: VecDeque::new(),
        }
    }
}
