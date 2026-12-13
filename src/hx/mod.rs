//! HX-Top core: process facts, origin attribution, problem detection; no GTK in here

pub mod cli;
pub mod collector;
pub mod desktop;
pub mod devices;
pub mod format;
pub mod frame;
pub mod kill;
pub mod machine;
pub mod names;
pub mod origin;
pub mod ports;
pub mod problems;
pub mod procfs;
pub mod procs_model;
pub mod rules;
pub mod shares;
pub mod storage;
pub mod update;
pub mod update_cli;
pub mod views;

use std::collections::BTreeMap;

use collector::Snapshot;
use origin::{Attribution, Group, RepoCache};
use rules::Safety;

pub struct Analysis {
    pub snap: Snapshot,
    pub attrs: BTreeMap<i32, Attribution>,
    pub groups: Vec<Group>,
    pub ports: BTreeMap<i32, Vec<u16>>,
}

impl Analysis {
    /// Ports are only scanned for the user's own processes; other users' fds are unreadable anyway
    pub fn build(snap: Snapshot, repos: &mut RepoCache) -> Self {
        let own: Vec<i32> = snap
            .procs
            .values()
            .filter(|p| p.info.uid == snap.own_uid)
            .map(|p| p.info.pid)
            .collect();
        let ports = ports::ports_by_pid(own);
        Self::with_ports(snap, repos, ports)
    }

    pub fn with_ports(
        snap: Snapshot,
        repos: &mut RepoCache,
        ports: BTreeMap<i32, Vec<u16>>,
    ) -> Self {
        let attrs = origin::attribute(&snap, repos);
        let groups = origin::groups(&snap, &attrs);
        Self {
            snap,
            attrs,
            groups,
            ports,
        }
    }

    pub fn group_ports(&self, g: &Group) -> Vec<u16> {
        let mut out: Vec<u16> = g
            .pids
            .iter()
            .filter_map(|pid| self.ports.get(pid))
            .flatten()
            .copied()
            .collect();
        out.sort_unstable();
        out.dedup();
        out
    }

    /// Why a group member is left alone by "end group", or None when it may be ended
    pub fn protected_reason(&self, pid: i32) -> Option<&'static str> {
        let p = &self.snap.procs[&pid];
        if pid <= 1 || pid == self.snap.own_pid {
            return Some("系统或 HX-Top 自己");
        }
        if p.info.uid != self.snap.own_uid {
            return Some("属于其他用户");
        }
        if self.attrs[&pid].is_source {
            return Some("是来源本身 (Agent, 编辑器或终端)");
        }
        match self.attrs[&pid].rule {
            Some(r) if r.safety == Safety::Keep && r.id != "shell" => Some("属于桌面或系统组件"),
            _ => None,
        }
    }

    pub fn group_targets(&self, g: &Group) -> Vec<kill::Target> {
        g.pids
            .iter()
            .filter(|pid| self.protected_reason(**pid).is_none())
            .map(|pid| kill::Target {
                pid: *pid,
                start_ticks: self.snap.procs[pid].info.start_ticks,
            })
            .collect()
    }
}
