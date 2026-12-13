//! Turns a snapshot into the short list of things worth handling

use std::collections::{BTreeMap, HashMap};
use std::process::Command;

use serde::Serialize;

use super::collector::{Proc, Snapshot};
use super::format::{bytes, duration};
use super::origin::{Attribution, SourceKind};
use super::rules::Safety;

pub struct Thresholds {
    pub idle_min_bytes: u64,
    pub idle_max_cpu: f64,
    pub idle_min_age_secs: f64,
    pub dup_min_total_bytes: u64,
    pub cpu_min_share: f64,
    pub cpu_min_window_secs: f64,
    pub cpu_lifetime_min_share: f64,
    pub cpu_lifetime_min_age_secs: f64,
    pub crash_min_count: usize,
}

pub const THRESHOLDS: Thresholds = Thresholds {
    idle_min_bytes: 256 << 20,
    idle_max_cpu: 0.01,
    idle_min_age_secs: 600.0,
    dup_min_total_bytes: 64 << 20,
    cpu_min_share: 0.8,
    cpu_min_window_secs: 120.0,
    cpu_lifetime_min_share: 0.5,
    cpu_lifetime_min_age_secs: 180.0,
    crash_min_count: 2,
};

#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash, Serialize)]
#[serde(rename_all = "snake_case")]
pub enum ProblemKind {
    IdleHeavy,
    Duplicate,
    SustainedCpu,
    Crashes,
}

impl ProblemKind {
    pub fn title(self) -> &'static str {
        match self {
            ProblemKind::IdleHeavy => "闲着却占内存",
            ProblemKind::Duplicate => "重复运行",
            ProblemKind::SustainedCpu => "一直在吃 CPU",
            ProblemKind::Crashes => "反复崩溃",
        }
    }
}

#[derive(Debug, Clone, Serialize)]
pub struct Problem {
    pub kind: ProblemKind,
    /// The program, by rule title or executable name
    pub name: String,
    /// Copies for duplicates, crashes for crash groups, else 1
    pub count: usize,
    pub summary: String,
    pub source: String,
    pub workspace: String,
    pub rss_bytes: u64,
    pub swap_bytes: u64,
    pub runtime_secs: f64,
    pub cpu_percent: f64,
    pub recommendation: String,
    pub safety: Option<Safety>,
    /// Processes the action button ends; empty when there is nothing to end
    pub end_pids: Vec<i32>,
}

fn name_of(p: &Proc, a: &Attribution) -> String {
    a.rule
        .map(|r| r.title.to_string())
        .unwrap_or_else(|| p.info.exe_name().to_string())
}

fn advice(a: &Attribution) -> (String, Option<Safety>) {
    match a.rule {
        Some(r) => (
            format!("{}: {}", r.safety.label(), r.advice),
            Some(r.safety),
        ),
        None => ("不认识这个程序, 看命令行确认后再决定".into(), None),
    }
}

fn is_keep(a: &Attribution) -> bool {
    a.rule.is_some_and(|r| r.safety == Safety::Keep)
}

/// Memory of a desktop app the user opened (browser tabs, Clash Verge) is that app's business,
/// and processes that are agents, editors or terminals themselves are not leftovers
fn skip_for_memory(a: &Attribution) -> bool {
    is_keep(a) || a.is_source || a.source.kind == SourceKind::App
}

/// Recent CPU share: the history window when it is long enough, else the lifetime average
fn sustained_cpu(p: &Proc, t: &Thresholds) -> Option<f64> {
    match p.cpu_window {
        Some((share, secs)) if secs >= t.cpu_min_window_secs => {
            (share >= t.cpu_min_share).then_some(share)
        }
        _ => (p.age_secs >= t.cpu_lifetime_min_age_secs
            && p.cpu_lifetime >= t.cpu_lifetime_min_share
            && p.cpu_now
                .is_none_or(|c| c >= t.cpu_lifetime_min_share / 2.0))
        .then_some(p.cpu_lifetime),
    }
}

fn recent_cpu(p: &Proc) -> f64 {
    p.cpu_window
        .map(|(s, _)| s)
        .or(p.cpu_now)
        .unwrap_or(p.cpu_lifetime)
}

