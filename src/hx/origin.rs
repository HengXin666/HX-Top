//! Who started a process (agent, IDE, terminal or systemd unit) and which repo or worktree it works in

use std::collections::{BTreeMap, HashMap};
use std::path::{Path, PathBuf};

use serde::Serialize;

use super::collector::Snapshot;
use super::procfs::ProcInfo;
use super::rules::{Rule, match_rule};

#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash, Serialize)]
#[serde(rename_all = "snake_case")]
pub enum SourceKind {
    Agent,
    Ide,
    Terminal,
    /// A desktop app the user launched (systemd app-*.scope or app-*.service)
    App,
    Container,
    Unit,
    /// Whatever started it has exited and it was reparented to a reaper
    Orphan,
    Unknown,
}

impl SourceKind {
    pub fn label(self) -> &'static str {
        match self {
            SourceKind::Agent => "Agent",
            SourceKind::Ide => "编辑器",
            SourceKind::Terminal => "终端",
            SourceKind::App => "应用",
            SourceKind::Container => "容器",
            SourceKind::Unit => "系统服务",
            SourceKind::Orphan => "无主进程",
            SourceKind::Unknown => "未知",
        }
    }
}

#[derive(Debug, Clone, PartialEq, Eq, Hash, Serialize)]
pub struct Source {
    pub kind: SourceKind,
    pub name: String,
    /// The ancestor process that is the source; None for systemd units
    pub pid: Option<i32>,
}

impl Source {
    pub fn display(&self) -> String {
        match (self.kind, self.pid) {
            (SourceKind::Orphan | SourceKind::Unknown, _) => {
                format!("{} ({})", self.kind.label(), self.name)
            }
            (_, Some(pid)) => format!("{} {} (pid {pid})", self.kind.label(), self.name),
            (_, None) => format!("{} {}", self.kind.label(), self.name),
        }
    }
}

struct SourcePattern {
    kind: SourceKind,
    name: &'static str,
    exe: &'static [&'static str],
    /// For interpreters such as node: the command line must contain one of these
    args: &'static [&'static str],
}

#[rustfmt::skip]
static SOURCES: &[SourcePattern] = &[
    SourcePattern { kind: SourceKind::Agent, name: "Codex", exe: &["codex", "codex-linux-x64"], args: &[] },
    SourcePattern { kind: SourceKind::Agent, name: "Codex", exe: &["node"], args: &["@openai/codex", "/codex.js"] },
    SourcePattern { kind: SourceKind::Agent, name: "Claude Code", exe: &["claude"], args: &[] },
    SourcePattern { kind: SourceKind::Agent, name: "Claude Code", exe: &["node", "bun"], args: &["claude-code", "@anthropic-ai/claude"] },
    SourcePattern { kind: SourceKind::Agent, name: "Gemini CLI", exe: &["node", "gemini"], args: &["gemini-cli", "/gemini"] },
    SourcePattern { kind: SourceKind::Agent, name: "Cursor Agent", exe: &["cursor-agent"], args: &[] },
    SourcePattern { kind: SourceKind::Agent, name: "opencode", exe: &["opencode"], args: &[] },
    SourcePattern { kind: SourceKind::Agent, name: "aider", exe: &["aider"], args: &[] },
    SourcePattern { kind: SourceKind::Agent, name: "hxoa", exe: &["hxoad"], args: &[] },
    SourcePattern { kind: SourceKind::Agent, name: "dsh", exe: &["dsh"], args: &[] },
    SourcePattern { kind: SourceKind::Ide, name: "VS Code", exe: &["code", "code-oss", "codium", "electron"], args: &[] },
    SourcePattern { kind: SourceKind::Ide, name: "Cursor", exe: &["cursor"], args: &[] },
    SourcePattern { kind: SourceKind::Ide, name: "Zed", exe: &["zed", "zed-editor", "zeditor"], args: &[] },
    SourcePattern { kind: SourceKind::Ide, name: "JetBrains", exe: &["java"], args: &["com.intellij", "jetbrains"] },
    SourcePattern { kind: SourceKind::Container, name: "container", exe: &["containerd-shim-runc-v2", "containerd-shim", "conmon"], args: &[] },
    SourcePattern { kind: SourceKind::Terminal, name: "tmux", exe: &["tmux", "tmux: server"], args: &[] },
    SourcePattern { kind: SourceKind::Terminal, name: "Konsole", exe: &["konsole"], args: &[] },
    SourcePattern { kind: SourceKind::Terminal, name: "Yakuake", exe: &["yakuake"], args: &[] },
    SourcePattern { kind: SourceKind::Terminal, name: "Kitty", exe: &["kitty"], args: &[] },
    SourcePattern { kind: SourceKind::Terminal, name: "Alacritty", exe: &["alacritty"], args: &[] },
    SourcePattern { kind: SourceKind::Terminal, name: "WezTerm", exe: &["wezterm-gui", "wezterm-mux-server"], args: &[] },
    SourcePattern { kind: SourceKind::Terminal, name: "foot", exe: &["foot", "footclient"], args: &[] },
    SourcePattern { kind: SourceKind::Terminal, name: "Ghostty", exe: &["ghostty"], args: &[] },
    SourcePattern { kind: SourceKind::Terminal, name: "GNOME Terminal", exe: &["gnome-terminal-server", "kgx", "ptyxis"], args: &[] },
    SourcePattern { kind: SourceKind::Terminal, name: "xterm", exe: &["xterm", "tilix", "terminator"], args: &[] },
];

