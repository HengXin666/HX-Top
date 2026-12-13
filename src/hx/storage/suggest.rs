//! Matches the rule table against fixed paths under $HOME and the directories a scan recorded

use std::collections::{HashMap, HashSet};
use std::os::unix::fs::MetadataExt;
use std::path::{Path, PathBuf};
use std::process::Command;
use std::time::{SystemTime, UNIX_EPOCH};

use serde::Serialize;

use super::rules::{Group, RULES, Risk, Rule, Target};
use super::scan::{self, Tree};

#[derive(Debug, Clone, Serialize)]
pub struct Suggestion {
    pub id: String,
    pub rule: &'static str,
    pub title: &'static str,
    pub what: &'static str,
    pub path: PathBuf,
    pub bytes: u64,
    pub risk: Risk,
    pub regenerable: bool,
    pub permanent_ok: bool,
    pub trash_ok: bool,
    pub info_only: bool,
    #[serde(skip_serializing_if = "Option::is_none")]
    pub note: Option<String>,
}

fn fnv(s: &[u8]) -> u32 {
    s.iter().fold(0x811c9dc5u32, |h, b| {
        (h ^ u32::from(*b)).wrapping_mul(0x01000193)
    })
}

fn make(rule: &'static Rule, path: PathBuf, bytes: u64, note: Option<String>) -> Suggestion {
    Suggestion {
        id: format!(
            "{}-{:06x}",
            rule.id,
            fnv(path.as_os_str().as_encoded_bytes()) & 0xff_ffff
        ),
        rule: rule.id,
        title: rule.title,
        what: rule.what,
        path,
        bytes,
        risk: rule.risk,
        regenerable: rule.regenerable,
        permanent_ok: rule.permanent_ok,
        trash_ok: rule.trash_ok,
        info_only: rule.info_only,
        note,
    }
}

fn is_real_dir(p: &Path) -> bool {
    std::fs::symlink_metadata(p).is_ok_and(|m| m.is_dir())
}

fn mtime(p: &Path) -> i64 {
    std::fs::symlink_metadata(p).map_or(0, |m| m.mtime())
}

/// Size from the scan when the path is inside it, otherwise a small scan of its own
fn size_of(tree: Option<&Tree>, p: &Path) -> (u64, Option<String>) {
    const PARTIAL: &str = "有内容读不了, 实际可能更大";
    if let Some(t) = tree {
        if let Some(id) = t.find(p) {
            let n = t.node(id);
            return (n.total, n.unreadable.then(|| PARTIAL.to_string()));
        }
    }
    match scan::scan(p, 0) {
        Ok(t) if t.stats.errors > 0 => (t.stats.bytes, Some(PARTIAL.into())),
        Ok(t) => (t.stats.bytes, None),
        Err(_) => (0, Some("读不了这个目录".into())),
    }
}

/// Newest mtime of the directory and the directories right under it
fn newest_mtime(tree: &Tree, id: u32) -> i64 {
    tree.children(id)
        .map(|c| tree.node(c).mtime)
        .chain(std::iter::once(tree.node(id).mtime))
        .max()
        .unwrap_or(0)
}

fn git(dir: &Path, args: &[&str]) -> Option<String> {
    let out = Command::new("git")
        .arg("-C")
        .arg(dir)
        .args(args)
        .output()
        .ok()?;
    out.status
        .success()
        .then(|| String::from_utf8_lossy(&out.stdout).into_owned())
}

/// A worktree with nothing uncommitted whose HEAD is already in the main line
pub fn worktree_is_done(dir: &Path) -> Result<(), &'static str> {
    if !dir.join(".git").is_file() {
        return Err("不是 git 工作树");
    }
    match git(dir, &["status", "--porcelain"]) {
        Some(s) if s.trim().is_empty() => {}
        Some(_) => return Err("有未提交的改动"),
        None => return Err("git 读不了它"),
    }
    let merged = ["origin/main", "origin/master", "main", "master"]
        .iter()
        .filter(|r| git(dir, &["rev-parse", "--verify", "-q", r]).is_some())
        .any(|r| git(dir, &["merge-base", "--is-ancestor", "HEAD", r]).is_some());
    if merged {
        Ok(())
    } else {
        Err("分支还没合进主线")
    }
}

struct Ctx<'a> {
    tree: Option<&'a Tree>,
    home: &'a Path,
    now: i64,
    git_roots: HashMap<PathBuf, Option<PathBuf>>,
}

impl Ctx<'_> {
    /// The repository root holding this directory, if any
    fn git_root(&mut self, dir: &Path) -> Option<PathBuf> {
        let mut cur = Some(dir);
        let mut seen = Vec::new();
        let mut found = None;
        while let Some(d) = cur {
            if let Some(v) = self.git_roots.get(d) {
                found = v.clone();
                break;
            }
            seen.push(d.to_path_buf());
            if d.join(".git").exists() {
                found = Some(d.to_path_buf());
                break;
            }
            if d == self.home || d == Path::new("/") {
                break;
            }
            cur = d.parent();
        }
        for d in seen {
            self.git_roots.insert(d, found.clone());
        }
        found
    }

    fn old_enough(&self, mtime: i64, days: u64) -> bool {
        self.now - mtime >= (days * 86400) as i64
    }
}