pub fn detect(
    snap: &Snapshot,
    attrs: &BTreeMap<i32, Attribution>,
    crashes: &[CrashGroup],
) -> Vec<Problem> {
    let t = &THRESHOLDS;
    let mut out = Vec::new();
    let mine = |p: &&Proc| p.info.uid == snap.own_uid && p.info.pid != snap.own_pid;
    let ctx = |p: &Proc| {
        let a = &attrs[&p.info.pid];
        (a.source.display(), a.workspace.display())
    };

    for p in snap.procs.values().filter(mine) {
        let recent = p.cpu_window.map(|(s, _)| s).or(p.cpu_now);
        if p.mem_bytes() >= t.idle_min_bytes
            && p.age_secs >= t.idle_min_age_secs
            && recent.is_some_and(|c| c <= t.idle_max_cpu)
            && !skip_for_memory(&attrs[&p.info.pid])
        {
            let (source, workspace) = ctx(p);
            let (recommendation, safety) = advice(&attrs[&p.info.pid]);
            out.push(Problem {
                kind: ProblemKind::IdleHeavy,
                name: name_of(p, &attrs[&p.info.pid]),
                count: 1,
                summary: format!(
                    "「{}」几乎不用 CPU, 却占着 {}",
                    name_of(p, &attrs[&p.info.pid]),
                    bytes(p.mem_bytes())
                ),
                source,
                workspace,
                rss_bytes: p.info.rss_bytes,
                swap_bytes: p.info.swap_bytes,
                runtime_secs: p.age_secs,
                cpu_percent: recent.unwrap_or(0.0) * 100.0,
                recommendation,
                safety,
                end_pids: vec![p.info.pid],
            });
        }
    }

    let mut dups: HashMap<(String, String), Vec<&Proc>> = HashMap::new();
    for p in snap.procs.values().filter(mine) {
        if p.info.cmdline.is_empty() || skip_for_memory(&attrs[&p.info.pid]) {
            continue;
        }
        let parent_same = snap
            .procs
            .get(&p.info.ppid)
            .is_some_and(|pp| pp.info.cmdline == p.info.cmdline);
        if parent_same {
            continue;
        }
        let a = &attrs[&p.info.pid];
        let place = a
            .workspace
            .repo_root
            .clone()
            .or_else(|| p.info.cwd.clone())
            .map(|d| d.display().to_string())
            .unwrap_or_default();
        dups.entry((p.info.command_line(), place))
            .or_default()
            .push(p);
    }
    for ((_, place), mut ps) in dups {
        let total: u64 = ps.iter().map(|p| p.mem_bytes()).sum();
        if ps.len() < 2 || total < t.dup_min_total_bytes {
            continue;
        }
        // keep the newest, it is most likely the one in use
        ps.sort_by(|a, b| a.age_secs.total_cmp(&b.age_secs));
        let keep = ps[0];
        let (source, workspace) = ctx(keep);
        let (rule_advice, safety) = advice(&attrs[&keep.info.pid]);
        out.push(Problem {
            kind: ProblemKind::Duplicate,
            name: name_of(keep, &attrs[&keep.info.pid]),
            count: ps.len(),
            summary: format!(
                "同一个「{}」在 {} 开了 {} 份, 一共占 {}",
                name_of(keep, &attrs[&keep.info.pid]),
                if workspace == "-" {
                    place
                } else {
                    workspace.clone()
                },
                ps.len(),
                bytes(total)
            ),
            source,
            workspace,
            rss_bytes: ps.iter().map(|p| p.info.rss_bytes).sum(),
            swap_bytes: ps.iter().map(|p| p.info.swap_bytes).sum(),
            runtime_secs: ps.last().map(|p| p.age_secs).unwrap_or(0.0),
            cpu_percent: ps.iter().map(|p| recent_cpu(p)).sum::<f64>() * 100.0,
            recommendation: format!(
                "保留最新的一份 (pid {}), 结束其余 {} 份; {rule_advice}",
                keep.info.pid,
                ps.len() - 1
            ),
            safety,
            end_pids: ps[1..].iter().map(|p| p.info.pid).collect(),
        });
    }

    for p in snap.procs.values().filter(|p| p.info.pid != snap.own_pid) {
        let Some(share) = sustained_cpu(p, t) else {
            continue;
        };
        let (source, workspace) = ctx(p);
        let (recommendation, safety) = advice(&attrs[&p.info.pid]);
        let span = match p.cpu_window {
            Some((_, secs)) if secs >= t.cpu_min_window_secs => {
                format!("最近 {}", duration(secs))
            }
            _ => "启动以来".to_string(),
        };
        out.push(Problem {
            kind: ProblemKind::SustainedCpu,
            name: name_of(p, &attrs[&p.info.pid]),
            count: 1,
            summary: format!(
                "「{}」{span}平均占用 {:.0}% 的一个核心",
                name_of(p, &attrs[&p.info.pid]),
                share * 100.0
            ),
            source,
            workspace,
            rss_bytes: p.info.rss_bytes,
            swap_bytes: p.info.swap_bytes,
            runtime_secs: p.age_secs,
            cpu_percent: share * 100.0,
            recommendation,
            safety,
            end_pids: if p.info.uid == snap.own_uid && !is_keep(&attrs[&p.info.pid]) {
                vec![p.info.pid]
            } else {
                Vec::new()
            },
        });
    }

    for c in crashes.iter().filter(|c| c.count >= t.crash_min_count) {
        let name = c.exe.rsplit('/').next().unwrap_or(&c.exe);
        out.push(Problem {
            kind: ProblemKind::Crashes,
            name: name.to_string(),
            count: c.count,
            summary: format!("{name} 最近 24 小时崩溃了 {} 次", c.count),
            source: "-".into(),
            workspace: c.exe.clone(),
            rss_bytes: 0,
            swap_bytes: 0,
            runtime_secs: 0.0,
            cpu_percent: 0.0,
            recommendation: format!(
                "最后一次信号 {} · coredumpctl info {}",
                c.last_signal, c.last_pid
            ),
            safety: None,
            end_pids: Vec::new(),
        });
    }

    out.sort_by(|a, b| {
        (b.rss_bytes + b.swap_bytes)
            .cmp(&(a.rss_bytes + a.swap_bytes))
            .then(b.cpu_percent.total_cmp(&a.cpu_percent))
    });
    out
}