/// Some(source) when this process is itself an agent, IDE or terminal
pub fn classify_source(p: &ProcInfo) -> Option<Source> {
    let exe = p.exe_name();
    let cmd = p.cmdline.join(" ");
    SOURCES
        .iter()
        .find(|s| {
            s.exe.iter().any(|e| *e == exe || *e == p.comm)
                && (s.args.is_empty() || s.args.iter().any(|a| cmd.contains(a)))
        })
        .map(|s| Source {
            kind: s.kind,
            name: match s.kind {
                SourceKind::Container => container_id(&p.cmdline).unwrap_or(s.name).to_string(),
                _ => s.name.to_string(),
            },
            pid: Some(p.pid),
        })
}

/// The short id after -id or --cid in a container shim's command line
fn container_id(cmdline: &[String]) -> Option<&str> {
    let i = cmdline
        .iter()
        .position(|a| a == "-id" || a == "--cid" || a == "-c")?;
    let id = cmdline.get(i + 1)?;
    Some(&id[..id.len().min(12)])
}

/// Unit name prefixes that are really an agent running commands in transient scopes
const AGENT_UNITS: &[(&str, &str)] = &[("dsh-subprocess", "dsh"), ("hxoa-", "hxoa")];

/// Systemd escapes such as \x2f and \x20
fn unescape_unit(s: &str) -> String {
    let mut out = String::with_capacity(s.len());
    let mut rest = s;
    while let Some(i) = rest.find("\\x") {
        out.push_str(&rest[..i]);
        match rest
            .get(i + 2..i + 4)
            .and_then(|h| u8::from_str_radix(h, 16).ok())
        {
            Some(b) => {
                out.push(b as char);
                rest = &rest[i + 4..];
            }
            None => {
                out.push_str("\\x");
                rest = &rest[i + 2..];
            }
        }
    }
    out.push_str(rest);
    out
}

