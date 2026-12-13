//! Queries over a finished scan: children largest first, paths, lookups and JSON views

use std::path::{Path, PathBuf};

use serde::Serialize;

use super::scan::{FileEntry, NONE, Node, Tree};

pub struct Children<'a> {
    tree: &'a Tree,
    next: u32,
}

impl Iterator for Children<'_> {
    type Item = u32;
    fn next(&mut self) -> Option<u32> {
        let id = self.next;
        let n = self.tree.nodes.get(id as usize)?;
        self.next = n.next_sibling;
        Some(id)
    }
}

impl Tree {
    /// Children largest first
    pub fn children(&self, id: u32) -> Children<'_> {
        Children {
            tree: self,
            next: self.nodes.get(id as usize).map_or(NONE, |n| n.first_child),
        }
    }

    pub fn node(&self, id: u32) -> &Node {
        &self.nodes[id as usize]
    }

    pub fn name(&self, id: u32) -> String {
        self.nodes[id as usize].name.to_string_lossy().into_owned()
    }

    pub fn path(&self, id: u32) -> PathBuf {
        let mut parts = Vec::new();
        let mut cur = id;
        while cur != 0 && cur != NONE {
            parts.push(&*self.nodes[cur as usize].name);
            cur = self.nodes[cur as usize].parent;
        }
        let mut p = self.root.clone();
        p.extend(parts.into_iter().rev());
        p
    }

    /// Root to id, inclusive
    pub fn ancestry(&self, id: u32) -> Vec<u32> {
        let mut out = vec![id];
        let mut cur = id;
        while cur != 0 && cur != NONE {
            cur = self.nodes[cur as usize].parent;
            out.push(cur);
        }
        out.reverse();
        out
    }

    pub fn find(&self, path: &Path) -> Option<u32> {
        let rest = path.strip_prefix(&self.root).ok()?;
        let mut cur = 0u32;
        for part in rest.components() {
            let name = part.as_os_str();
            cur = self
                .children(cur)
                .find(|c| &*self.nodes[*c as usize].name == name)?;
        }
        Some(cur)
    }

    pub fn file_path(&self, f: &FileEntry) -> PathBuf {
        self.path(f.dir).join(&*f.name)
    }

    pub fn view(&self, id: u32, depth: usize, top: usize) -> DirView {
        let n = self.node(id);
        let all: Vec<u32> = if depth == 0 {
            Vec::new()
        } else {
            self.children(id).collect()
        };
        DirView {
            path: self.path(id).to_string_lossy().into_owned(),
            bytes: n.total,
            files: n.all_files,
            unreadable: n.unreadable,
            more: all.len().saturating_sub(top),
            children: all
                .into_iter()
                .take(top)
                .map(|c| self.view(c, depth - 1, top))
                .collect(),
        }
    }
}

#[derive(Debug, Serialize)]
pub struct DirView {
    pub path: String,
    pub bytes: u64,
    pub files: u64,
    #[serde(skip_serializing_if = "std::ops::Not::not")]
    pub unreadable: bool,
    #[serde(skip_serializing_if = "Vec::is_empty")]
    pub children: Vec<DirView>,
    #[serde(skip_serializing_if = "is_zero")]
    pub more: usize,
}

fn is_zero(n: &usize) -> bool {
    *n == 0
}
