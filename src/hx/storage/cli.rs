//! `hx-top --json storage scan|suggest|df` (read only) and `hx-top storage clean <id...> --yes`

use std::path::{Path, PathBuf};

use serde::Serialize;

use super::clean::{self, Env, Mode};
use super::mounts::{self, Filesystem};
use super::scan;
use super::suggest::{self, Suggestion};
use super::tree::DirView;
use crate::hx::cli::print;
use crate::hx::views::SCHEMA;

pub const USAGE: &str = "  storage df                     real filesystems with size, used and free
  storage scan <path> [--depth N] [--top N]
                                 sizes on disk under path, one filesystem, largest first
  storage suggest [<path>]       what could be cleaned, with risk and whether it comes back by itself
  storage clean <id...> [--yes] [--permanent]
                                 remove suggestions by id; without --yes only lists them;
                                 moves to the trash unless --permanent (safe caches only)";

#[derive(Serialize)]
struct FileView {
    path: String,
    bytes: u64,
}

#[derive(Serialize)]
struct ScanView {
    schema: &'static str,
    stats: scan::Stats,
    tree: DirView,
    top_files: Vec<FileView>,
}

#[derive(Serialize)]
struct SuggestView<'a> {
    schema: &'static str,
    root: String,
    total_bytes: u64,
    filesystems: Vec<Filesystem>,
    suggestions: &'a [Suggestion],
}

#[derive(Serialize)]
struct CleanView<'a> {
    schema: &'static str,
    dry_run: bool,
    mode: Mode,
    selected: &'a [Suggestion],
    unknown_ids: Vec<&'a str>,
    #[serde(skip_serializing_if = "Option::is_none")]
    report: Option<clean::Report>,
}

fn opt(args: &[&str], name: &str, default: usize) -> Result<usize, String> {
    match args.iter().position(|a| *a == name) {
        Some(i) => args
            .get(i + 1)
            .and_then(|v| v.parse().ok())
            .ok_or_else(|| format!("{name} needs a number")),
        None => Ok(default),
    }
}

/// Positional arguments, skipping flags and the values of --depth / --top
fn positional<'a>(args: &[&'a str]) -> Vec<&'a str> {
    let mut out = Vec::new();
    let mut skip = false;
    for a in args {
        if skip {
            skip = false;
        } else if *a == "--depth" || *a == "--top" {
            skip = true;
        } else if !a.starts_with("--") {
            out.push(*a);
        }
    }
    out
}

fn root_arg(pos: &[&str]) -> Result<PathBuf, String> {
    match pos.first() {
        Some(p) => Ok(PathBuf::from(p)),
        None => super::home().ok_or_else(|| "HOME is not set".into()),
    }
}

fn suggestions_for(root: &Path) -> Result<(u64, Vec<Suggestion>), String> {
    let home = super::home().ok_or("HOME is not set")?;
    let tree = scan::scan(root, 0).map_err(|e| format!("{}: {e}", root.display()))?;
    Ok((tree.stats.bytes, suggest::suggest(Some(&tree), &home)))
}

pub fn run(args: &[&str]) -> Result<i32, String> {
    let sub = args
        .first()
        .copied()
        .ok_or("storage needs df, scan, suggest or clean")?;
    let rest = &args[1..];
    let pos = positional(rest);
    match sub {
        "df" => Ok(print(&mounts::list())),
        "scan" => {
            let root = root_arg(&pos)?;
            let depth = opt(rest, "--depth", 2)?;
            let top = opt(rest, "--top", 20)?;
            let tree = scan::scan(&root, top).map_err(|e| format!("{}: {e}", root.display()))?;
            Ok(print(&ScanView {
                schema: SCHEMA,
                stats: tree.stats.clone(),
                tree: tree.view(0, depth, top),
                top_files: tree
                    .top_files
                    .iter()
                    .map(|f| FileView {
                        path: tree.file_path(f).to_string_lossy().into_owned(),
                        bytes: f.bytes,
                    })
                    .collect(),
            }))
        }
        "suggest" => {
            let root = root_arg(&pos)?;
            let (total_bytes, list) = suggestions_for(&root)?;
            Ok(print(&SuggestView {
                schema: SCHEMA,
                root: root.to_string_lossy().into_owned(),
                total_bytes,
                filesystems: mounts::list(),
                suggestions: &list,
            }))
        }
        "clean" => {
            if pos.is_empty() {
                return Err(
                    "clean needs suggestion ids from `hx-top --json storage suggest`".into(),
                );
            }
            let yes = rest.contains(&"--yes");
            let mode = if rest.contains(&"--permanent") {
                Mode::Permanent
            } else {
                Mode::Trash
            };
            let env = Env::from_system().ok_or("HOME is not set")?;
            let (_, list) = suggestions_for(&env.home)?;
            let selected: Vec<Suggestion> = list
                .iter()
                .filter(|s| pos.contains(&s.id.as_str()))
                .cloned()
                .collect();
            let unknown_ids: Vec<&str> = pos
                .iter()
                .copied()
                .filter(|id| !list.iter().any(|s| s.id == *id))
                .collect();
            let report = yes.then(|| clean::clean(&selected, mode, &env));
            let failed = report
                .as_ref()
                .is_some_and(|r| !r.refused.is_empty() || !r.failed.is_empty());
            let code = print(&CleanView {
                schema: SCHEMA,
                dry_run: !yes,
                mode,
                selected: &selected,
                unknown_ids: unknown_ids.clone(),
                report,
            });
            Ok(if code != 0 {
                code
            } else if failed || !unknown_ids.is_empty() {
                1
            } else {
                0
            })
        }
        other => Err(format!("unknown storage command {other}")),
    }
}