/// The unit a process runs in, from its cgroup path:
/// app-org.kde.konsole-1234.scope -> (App, konsole), app-firefox@ab12.service -> (App, firefox),
/// verge-mihomo.service -> (Unit, verge-mihomo)
pub fn unit_from_cgroup(cgroup: &str) -> Option<(SourceKind, String)> {
    let leaf = cgroup
        .rsplit('/')
        .filter(|c| *c != "main.scope" && *c != "init.scope")
        .find(|c| c.ends_with(".service") || c.ends_with(".scope"))?;
    let is_scope = leaf.ends_with(".scope");
    let base = leaf.trim_end_matches(".service").trim_end_matches(".scope");
    let (is_app, base) = match base.strip_prefix("app-") {
        Some(rest) => (true, rest),
        None => (false, base),
    };
    let mut name = base.split('@').next().unwrap_or(base);
    if is_scope {
        if let Some((head, tail)) = name.rsplit_once('-') {
            if tail.chars().all(|c| c.is_ascii_hexdigit()) {
                name = head;
            }
        }
    }
    if let Some((_, agent)) = AGENT_UNITS
        .iter()
        .find(|(prefix, _)| name.starts_with(prefix))
    {
        return Some((SourceKind::Agent, agent.to_string()));
    }
    let name = unescape_unit(name);
    let name = name.rsplit('/').next().unwrap_or(&name);
    let reverse_dns = ["org.", "com.", "net.", "io.", "dev."]
        .iter()
        .any(|p| name.starts_with(p));
    let name = if reverse_dns {
        name.rsplit('.').next().unwrap_or(name)
    } else {
        name
    };
    let kind = if is_app {
        SourceKind::App
    } else {
        SourceKind::Unit
    };
    Some((kind, name.to_string()))
}

/// Processes that adopt orphans: init, the per-user systemd and container shims
fn is_reaper(p: &ProcInfo) -> bool {
    p.pid == 1 || p.comm == "systemd" || p.comm.starts_with("containerd-shim")
}

/// Walk up the parent chain to the nearest agent, IDE or terminal; fall back to the systemd unit
pub fn find_source(
    snap: &Snapshot,
    sources: &HashMap<i32, Source>,
    pid: i32,
) -> (Source, Vec<i32>) {
    let mut chain = Vec::new();
    let mut cur = snap.procs.get(&pid).map(|p| p.info.ppid);
    while let Some(ppid) = cur {
        let Some(parent) = snap.procs.get(&ppid) else {
            break;
        };
        chain.push(ppid);
        if let Some(mut src) = sources.get(&ppid).cloned() {
            // helpers of one app (VS Code's pty host, extension host) roll up to its topmost process
            let mut top = parent;
            while let Some(up) = snap.procs.get(&top.info.ppid) {
                match sources.get(&up.info.pid) {
                    Some(s) if s.name == src.name && chain.len() < 64 => {
                        chain.push(up.info.pid);
                        src.pid = Some(up.info.pid);
                        top = up;
                    }
                    _ => break,
                }
            }
            return (src, chain);
        }
        if ppid <= 1 || chain.len() > 64 {
            break;
        }
        cur = Some(parent.info.ppid);
    }
    let unit = snap
        .procs
        .get(&pid)
        .and_then(|p| unit_from_cgroup(&p.info.cgroup));
    let ended_at_reaper = chain
        .last()
        .and_then(|top| snap.procs.get(top))
        .is_some_and(|p| is_reaper(&p.info));
    let source = match unit {
        Some((kind, name)) => Source {
            kind,
            name,
            pid: None,
        },
        None if ended_at_reaper => Source {
            kind: SourceKind::Orphan,
            name: "启动它的程序已经退出".into(),
            pid: None,
        },
        None => Source {
            kind: SourceKind::Unknown,
            name: "-".into(),
            pid: None,
        },
    };
    (source, chain)
}

#[derive(Debug, Clone, PartialEq, Eq, Hash, Serialize, Default)]
pub struct Workspace {
    /// Main project dir, the part before any agent worktree marker, or the git root
    pub project: Option<PathBuf>,
    /// Agent worktree label such as workers/oa_2-1 / wt/612-p3
    pub worktree: Option<String>,
    pub repo_root: Option<PathBuf>,
}

impl Workspace {
    pub fn display(&self) -> String {
        let project = self
            .project
            .as_deref()
            .and_then(Path::file_name)
            .map(|n| n.to_string_lossy().into_owned());
        match (project, &self.worktree) {
            (Some(p), Some(w)) => format!("{p} · {w}"),
            (Some(p), None) => p,
            (None, Some(w)) => w.clone(),
            (None, None) => "-".into(),
        }
    }
}

