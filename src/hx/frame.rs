//! One refresh for the GUI: device numbers every tick, the process analysis when a page needs it

use std::collections::BTreeMap;
use std::time::{Duration, Instant};

use super::collector::Collector;
use super::devices::{DeviceWorker, Devices, Enabled};
use super::origin::RepoCache;
use super::problems::{self, CrashGroup, Problem};
use super::{Analysis, ports};

const PORTS_EVERY: Duration = Duration::from_secs(30);
const CRASHES_EVERY: Duration = Duration::from_secs(60);

pub struct HxData {
    pub analysis: Analysis,
    pub problems: Vec<Problem>,
}

pub struct Frame {
    pub dev: Devices,
    pub hx: Option<HxData>,
}

pub struct Worker {
    devices: DeviceWorker,
    collector: Option<Collector>,
    repos: RepoCache,
    ports: BTreeMap<i32, Vec<u16>>,
    ports_at: Option<Instant>,
    crashes: Vec<CrashGroup>,
    crashes_at: Option<Instant>,
    processes: bool,
}

impl Worker {
    pub fn new(on: Enabled, processes: bool) -> Self {
        Self {
            devices: DeviceWorker::new(on),
            collector: None,
            repos: RepoCache::default(),
            ports: BTreeMap::new(),
            ports_at: None,
            crashes: Vec::new(),
            crashes_at: None,
            processes,
        }
    }

    pub fn next(&mut self, want_hx: bool) -> Frame {
        let dev = self.devices.sample();
        let hx = (want_hx && self.processes).then(|| self.hx());
        Frame { dev, hx }
    }

    fn hx(&mut self) -> HxData {
        let collector = self.collector.get_or_insert_with(|| {
            // a first sample so CPU rates exist on the very first render
            let mut c = Collector::new();
            c.sample();
            std::thread::sleep(Duration::from_millis(400));
            c
        });
        let snap = collector.sample();
        if self.ports_at.is_none_or(|t| t.elapsed() >= PORTS_EVERY) {
            let own = snap
                .procs
                .values()
                .filter(|p| p.info.uid == snap.own_uid)
                .map(|p| p.info.pid);
            self.ports = ports::ports_by_pid(own);
            self.ports_at = Some(Instant::now());
        }
        if self.crashes_at.is_none_or(|t| t.elapsed() >= CRASHES_EVERY) {
            self.crashes = problems::read_crashes();
            self.crashes_at = Some(Instant::now());
        }
        let analysis = Analysis::with_ports(snap, &mut self.repos, self.ports.clone());
        let problems = problems::detect(&analysis.snap, &analysis.attrs, &self.crashes);
        HxData { analysis, problems }
    }
}