fn stem(name: &str) -> &str {
    match name.rfind('-') {
        Some(i) if name[i + 1..].chars().all(|c| c.is_ascii_digit()) => &name[..i],
        _ => name,
    }
}

fn old_versions(
    ctx: &Ctx,
    rule: &'static Rule,
    dir: &Path,
    group: Group,
    keep: usize,
) -> Vec<Suggestion> {
    let Ok(rd) = std::fs::read_dir(dir) else {
        return Vec::new();
    };
    let mut groups: HashMap<String, Vec<(i64, PathBuf)>> = HashMap::new();
    for e in rd.flatten() {
        let p = e.path();
        if !is_real_dir(&p) {
            continue;
        }
        let name = e.file_name().to_string_lossy().into_owned();
        let key = match group {
            Group::ByStem => stem(&name).to_string(),
            Group::All => String::new(),
        };
        groups.entry(key).or_default().push((mtime(&p), p));
    }
    let mut out = Vec::new();
    for mut entries in groups.into_values() {
        entries.sort_by_key(|e| std::cmp::Reverse(e.0));
        for (m, p) in entries.into_iter().skip(keep) {
            if ctx.old_enough(m, rule.min_age_days) {
                let (bytes, note) = size_of(ctx.tree, &p);
                out.push(make(rule, p, bytes, note));
            }
        }
    }
    out
}

fn artifacts(ctx: &mut Ctx, tree: &Tree, out: &mut Vec<Suggestion>) {
    let mut taken: HashSet<u32> = HashSet::new();
    let mut ids = tree.candidates.clone();
    ids.sort_unstable();
    for id in ids {
        let chain = tree.ancestry(id);
        // nested build dirs inside node_modules or an already listed artifact are covered by it
        if chain[..chain.len() - 1].iter().any(|a| {
            taken.contains(a) || {
                let n = &*tree.node(*a).name;
                n == "node_modules" || n == ".git"
            }
        }) {
            continue;
        }
        let name = tree.name(id);
        let path = tree.path(id);
        let parent = path.parent().unwrap_or(Path::new("/")).to_path_buf();
        for rule in RULES {
            let hit = match rule.target {
                Target::Artifact {
                    name: n,
                    marker,
                    need_git,
                } if n == name && marker.iter().any(|m| parent.join(m).is_file()) => {
                    let root = ctx.git_root(&parent);
                    // the project counts as touched when its own folders or its git index changed
                    let project = tree.node(id).parent;
                    let touched = newest_mtime(tree, id)
                        .max(newest_mtime(tree, project))
                        .max(root.as_deref().map_or(0, |r| mtime(&r.join(".git/index"))));
                    (root.is_some() || !need_git) && ctx.old_enough(touched, rule.min_age_days)
                }
                _ => false,
            };
            if hit {
                taken.insert(id);
                out.push(make(rule, path.clone(), tree.node(id).total, None));
                break;
            }
        }
        worktrees(ctx, tree, id, &name, &path, &mut taken, out);
    }
}

fn worktrees(
    ctx: &Ctx,
    tree: &Tree,
    id: u32,
    name: &str,
    path: &Path,
    taken: &mut HashSet<u32>,
    out: &mut Vec<Suggestion>,
) {
    for rule in RULES {
        let Target::Worktree { parent } = rule.target else {
            continue;
        };
        let leaf = parent.rsplit('/').next().unwrap_or(parent);
        if leaf != name || !path.to_string_lossy().ends_with(parent) {
            continue;
        }
        // the directory may be a worktree itself (.tmp-check) or hold several
        let mut dirs: Vec<u32> = vec![id];
        dirs.extend(tree.children(id));
        for d in dirs {
            let p = tree.path(d);
            if worktree_is_done(&p).is_ok()
                && ctx.old_enough(newest_mtime(tree, d), rule.min_age_days)
            {
                taken.insert(d);
                out.push(make(rule, p, tree.node(d).total, None));
            }
        }
        break;
    }
}

/// Every suggestion for this home directory, largest first; `tree` adds artifacts and worktrees
pub fn suggest(tree: Option<&Tree>, home: &Path) -> Vec<Suggestion> {
    let now = SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .map_or(0, |d| d.as_secs() as i64);
    let mut ctx = Ctx {
        tree,
        home,
        now,
        git_roots: HashMap::new(),
    };
    let mut out = Vec::new();
    for rule in RULES {
        match rule.target {
            Target::Home(rel) => {
                let p = home.join(rel);
                if is_real_dir(&p) {
                    let (bytes, note) = size_of(tree, &p);
                    out.push(make(rule, p, bytes, note));
                }
            }
            Target::Abs(abs) => {
                let p = PathBuf::from(abs);
                if is_real_dir(&p) {
                    let (bytes, note) = size_of(tree, &p);
                    out.push(make(rule, p, bytes, note));
                }
            }
            Target::OldVersions { dir, group, keep } => {
                out.extend(old_versions(&ctx, rule, &home.join(dir), group, keep));
            }
            _ => {}
        }
    }
    if let Some(t) = tree {
        artifacts(&mut ctx, t, &mut out);
    }
    out.retain(|s| s.bytes > 0 || s.note.is_some());
    out.sort_by_key(|s| std::cmp::Reverse(s.bytes));
    out
}
