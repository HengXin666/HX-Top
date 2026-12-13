//! Headless entry: `hx-top --json snapshot|problems|explain <pid>|kill-group <id>|storage ...`, runs before any GTK init

use std::io::Write;
use std::thread::sleep;
use std::time::Duration;

use serde::Serialize;

use super::collector::Collector;
use super::format::{bytes, duration};
use super::origin::RepoCache;
use super::views::{self, ChainLink, ExplainView, ProblemsView, SCHEMA, SnapshotView};
use super::{Analysis, kill, problems, rules};

const COMMANDS: [&str; 6] = [
    "snapshot",
    "problems",
    "explain",
    "kill-group",
    "storage",
    "update",
];

const USAGE: &str = "usage: hx-top --json <command>
  snapshot [--sample-ms N]       every process with its source, workspace, ports and rule
  problems [--sample-ms N]       idle-but-heavy, duplicates, sustained CPU, repeated crashes
  explain <pid>                  what a process is, who started it, whether it is safe to close
  kill-group <id> [--grace-secs N] [--dry-run]
                                 SIGTERM a group's endable members, SIGKILL them after the grace period";

fn usage() -> String {
    format!(
        "{USAGE}\n{}\n{}",
        super::storage::cli::USAGE,
        super::update_cli::USAGE
    )
}

/// Some(exit code) when argv asked for the CLI, None to start the GUI
pub fn try_run(args: &[String]) -> Option<i32> {
    let rest: Vec<&str> = args
        .iter()
        .skip(1)
        .map(String::as_str)
        .filter(|a| *a != "--json")
        .collect();
    let json_flag = args.iter().any(|a| a == "--json");
    let Some(cmd) = rest.first().filter(|c| COMMANDS.contains(c)) else {
        if json_flag {
            eprintln!("{}", usage());
            return Some(2);
        }
        return None;
    };
    if *cmd == "update" {
        return Some(super::update_cli::run(&rest[1..], json_flag));
    }
    Some(match run(cmd, &rest[1..]) {
        Ok(code) => code,
        Err(msg) => {
            eprintln!("hx-top: {msg}\n{}", usage());
            2
        }
    })
}

fn opt<T: std::str::FromStr>(args: &[&str], name: &str, default: T) -> Result<T, String> {
    match args.iter().position(|a| *a == name) {
        Some(i) => args
            .get(i + 1)
            .and_then(|v| v.parse().ok())
            .ok_or_else(|| format!("{name} needs a number")),
        None => Ok(default),
    }
}

pub(crate) fn print<T: Serialize>(v: &T) -> i32 {
    let mut out = std::io::stdout().lock();
    match serde_json::to_writer(&mut out, v) {
        Ok(()) => {
            let _ = writeln!(out);
            0
        }
        Err(e) => {
            eprintln!("hx-top: {e}");
            1
        }
    }
}

/// Two samples sample_ms apart, so per-process CPU is a real rate
fn analyze(sample_ms: u64) -> Analysis {
    let mut collector = Collector::new();
    if sample_ms > 0 {
        collector.sample();
        sleep(Duration::from_millis(sample_ms));
    }
    Analysis::build(collector.sample(), &mut RepoCache::default())
}

fn run(cmd: &str, args: &[&str]) -> Result<i32, String> {
    match cmd {
        "snapshot" => {
            let sample_ms = opt(args, "--sample-ms", 500u64)?;
            let a = analyze(sample_ms);
            Ok(print(&SnapshotView {
                schema: SCHEMA,
                sample_ms,
                processes: a
                    .snap
                    .procs
                    .keys()
                    .map(|pid| views::process_view(&a, *pid))
                    .collect(),
                groups: views::group_views(&a),
            }))
        }
        "problems" => {
            let sample_ms = opt(args, "--sample-ms", 1000u64)?;
            let a = analyze(sample_ms);
            let found = problems::detect(&a.snap, &a.attrs, &problems::read_crashes());
            Ok(print(&ProblemsView {
                schema: SCHEMA,
                sample_ms,
                problems: &found,
            }))
        }
        "explain" => {
            let pid: i32 = args
                .first()
                .and_then(|p| p.parse().ok())
                .ok_or("explain needs a pid")?;
            let a = analyze(500);
            if !a.snap.procs.contains_key(&pid) {
                eprintln!("hx-top: no process {pid}");
                return Ok(4);
            }
            Ok(print(&explain(&a, pid)))
        }
        "kill-group" => {
            let id = args.first().ok_or("kill-group needs a group id")?;
            let grace = opt(args, "--grace-secs", 5u64)?;
            let dry_run = args.contains(&"--dry-run");
            let a = analyze(0);
            let Some(g) = a.groups.iter().find(|g| g.id == *id) else {
                eprintln!("hx-top: no group {id}; run `hx-top --json snapshot` for current ids");
                return Ok(4);
            };
            let targets = a.group_targets(g);
            let skipped: Vec<(i32, &str)> = g
                .pids
                .iter()
                .filter_map(|pid| a.protected_reason(*pid).map(|r| (*pid, r)))
                .collect();
            let report = if dry_run {
                kill::EndReport::default()
            } else {
                kill::end(&targets, Duration::from_secs(grace))
            };
            #[derive(Serialize)]
            struct KillView<'a> {
                schema: &'static str,
                group_id: &'a str,
                dry_run: bool,
                targets: Vec<i32>,
                skipped: Vec<(i32, &'a str)>,
                report: kill::EndReport,
            }
            let code = if report.ok() { 0 } else { 1 };
            print(&KillView {
                schema: SCHEMA,
                group_id: id,
                dry_run,
                targets: targets.iter().map(|t| t.pid).collect(),
                skipped,
                report,
            });
            Ok(code)
        }
        "storage" => super::storage::cli::run(args),
        _ => unreachable!("filtered by COMMANDS"),
    }
}

pub fn explain_summary(a: &Analysis, pid: i32) -> String {
    let p = &a.snap.procs[&pid];
    let attr = &a.attrs[&pid];
    let rule = rules::match_rule(&p.info);
    let what = match rule {
        Some(r) => format!("「{}」: {}", r.title, r.what),
        None => format!("「{}」: 规则表里还没有它", p.info.exe_name()),
    };
    let mut s = format!(
        "pid {pid} 是{what}; 由{}在 {} 启动; 占内存 {} + 交换 {}, 已运行 {}",
        attr.source.display(),
        attr.workspace.display(),
        bytes(p.info.rss_bytes),
        bytes(p.info.swap_bytes),
        duration(p.age_secs)
    );
    if let Some(ports) = a.ports.get(&pid) {
        let list: Vec<String> = ports.iter().map(u16::to_string).collect();
        s.push_str(&format!("; 监听端口 {}", list.join(", ")));
    }
    if let Some(r) = rule {
        s.push_str(&format!("; 能不能关: {}, {}", r.safety.label(), r.advice));
    }
    s
}

fn explain(a: &Analysis, pid: i32) -> ExplainView {
    let attr = &a.attrs[&pid];
    let parents = attr
        .chain
        .iter()
        .filter_map(|ppid| a.snap.procs.get(ppid))
        .map(|p| ChainLink {
            pid: p.info.pid,
            name: p.info.exe_name().to_string(),
            cmdline: p.info.command_line(),
        })
        .collect();
    let group = views::group_views(a)
        .into_iter()
        .find(|g| g.id == attr.group_id);
    ExplainView {
        schema: SCHEMA,
        process: views::process_view(a, pid),
        summary: explain_summary(a, pid),
        parents,
        group,
    }
}