/// Agent worktree markers: .hxoa/workers/<id>, .hxoa-wt/<name>, .tmp-check/wt/<name>, .wt/<name>, .worktrees/<name>
pub fn worktree_of(path: &Path) -> (Option<PathBuf>, Option<String>) {
    let parts: Vec<&str> = path
        .components()
        .filter_map(|c| c.as_os_str().to_str())
        .collect();
    let mut labels = Vec::new();
    let mut project_end = None;
    let mut i = 0;
    while i < parts.len() {
        let next = |k: usize| parts.get(i + k).copied();
        let hit = match (parts[i], next(1), next(2)) {
            (".hxoa", Some("workers"), Some(id)) => Some((format!("workers/{id}"), 3)),
            (".hxoa-wt", Some(name), _) => Some((format!("wt/{name}"), 2)),
            (".tmp-check", Some("wt"), Some(name)) => Some((format!("tmp-check/{name}"), 3)),
            (".wt" | ".worktrees", Some(name), _) => Some((format!("wt/{name}"), 2)),
            _ => None,
        };
        if let Some((label, len)) = hit {
            project_end.get_or_insert(i);
            labels.push(label);
            i += len;
        } else {
            i += 1;
        }
    }
    let project = project_end.map(|end| parts[..end].iter().collect::<PathBuf>());
    let worktree = (!labels.is_empty()).then(|| labels.join(" / "));
    (project, worktree)
}

#[derive(Default)]
pub struct RepoCache(HashMap<PathBuf, Option<PathBuf>>);

impl RepoCache {
    pub fn repo_root(&mut self, dir: &Path) -> Option<PathBuf> {
        if let Some(hit) = self.0.get(dir) {
            return hit.clone();
        }
        if self.0.len() > 4096 {
            self.0.clear();
        }
        let root = dir
            .ancestors()
            .find(|d| d.join(".git").exists())
            .map(Path::to_path_buf);
        self.0.insert(dir.to_path_buf(), root.clone());
        root
    }

    pub fn workspace(&mut self, cwd: Option<&Path>) -> Workspace {
        let Some(cwd) = cwd else {
            return Workspace::default();
        };
        let repo_root = self.repo_root(cwd);
        let (project, worktree) = worktree_of(cwd);
        let project = project.or_else(|| repo_root.clone());
        Workspace {
            project,
            worktree,
            repo_root,
        }
    }
}

#[derive(Debug, Clone, Serialize)]
pub struct Attribution {
    #[serde(skip)]
    pub rule: Option<&'static Rule>,
    pub source: Source,
    /// Ancestors from the parent up to the source
    pub chain: Vec<i32>,
    pub workspace: Workspace,
    pub group_id: String,
    /// The process is itself an agent, IDE or terminal; ending a group never touches it
    pub is_source: bool,
}

#[derive(Debug, Clone, Serialize)]
pub struct Group {
    pub id: String,
    pub source: Source,
    pub workspace: Workspace,
    pub pids: Vec<i32>,
    pub rss_bytes: u64,
    pub swap_bytes: u64,
    pub cpu_percent: f64,
}

pub fn group_id(source: &Source, ws: &Workspace) -> String {
    let key = format!(
        "{:?}|{}|{:?}|{:?}|{:?}",
        source.kind, source.name, source.pid, ws.project, ws.worktree
    );
    // FNV-1a: stable across runs, unlike std's randomized hasher
    let hash = key.bytes().fold(0xcbf29ce484222325u64, |h, b| {
        (h ^ b as u64).wrapping_mul(0x100000001b3)
    });
    format!("{:012x}", hash & 0xffff_ffff_ffff)
}

pub fn attribute(snap: &Snapshot, repos: &mut RepoCache) -> BTreeMap<i32, Attribution> {
    let sources: HashMap<i32, Source> = snap
        .procs
        .values()
        .filter_map(|p| classify_source(&p.info).map(|s| (p.info.pid, s)))
        .collect();
    snap.procs
        .values()
        .map(|p| {
            let (source, chain) = find_source(snap, &sources, p.info.pid);
            let workspace = repos.workspace(p.info.cwd.as_deref());
            let group_id = group_id(&source, &workspace);
            let attr = Attribution {
                rule: match_rule(&p.info),
                is_source: sources.contains_key(&p.info.pid),
                source,
                chain,
                workspace,
                group_id,
            };
            (p.info.pid, attr)
        })
        .collect()
}

