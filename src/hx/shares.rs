//! Memory by origin group, labelled the way a person would name it

use super::Analysis;
use super::origin::{Group, SourceKind};

pub const TOP_GROUPS: usize = 5;

/// Short human name for a group: the project and worktree when known, else the source or main program
pub fn group_label(a: &Analysis, g: &Group) -> String {
    if let Some(project) = g.workspace.project.as_deref().and_then(|p| p.file_name()) {
        let project = project.to_string_lossy();
        return match g
            .workspace
            .worktree
            .as_deref()
            .and_then(|w| w.rsplit('/').next())
        {
            Some(wt) => format!("{project} 工作树 {wt}"),
            None => project.into_owned(),
        };
    }
    match g.source.kind {
        SourceKind::App
        | SourceKind::Unit
        | SourceKind::Agent
        | SourceKind::Ide
        | SourceKind::Terminal => g.source.name.clone(),
        _ => g
            .pids
            .iter()
            .max_by_key(|pid| a.snap.procs[pid].mem_bytes())
            .map(|pid| match a.attrs[pid].rule {
                Some(r) => r.title.to_string(),
                None => a.snap.procs[pid].info.exe_name().to_string(),
            })
            .unwrap_or_else(|| g.source.name.clone()),
    }
}

/// Top groups by memory plus swap, equal labels merged as "name x2", then everything else as "其他"
pub fn group_shares(a: &Analysis) -> Vec<(String, u64)> {
    let mut merged: Vec<(String, u64, usize)> = Vec::new();
    for g in &a.groups {
        let label = group_label(a, g);
        let bytes = g.rss_bytes + g.swap_bytes;
        match merged.iter_mut().find(|(l, _, _)| *l == label) {
            Some(m) => {
                m.1 += bytes;
                m.2 += 1;
            }
            None => merged.push((label, bytes, 1)),
        }
    }
    merged.sort_by_key(|m| std::cmp::Reverse(m.1));
    let other: u64 = merged.iter().skip(TOP_GROUPS).map(|m| m.1).sum();
    merged
        .into_iter()
        .take(TOP_GROUPS)
        .map(|(l, b, n)| (if n > 1 { format!("{l} x{n}") } else { l }, b))
        .chain([("其他".to_string(), other)])
        .collect()
}
