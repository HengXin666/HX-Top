//! The process list as a tree: one head row per app (system processes in one group) with its
//! processes under it; which groups are open is remembered like the other folds

use std::cell::RefCell;
use std::collections::{HashMap, HashSet};
use std::rc::Rc;

use gtk::gio;
use gtk::glib::Object;
use gtk::prelude::*;

use crate::ui::widgets::fold;
use crate::utils::app::AppsContext;

use super::process_entry::ProcessEntry;

/// Key of the group that holds processes of no running app
const SYSTEM: &str = "app:";
/// Kernel threads: no command line and no memory of their own
const KERNEL: &str = "kernel";

type Children = Rc<RefCell<HashMap<String, gio::ListStore>>>;

pub struct Groups {
    pub roots: gio::ListStore,
    children: Children,
    heads: HashMap<String, ProcessEntry>,
    /// Groups a search opened; never remembered, closed again when the search ends
    auto_open: RefCell<HashSet<String>>,
    pub tree: gtk::TreeListModel,
}

/// The process behind a list item: a tree row's item, or the item itself
pub fn entry_of(obj: &Object) -> Option<ProcessEntry> {
    match obj.downcast_ref::<gtk::TreeListRow>() {
        Some(row) => row.item().and_downcast::<ProcessEntry>(),
        None => obj.downcast_ref::<ProcessEntry>().cloned(),
    }
}

fn fold_key(group: &str) -> String {
    format!("processes/{group}")
}

impl Groups {
    pub fn new() -> Self {
        let roots = gio::ListStore::new::<ProcessEntry>();
        let children: Children = Rc::default();
        let c = children.clone();
        let tree = gtk::TreeListModel::new(roots.clone(), false, false, move |obj| {
            let e = obj.downcast_ref::<ProcessEntry>()?;
            if !e.is_group() {
                return None;
            }
            c.borrow()
                .get(e.group().as_str())
                .map(|s| s.clone().upcast::<gio::ListModel>())
        });
        Groups {
            roots,
            children,
            heads: HashMap::new(),
            auto_open: RefCell::default(),
            tree,
        }
    }

    /// The member entries of a head row
    pub fn members(&self, head: &ProcessEntry) -> Vec<ProcessEntry> {
        self.children
            .borrow()
            .get(head.group().as_str())
            .map(|s| s.iter::<ProcessEntry>().flatten().collect())
            .unwrap_or_default()
    }