/// Groups sorted by memory plus swap, largest first
pub fn groups(snap: &Snapshot, attrs: &BTreeMap<i32, Attribution>) -> Vec<Group> {
    let mut by_id: HashMap<&str, Group> = HashMap::new();
    for (pid, a) in attrs {
        let p = &snap.procs[pid];
        let g = by_id.entry(&a.group_id).or_insert_with(|| Group {
            id: a.group_id.clone(),
            source: a.source.clone(),
            workspace: a.workspace.clone(),
            pids: Vec::new(),
            rss_bytes: 0,
            swap_bytes: 0,
            cpu_percent: 0.0,
        });
        g.pids.push(*pid);
        g.rss_bytes += p.info.rss_bytes;
        g.swap_bytes += p.info.swap_bytes;
        g.cpu_percent += p.cpu_now.unwrap_or(p.cpu_lifetime) * 100.0;
    }
    let mut out: Vec<Group> = by_id.into_values().collect();
    out.sort_by_key(|g| std::cmp::Reverse(g.rss_bytes + g.swap_bytes));
    out
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn worktree_markers_split_project_and_label() {
        let (p, w) = worktree_of(Path::new(
            "/home/hx/code/HX-AIOA/.hxoa/workers/oa_2-7/.hxoa-wt/612-p3/web",
        ));
        assert_eq!(p.unwrap(), Path::new("/home/hx/code/HX-AIOA"));
        assert_eq!(w.unwrap(), "workers/oa_2-7 / wt/612-p3");

        let (p, w) = worktree_of(Path::new("/x/blog/.wt/desk-lyrics/src"));
        assert_eq!(p.unwrap(), Path::new("/x/blog"));
        assert_eq!(w.unwrap(), "wt/desk-lyrics");

        let (p, w) = worktree_of(Path::new("/x/HX-UI/.tmp-check/wt/abc"));
        assert_eq!(p.unwrap(), Path::new("/x/HX-UI"));
        assert_eq!(w.unwrap(), "tmp-check/abc");

        assert_eq!(worktree_of(Path::new("/x/plain")), (None, None));
    }

    #[test]
    fn units_are_read_from_the_cgroup_leaf() {
        let app = |n: &str| Some((SourceKind::App, n.to_string()));
        let base = "/user.slice/user-1000.slice/user@1000.service/app.slice/";
        assert_eq!(
            unit_from_cgroup(&format!("{base}app-org.kde.dolphin-17521.scope/main.scope")),
            app("dolphin")
        );
        assert_eq!(
            unit_from_cgroup(&format!("{base}app-firefox@b7eb349d.service")),
            app("firefox")
        );
        assert_eq!(
            unit_from_cgroup(&format!("{base}app-Clash\\x20Verge@autostart.service")),
            app("Clash Verge")
        );
        assert_eq!(
            unit_from_cgroup(&format!(
                "{base}app-\\x2fhome\\x2fhx\\x2fBotArk\\x2d1.7.0.AppImage@36.service"
            )),
            app("BotArk-1.7.0.AppImage")
        );
        assert_eq!(
            unit_from_cgroup(&format!("{base}verge-mihomo.service")),
            Some((SourceKind::Unit, "verge-mihomo".to_string()))
        );
        assert_eq!(
            unit_from_cgroup(&format!("{base}dsh-subprocess-17159.scope")),
            Some((SourceKind::Agent, "dsh".to_string()))
        );
        assert_eq!(unit_from_cgroup("/"), None);
    }

    #[test]
    fn group_ids_are_stable() {
        let s = Source {
            kind: SourceKind::Agent,
            name: "Codex".into(),
            pid: Some(10),
        };
        let w = Workspace {
            project: Some("/a".into()),
            worktree: None,
            repo_root: None,
        };
        assert_eq!(group_id(&s, &w), group_id(&s.clone(), &w.clone()));
        assert_eq!(group_id(&s, &w).len(), 12);
    }
}
