//! What the Processes page lists: groups by origin (the same attribution as the overview), by app
//! name, or every process flat; a search keeps only matching processes

use crate::hx::Analysis;
use crate::hx::origin::{Group, SourceKind};
use crate::hx::shares::group_label;

const MAX_GROUPS: usize = 60;
const MAX_FLAT: usize = 300;
const MIN_GROUP_BYTES: u64 = 16 << 20;

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub enum Mode {
    #[default]
    Origin,
    App,
    Flat,
}

pub struct GroupModel {
    pub key: String,
    pub name: String,
    /// names to look up the app icon by
    pub hints: Vec<String>,
    pub sub: String,
    /// members, largest first
    pub pids: Vec<i32>,
    pub mem: u64,
    pub cpu: f64,
}

pub fn cpu_of(a: &Analysis, pid: i32) -> f64 {
    let p = &a.snap.procs[&pid];
    p.cpu_now.unwrap_or(p.cpu_lifetime) * 100.0
}

/// Name, command line, pid or a listening port contains the query (already lower case)
pub fn matches(a: &Analysis, pid: i32, q: &str) -> bool {
    if q.is_empty() {
        return true;
    }
    let p = &a.snap.procs[&pid].info;
    pid.to_string() == q
        || p.exe_name().to_lowercase().contains(q)
        || p.comm.to_lowercase().contains(q)
        || p.command_line().to_lowercase().contains(q)
        || a.ports
            .get(&pid)
            .is_some_and(|ports| ports.iter().any(|port| port.to_string() == q))
}

pub fn ports_text(ports: &[u16]) -> Option<String> {
    (!ports.is_empty()).then(|| {
        let list: Vec<String> = ports.iter().take(3).map(u16::to_string).collect();
        match ports.len() {
            0..=3 => format!("端口 {}", list.join(", ")),
            n => format!("端口 {} 等 {n} 个", list.join(", ")),
        }
    })
}

fn biggest_exe(a: &Analysis, pids: &[i32]) -> String {
    pids.first()
        .map(|pid| a.snap.procs[pid].info.exe_name().to_string())
        .unwrap_or_default()
}

fn model(
    a: &Analysis,
    key: String,
    name: String,
    groups: &[&Group],
    q: &str,
) -> Option<GroupModel> {
    let mut pids: Vec<i32> = groups
        .iter()
        .flat_map(|g| g.pids.iter().copied())
        .filter(|pid| matches(a, *pid, q))
        .collect();
    if pids.is_empty() {
        return None;
    }
    pids.sort_by_key(|pid| std::cmp::Reverse(a.snap.procs[pid].mem_bytes()));
    let mem = pids.iter().map(|pid| a.snap.procs[pid].mem_bytes()).sum();
    let cpu = pids.iter().map(|pid| cpu_of(a, *pid)).sum();
    let g = groups[0];
    let mut hints = Vec::new();
    if matches!(g.source.kind, SourceKind::App | SourceKind::Ide) {
        hints.push(g.source.name.clone());
    }
    hints.push(name.clone());
    hints.push(biggest_exe(a, &pids));
    let mut sub = vec![if groups.len() > 1 {
        format!("{} 组", groups.len())
    } else {
        g.source.kind.label().to_string()
    }];
    if g.workspace.project.is_some() && groups.len() == 1 {
        sub.push("项目".into());
    }
    sub.push(format!("{} 个进程", pids.len()));
    let mut ports: Vec<u16> = groups.iter().flat_map(|g| a.group_ports(g)).collect();
    ports.sort_unstable();
    ports.dedup();
    sub.extend(ports_text(&ports));
    Some(GroupModel {
        key,
        name,
        hints,
        sub: sub.join(" · "),
        pids,
        mem,
        cpu,
    })
}

fn shown(a: &Analysis, g: &Group, q: &str) -> bool {
    !q.is_empty() || g.rss_bytes + g.swap_bytes >= MIN_GROUP_BYTES || !a.group_ports(g).is_empty()
}

pub fn build(a: &Analysis, mode: Mode, q: &str) -> Vec<GroupModel> {
    let mut out: Vec<GroupModel> = match mode {
        Mode::Origin => a
            .groups
            .iter()
            .filter(|g| shown(a, g, q))
            .filter_map(|g| model(a, format!("o/{}", g.id), group_label(a, g), &[g], q))
            .collect(),
        Mode::App => {
            let mut by_label: Vec<(String, Vec<&Group>)> = Vec::new();
            for g in &a.groups {
                let label = group_label(a, g);
                match by_label.iter_mut().find(|(l, _)| *l == label) {
                    Some((_, v)) => v.push(g),
                    None => by_label.push((label, vec![g])),
                }
            }
            by_label
                .into_iter()
                .filter(|(_, gs)| gs.iter().any(|g| shown(a, g, q)))
                .filter_map(|(label, gs)| model(a, format!("a/{label}"), label, &gs, q))
                .collect()
        }
        Mode::Flat => {
            let mut pids: Vec<i32> = a
                .snap
                .procs
                .keys()
                .copied()
                .filter(|pid| matches(a, *pid, q))
                .collect();
            pids.sort_by_key(|pid| std::cmp::Reverse(a.snap.procs[pid].mem_bytes()));
            pids.truncate(MAX_FLAT);
            let mem = pids.iter().map(|pid| a.snap.procs[pid].mem_bytes()).sum();
            let cpu = pids.iter().map(|pid| cpu_of(a, *pid)).sum();
            return vec![GroupModel {
                key: "flat".into(),
                name: "全部进程".into(),
                hints: Vec::new(),
                sub: format!("{} 个进程", pids.len()),
                pids,
                mem,
                cpu,
            }];
        }
    };
    out.sort_by_key(|m| std::cmp::Reverse(m.mem));
    out.truncate(MAX_GROUPS);
    out
}

/// "3:57" under a day, else "2 天"
pub fn hm(secs: f64) -> String {
    let s = secs as u64;
    if s < 86400 {
        format!("{}:{:02}", s / 3600, s % 3600 / 60)
    } else {
        format!("{} 天", s / 86400)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn uptimes_read_as_hours_and_minutes() {
        assert_eq!(hm(0.0), "0:00");
        assert_eq!(hm(3.0 * 3600.0 + 57.0 * 60.0 + 5.0), "3:57");
        assert_eq!(hm(3.0 * 86400.0), "3 天");
    }

    #[test]
    fn ports_list_the_first_three() {
        assert_eq!(ports_text(&[]), None);
        assert_eq!(ports_text(&[8325, 8898]).unwrap(), "端口 8325, 8898");
        assert_eq!(ports_text(&[1, 2, 3, 4]).unwrap(), "端口 1, 2, 3 等 4 个");
    }
}