    /// Put every entry under its app; called after the flat entries were updated
    pub fn sync(
        &mut self,
        apps: &AppsContext,
        entries: &HashMap<i32, ProcessEntry>,
        searching: bool,
    ) {
        let mut owner: HashMap<i32, (String, String, gio::Icon)> = HashMap::new();
        for app in apps.running_apps_iter() {
            let key = format!("app:{}", app.id.as_deref().unwrap_or(""));
            let name = if app.id.is_none() {
                "系统进程".to_string()
            } else {
                app.display_name.clone()
            };
            for pid in app.pids() {
                owner.insert(*pid, (key.clone(), name.clone(), app.icon.clone()));
            }
        }
        let system_icon: gio::Icon = gio::ThemedIcon::new("system-processes-symbolic").into();
        let mut wanted: HashMap<String, (String, gio::Icon, Vec<ProcessEntry>)> = HashMap::new();
        for (pid, e) in entries {
            let kernel = e.commandline().is_empty() && e.memory_usage() == 0;
            let (key, name, icon) = if kernel {
                (KERNEL.into(), "内核线程".into(), system_icon.clone())
            } else {
                owner
                    .get(pid)
                    .cloned()
                    .unwrap_or_else(|| (SYSTEM.into(), "系统进程".into(), system_icon.clone()))
            };
            wanted
                .entry(key)
                .or_insert_with(|| (name, icon, Vec::new()))
                .2
                .push(e.clone());
        }

        // groups that emptied out go first, then members move, then new groups arrive
        let gone: Vec<String> = self
            .heads
            .keys()
            .filter(|k| !wanted.contains_key(*k))
            .cloned()
            .collect();
        for key in gone {
            if let Some(head) = self.heads.remove(&key) {
                if let Some(pos) = self.roots.find(&head) {
                    self.roots.remove(pos);
                }
            }
            self.children.borrow_mut().remove(&key);
        }
        let mut added = Vec::new();
        for (key, (name, icon, members)) in &wanted {
            let store = self
                .children
                .borrow_mut()
                .entry(key.clone())
                .or_insert_with(gio::ListStore::new::<ProcessEntry>)
                .clone();
            let keep: HashSet<i32> = members.iter().map(ProcessEntry::pid).collect();
            store.retain(|o| {
                o.downcast_ref::<ProcessEntry>()
                    .is_some_and(|e| keep.contains(&e.pid()))
            });
            let have: HashSet<i32> = store
                .iter::<ProcessEntry>()
                .flatten()
                .map(|e| e.pid())
                .collect();
            let new: Vec<ProcessEntry> = members
                .iter()
                .filter(|e| !have.contains(&e.pid()))
                .cloned()
                .collect();
            if !new.is_empty() {
                store.extend_from_slice(&new);
            }
            let label = format!("{name} ({})", members.len());
            let head = self.heads.entry(key.clone()).or_insert_with(|| {
                added.push(key.clone());
                ProcessEntry::new_group(key, &label, icon)
            });
            head.update_group(&label, members);
        }
        if !added.is_empty() {
            let heads: Vec<ProcessEntry> = added.iter().map(|k| self.heads[k].clone()).collect();
            self.roots.extend_from_slice(&heads);
        }
        self.sync_open(&added, searching);
    }

    /// New groups open as remembered; toggles of the others are remembered, except while a search
    /// opens groups on its own
    fn sync_open(&self, added: &[String], searching: bool) {
        for i in 0..self.roots.n_items() {
            let (Some(row), Some(head)) = (
                self.tree.child_row(i),
                self.roots.item(i).and_downcast::<ProcessEntry>(),
            ) else {
                continue;
            };
            let key = head.group();
            if added.contains(&key) {
                if fold::is_open(&fold_key(&key), false) {
                    row.set_expanded(true);
                }
            } else if !searching
                && !self.auto_open.borrow().contains(&key)
                && row.is_expanded() != fold::is_open(&fold_key(&key), false)
            {
                fold::remember(&fold_key(&key), row.is_expanded());
            }
        }
    }

    /// While searching, open every group with a match so the matches are visible
    pub fn open_matches(&self, matches: impl Fn(&ProcessEntry) -> bool) {
        for i in 0..self.roots.n_items() {
            let (Some(row), Some(head)) = (
                self.tree.child_row(i),
                self.roots.item(i).and_downcast::<ProcessEntry>(),
            ) else {
                continue;
            };
            if !row.is_expanded() && self.members(&head).iter().any(&matches) {
                self.auto_open.borrow_mut().insert(head.group().to_string());
                row.set_expanded(true);
            }
        }
    }

    /// Put the groups a search opened back as remembered
    pub fn end_search(&self) {
        let auto = std::mem::take(&mut *self.auto_open.borrow_mut());
        if auto.is_empty() {
            return;
        }
        for i in 0..self.roots.n_items() {
            let (Some(row), Some(head)) = (
                self.tree.child_row(i),
                self.roots.item(i).and_downcast::<ProcessEntry>(),
            ) else {
                continue;
            };
            let key = head.group();
            if auto.contains(key.as_str()) {
                row.set_expanded(fold::is_open(&fold_key(&key), false));
            }
        }
    }
}

impl Default for Groups {
    fn default() -> Self {
        Self::new()
    }
}

impl std::fmt::Debug for Groups {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        f.write_str("Groups")
    }
}
