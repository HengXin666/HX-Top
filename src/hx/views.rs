//! Stable JSON shapes for the CLI; field names here are the public contract

use std::path::PathBuf;

use serde::Serialize;

use super::Analysis;
use super::origin::{Source, Workspace};
use super::problems::Problem;
use super::rules::{self, Safety};

pub const SCHEMA: &str = "hx-top/1";

#[derive(Serialize)]
pub struct RuleView {
    pub id: &'static str,
    pub title: &'static str,
    pub what: &'static str,
    pub safety: Safety,
    pub advice: &'static str,
}

#[derive(Serialize)]
pub struct ProcessView {
    pub pid: i32,
    pub ppid: i32,
    pub uid: u32,
    pub name: String,
    pub cmdline: String,
    pub cwd: Option<PathBuf>,
    pub state: char,
    pub rss_bytes: u64,
    pub swap_bytes: u64,
    /// Share of one core since the previous sample, null without one
    pub cpu_percent: Option<f64>,
    pub cpu_lifetime_percent: f64,
    pub age_secs: f64,
    pub ports: Vec<u16>,
    pub rule: Option<RuleView>,
    pub group_id: String,
    pub source: Source,
    pub workspace: Workspace,
}

#[derive(Serialize)]
pub struct GroupView {
    pub id: String,
    pub source: Source,
    pub workspace: Workspace,
    pub label: String,
    pub pids: Vec<i32>,
    /// Members "end group" would signal; sources, desktop parts and other users' processes are left out
    pub endable_pids: Vec<i32>,
    pub rss_bytes: u64,
    pub swap_bytes: u64,
    pub cpu_percent: f64,
    pub ports: Vec<u16>,
}

#[derive(Serialize)]
pub struct SnapshotView {
    pub schema: &'static str,
    pub sample_ms: u64,
    pub processes: Vec<ProcessView>,
    pub groups: Vec<GroupView>,
}

#[derive(Serialize)]
pub struct ProblemsView<'a> {
    pub schema: &'static str,
    pub sample_ms: u64,
    pub problems: &'a [Problem],
}

#[derive(Serialize)]
pub struct ChainLink {
    pub pid: i32,
    pub name: String,
    pub cmdline: String,
}

#[derive(Serialize)]
pub struct ExplainView {
    pub schema: &'static str,
    pub process: ProcessView,
    pub summary: String,
    pub parents: Vec<ChainLink>,
    pub group: Option<GroupView>,
}

pub fn rule_view(r: &'static rules::Rule) -> RuleView {
    RuleView {
        id: r.id,
        title: r.title,
        what: r.what,
        safety: r.safety,
        advice: r.advice,
    }
}

pub fn process_view(a: &Analysis, pid: i32) -> ProcessView {
    let p = &a.snap.procs[&pid];
    let attr = &a.attrs[&pid];
    ProcessView {
        pid,
        ppid: p.info.ppid,
        uid: p.info.uid,
        name: p.info.exe_name().to_string(),
        cmdline: p.info.command_line(),
        cwd: p.info.cwd.clone(),
        state: p.info.state,
        rss_bytes: p.info.rss_bytes,
        swap_bytes: p.info.swap_bytes,
        cpu_percent: p.cpu_now.map(|c| c * 100.0),
        cpu_lifetime_percent: p.cpu_lifetime * 100.0,
        age_secs: p.age_secs,
        ports: a.ports.get(&pid).cloned().unwrap_or_default(),
        rule: rules::match_rule(&p.info).map(rule_view),
        group_id: attr.group_id.clone(),
        source: attr.source.clone(),
        workspace: attr.workspace.clone(),
    }
}

pub fn group_views(a: &Analysis) -> Vec<GroupView> {
    a.groups
        .iter()
        .map(|g| GroupView {
            id: g.id.clone(),
            source: g.source.clone(),
            workspace: g.workspace.clone(),
            label: format!("{} · {}", g.source.display(), g.workspace.display()),
            pids: g.pids.clone(),
            endable_pids: a.group_targets(g).iter().map(|t| t.pid).collect(),
            rss_bytes: g.rss_bytes,
            swap_bytes: g.swap_bytes,
            cpu_percent: g.cpu_percent,
            ports: a.group_ports(g),
        })
        .collect()
}