#[derive(Debug, Clone, Serialize)]
pub struct CrashGroup {
    pub exe: String,
    pub count: usize,
    pub last_pid: i64,
    pub last_signal: i64,
}

/// Runs coredumpctl once; only called when the problems view or CLI asks for it
pub fn read_crashes() -> Vec<CrashGroup> {
    let Ok(out) = Command::new("coredumpctl")
        .args(["--json=short", "--no-pager", "--since=-24h"])
        .output()
    else {
        return Vec::new();
    };
    parse_crashes(&String::from_utf8_lossy(&out.stdout))
}

pub fn parse_crashes(json: &str) -> Vec<CrashGroup> {
    let Ok(serde_json::Value::Array(rows)) = serde_json::from_str(json) else {
        return Vec::new();
    };
    let mut by_exe: BTreeMap<String, CrashGroup> = BTreeMap::new();
    for row in rows {
        let Some(exe) = row.get("exe").and_then(|v| v.as_str()) else {
            continue;
        };
        let g = by_exe.entry(exe.to_string()).or_insert_with(|| CrashGroup {
            exe: exe.to_string(),
            count: 0,
            last_pid: 0,
            last_signal: 0,
        });
        g.count += 1;
        g.last_pid = row.get("pid").and_then(|v| v.as_i64()).unwrap_or(0);
        g.last_signal = row.get("sig").and_then(|v| v.as_i64()).unwrap_or(0);
    }
    let mut out: Vec<CrashGroup> = by_exe.into_values().collect();
    out.sort_by_key(|g| std::cmp::Reverse(g.count));
    out
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn crashes_group_by_exe() {
        let json = r#"[{"time":1,"pid":5,"uid":1000,"gid":1000,"sig":6,"corefile":"missing","exe":"/a/np","size":null},
            {"time":2,"pid":6,"uid":1000,"gid":1000,"sig":11,"corefile":"present","exe":"/a/np","size":10},
            {"time":3,"pid":7,"uid":1000,"gid":1000,"sig":6,"corefile":"missing","exe":"/b/x","size":null}]"#;
        let g = parse_crashes(json);
        assert_eq!(g[0].exe, "/a/np");
        assert_eq!(g[0].count, 2);
        assert_eq!(g[0].last_signal, 11);
        assert_eq!(g.len(), 2);
        assert!(parse_crashes("No coredumps found.").is_empty());
    }
}
