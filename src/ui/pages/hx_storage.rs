//! Storage page: system and data disks, a scan run only on request, cleanup suggestions folded by
//! category, the directory explorer and the largest files

use std::cell::{Cell, RefCell};
use std::collections::HashSet;
use std::path::PathBuf;
use std::rc::{Rc, Weak};
use std::sync::Arc;
use std::time::Duration;

use adw::prelude::*;
use gtk::glib;

use crate::hx::storage;
use crate::hx::storage::mounts;
use crate::hx::storage::scan::{NONE, Scan, Tree};
use crate::hx::storage::suggest::Suggestion;

use super::hx_overview_parts::{card, size, used_of};
use super::hx_storage_parts as parts;
use crate::ui::widgets::fold::{self, Fold};

const MAX_ROWS: usize = 30;
const TOP_FILES: usize = 50;
const SHOWN_FILES: usize = 20;
const POLL: Duration = Duration::from_millis(300);

#[derive(Default)]
pub(super) struct State {
    pub(super) scan: Option<Scan>,
    pub(super) tree: Option<Arc<Tree>>,
    pub(super) cwd: u32,
    /// Node id per explore row, NONE for rows that do not open a directory
    pub(super) row_ids: Vec<u32>,
    pub(super) suggestions: Vec<Suggestion>,
    pub(super) selected: HashSet<String>,
    /// Categories showing all their suggestions
    pub(super) show_all: HashSet<crate::hx::storage::rules::Category>,
}

pub struct StorageView {
    pub root: adw::ToastOverlay,
    pub(super) fs_system: Fold,
    pub(super) fs_data: Fold,
    pub(super) roots: gtk::DropDown,
    pub(super) root_paths: RefCell<Vec<PathBuf>>,
    pub(super) scan_button: gtk::Button,
    pub(super) status: gtk::Label,
    pub(super) crumbs: gtk::Box,
    pub(super) list: gtk::ListBox,
    pub(super) explore_card: gtk::Box,
    pub(super) files_fold: Fold,
    pub(super) files_list: gtk::ListBox,
    pub(super) clean_box: gtk::Box,
    pub(super) clean_folds: gtk::Box,
    pub(super) selected_label: gtk::Label,
    pub(super) clean_button: gtk::Button,
    pub(super) polling: Cell<bool>,
    /// HX_TOP_STORAGE_DEMO=scan scans when the page opens; =confirm also opens the cleanup dialog
    /// for the first three items, for headless screenshots; it never answers the dialog
    pub(super) demo: Option<String>,
    pub(super) state: RefCell<State>,
}

impl StorageView {
    pub fn new() -> Rc<Self> {
        let fs_system = Fold::new("storage/fs-system", "系统", true);
        let fs_data = Fold::new("storage/fs-data", "数据盘", true);
        fs_data.root.set_visible(false);

        let controls = gtk::Box::new(gtk::Orientation::Horizontal, 8);
        controls.add_css_class("card");
        controls.add_css_class("hx-toolbar");
        let roots = gtk::DropDown::from_strings(&[]);
        roots.set_tooltip_text(Some("扫描哪里"));
        let scan_button = gtk::Button::with_label("扫描");
        scan_button.add_css_class("suggested-action");
        let status = parts::label("未扫描", &["hx-meta"]);
        status.set_hexpand(true);
        status.set_ellipsize(gtk::pango::EllipsizeMode::End);
        controls.append(&roots);
        controls.append(&scan_button);
        controls.append(&status);

        let clean_head = gtk::Box::new(gtk::Orientation::Horizontal, 8);
        let clean_title = fold::section_label("可清理");
        clean_title.set_hexpand(true);
        let selected_label = parts::label("", &["hx-meta"]);
        let clean_button = gtk::Button::with_label("清理所选…");
        clean_button.set_sensitive(false);
        clean_button.set_valign(gtk::Align::Center);
        clean_head.append(&clean_title);
        clean_head.append(&selected_label);
        clean_head.append(&clean_button);
        let clean_folds = gtk::Box::new(gtk::Orientation::Vertical, 12);
        let clean_box = gtk::Box::new(gtk::Orientation::Vertical, 8);
        clean_box.append(&clean_head);
        clean_box.append(&clean_folds);
        clean_box.set_visible(false);

        let (explore_card, explore_body, _) = card("目录");
        let crumbs = gtk::Box::new(gtk::Orientation::Horizontal, 0);
        let list = fold::list();
        explore_body.append(&crumbs);
        explore_body.append(&list);
        explore_card.set_visible(false);

        let files_fold = Fold::new("storage/files", "最大的文件", false);
        let files_list = fold::list();
        files_fold.set_child(&files_list);
        files_fold.root.set_visible(false);

        let content = gtk::Box::new(gtk::Orientation::Vertical, 12);
        content.add_css_class("hx-page-content");
        content.append(&fold::section_label("磁盘"));
        content.append(&fs_system.root);
        content.append(&fs_data.root);
        content.append(&fold::section_label("占用"));
        content.append(&controls);
        content.append(&clean_box);
        content.append(&explore_card);
        content.append(&files_fold.root);
        let clamp = adw::Clamp::builder()
            .maximum_size(1240)
            .tightening_threshold(990)
            .child(&content)
            .build();
        let scroller = gtk::ScrolledWindow::builder()
            .hscrollbar_policy(gtk::PolicyType::Never)
            .vexpand(true)
            .child(&clamp)
            .build();
        let root = adw::ToastOverlay::new();
        root.set_child(Some(&scroller));

        let view = Rc::new(StorageView {
            root,
            fs_system,
            fs_data,
            roots,
            root_paths: RefCell::default(),
            scan_button,
            status,
            crumbs,
            list,
            explore_card,
            files_fold,
            files_list,
            clean_box,
            clean_folds,
            selected_label,
            clean_button,
            polling: Cell::new(false),
            demo: std::env::var("HX_TOP_STORAGE_DEMO").ok(),
            state: RefCell::default(),
        });
        // home is always the first choice, before the mounts are read
        view.set_roots(&[]);
        view.connect();
        view
    }

    fn connect(self: &Rc<Self>) {
        let weak = Rc::downgrade(self);
        let with = move |f: fn(&Rc<StorageView>)| {
            let weak: Weak<StorageView> = weak.clone();
            move || {
                if let Some(v) = weak.upgrade() {
                    f(&v);
                }
            }
        };
        let on_map = with(|v| {
            v.refresh_filesystems();
            let idle = v.state.borrow().tree.is_none() && v.state.borrow().scan.is_none();
            if v.demo.is_some() && idle {
                v.start_scan();
            }
        });
        self.root.connect_map(move |_| on_map());
        // leaving the page stops a running scan and frees the result, so a closed page costs nothing
        let on_unmap = with(|v| {
            v.stop_scan(true);
            v.release();
        });
        self.root.connect_unmap(move |_| on_unmap());
        let on_scan = with(|v| {
            if v.state.borrow().scan.is_some() {
                v.stop_scan(false);
            } else {
                v.start_scan();
            }
        });
        self.scan_button.connect_clicked(move |_| on_scan());
        let on_clean = with(|v| v.confirm_clean());
        self.clean_button.connect_clicked(move |_| on_clean());
        let weak = Rc::downgrade(self);
        self.list.connect_row_activated(move |_, row| {
            if let Some(v) = weak.upgrade() {
                let id = v.state.borrow().row_ids.get(row.index() as usize).copied();
                if let Some(id) = id.filter(|i| *i != NONE) {
                    v.open_dir(id);
                }
            }
        });
    }

    pub(super) fn toast(&self, text: &str) {
        self.root.add_toast(adw::Toast::new(text));
    }

    pub(super) fn refresh_filesystems(self: &Rc<Self>) {
        let weak = Rc::downgrade(self);
        glib::spawn_future_local(async move {
            let list = gtk::gio::spawn_blocking(mounts::list)
                .await
                .unwrap_or_default();
            let Some(v) = weak.upgrade() else { return };
            let (system, data): (Vec<_>, Vec<_>) = list.iter().partition(|f| f.is_system());
            for (fold, part) in [(&v.fs_system, system), (&v.fs_data, data)] {
                let rows = fold::list();
                for f in &part {
                    rows.append(&parts::fs_row(f));
                }
                fold.set_child(&rows);
                fold.set_count(part.len());
                let (used, total) = part
                    .iter()
                    .fold((0, 0), |(u, t), f| (u + f.used, t + f.total));
                fold.set_total(&used_of(used, total));
                fold.root.set_visible(!part.is_empty());
                let full = part.iter().any(|f| f.is_full());
                if full {
                    fold.root.add_css_class("hx-alert");
                } else {
                    fold.root.remove_css_class("hx-alert");
                }
            }
            if v.state.borrow().scan.is_none() {
                v.set_roots(&list);
            }
        });
    }

    fn set_roots(&self, list: &[mounts::Filesystem]) {
        let mut paths: Vec<PathBuf> = storage::home().into_iter().collect();
        let mut names: Vec<String> = paths.iter().map(|_| "主目录".to_string()).collect();
        for f in list {
            paths.push(PathBuf::from(&f.mount));
            names.push(f.mount.clone());
        }
        if *self.root_paths.borrow() == paths {
            return;
        }
        let names: Vec<&str> = names.iter().map(String::as_str).collect();
        self.roots.set_model(Some(&gtk::StringList::new(&names)));
        *self.root_paths.borrow_mut() = paths;
    }

    fn start_scan(self: &Rc<Self>) {
        let Some(path) = self
            .root_paths
            .borrow()
            .get(self.roots.selected() as usize)
            .cloned()
        else {
            return;
        };
        match Scan::start(&path, TOP_FILES) {
            Ok(scan) => self.state.borrow_mut().scan = Some(scan),
            Err(e) => {
                self.toast(&format!("扫描不了 {}: {e}", path.display()));
                return;
            }
        }
        self.scan_button.set_label("停止");
        self.scan_button.remove_css_class("suggested-action");
        self.roots.set_sensitive(false);
        self.status.set_text("扫描中…");
        self.explore_card.set_visible(true);
        self.list.remove_all();
        self.state.borrow_mut().row_ids.clear();
        self.poll();
    }

    fn stop_scan(&self, left_page: bool) {
        let Some(scan) = self.state.borrow_mut().scan.take() else {
            return;
        };
        scan.cancel();
        // the threads notice within one directory; the partial tree is dropped
        drop(scan);
        self.reset_button();
        self.status.set_text(if left_page {
            "离开时停了扫描"
        } else {
            "已停止"
        });
    }

    /// Drops the scan tree; the cleanup list keeps its paths and stays usable
    fn release(&self) {
        if self.state.borrow_mut().tree.take().is_none() {
            return;
        }
        self.state.borrow_mut().row_ids.clear();
        self.list.remove_all();
        self.files_list.remove_all();
        self.explore_card.set_visible(false);
        self.files_fold.root.set_visible(false);
        // SAFETY: malloc_trim only hands free heap pages back to the kernel
        unsafe { libc::malloc_trim(0) };
        self.status.set_text("已释放上次的结果; 再扫一次只要几秒");
    }

    fn reset_button(&self) {
        self.scan_button.set_label("重新扫描");
        self.scan_button.add_css_class("suggested-action");
        self.roots.set_sensitive(true);
    }

    fn poll(self: &Rc<Self>) {
        if self.polling.replace(true) {
            return;
        }
        let weak = Rc::downgrade(self);
        glib::timeout_add_local(POLL, move || {
            let Some(v) = weak.upgrade() else {
                return glib::ControlFlow::Break;
            };
            let finished = match &v.state.borrow().scan {
                None => None,
                Some(s) if s.is_finished() => Some(true),
                Some(s) => {
                    v.show_progress(s.progress());
                    Some(false)
                }
            };
            match finished {
                Some(false) => glib::ControlFlow::Continue,
                Some(true) => {
                    v.polling.set(false);
                    let scan = v.state.borrow_mut().scan.take();
                    if let Some(tree) = scan.and_then(Scan::join) {
                        v.finished(tree);
                    }
                    glib::ControlFlow::Break
                }
                None => {
                    v.polling.set(false);
                    glib::ControlFlow::Break
                }
            }
        });
    }

    fn show_progress(&self, p: crate::hx::storage::scan::Progress) {
        self.status.set_text(&format!(
            "扫描中 · {} · {} 个文件 · {:.0} 秒",
            size(p.bytes),
            parts::count(p.files),
            p.elapsed_ms as f64 / 1000.0
        ));
        let mut top = p.top;
        top.sort_by_key(|t| std::cmp::Reverse(t.1));
        let biggest = top.first().map_or(1, |t| t.1.max(1));
        let root = self
            .root_paths
            .borrow()
            .get(self.roots.selected() as usize)
            .cloned()
            .unwrap_or_default();
        self.list.remove_all();
        for (name, bytes) in top.iter().take(30) {
            let path = root.join(name);
            self.list.append(&parts::entry_row(
                "folder-symbolic",
                name,
                "",
                *bytes,
                *bytes as f64 / biggest as f64,
                &path,
                &path,
            ));
        }
    }

    fn finished(self: &Rc<Self>, tree: Tree) {
        let s = &tree.stats;
        let mut text = format!(
            "{} · {} 个文件 · {:.1} 秒",
            size(s.bytes),
            parts::count(s.files),
            s.elapsed_ms as f64 / 1000.0
        );
        if s.errors > 0 {
            text.push_str(&format!(" · {} 处无权限", s.errors));
        }
        if s.other_fs > 0 {
            text.push_str(&format!(" · 跳过 {} 个挂载点", s.other_fs));
        }
        self.status.set_text(&text);
        self.reset_button();
        let tree = Arc::new(tree);
        {
            let mut st = self.state.borrow_mut();
            st.tree = Some(tree.clone());
            st.cwd = 0;
        }
        self.render_dir();
        let any = parts::fill_files(&self.files_list, &tree, SHOWN_FILES);
        self.files_fold
            .set_count(tree.top_files.len().min(SHOWN_FILES));
        self.files_fold.root.set_visible(any);
        self.load_suggestions(tree);
    }

    fn open_dir(self: &Rc<Self>, id: u32) {
        self.state.borrow_mut().cwd = id;
        self.render_dir();
    }

    fn render_crumbs(self: &Rc<Self>, tree: &Tree, cwd: u32) {
        while let Some(c) = self.crumbs.first_child() {
            self.crumbs.remove(&c);
        }
        let chain = tree.ancestry(cwd);
        let shown: Vec<u32> = if chain.len() > 5 {
            let mut v = vec![chain[0], NONE];
            v.extend(&chain[chain.len() - 3..]);
            v
        } else {
            chain
        };
        for (i, id) in shown.iter().enumerate() {
            if i > 0 {
                self.crumbs.append(&parts::label("/", &["hx-meta"]));
            }
            if *id == NONE {
                self.crumbs.append(&parts::label("…", &["hx-meta"]));
                continue;
            }
            let text = if *id == 0 {
                tree.root.to_string_lossy().into_owned()
            } else {
                tree.name(*id)
            };
            let b = parts::breadcrumb(&text, *id == cwd);
            let (weak, id) = (Rc::downgrade(self), *id);
            b.connect_clicked(move |_| {
                if let Some(v) = weak.upgrade() {
                    v.open_dir(id);
                }
            });
            self.crumbs.append(&b);
        }
    }

    fn render_dir(self: &Rc<Self>) {
        let (tree, cwd) = {
            let st = self.state.borrow();
            match &st.tree {
                Some(t) => (t.clone(), st.cwd),
                None => return,
            }
        };
        self.render_crumbs(&tree, cwd);
        self.list.remove_all();
        let node = tree.node(cwd);
        let total = node.total.max(1) as f64;
        let mut ids = Vec::new();
        if node.unreadable {
            self.list
                .append(&parts::note_row("没有权限读, 大小没算进来"));
            ids.push(NONE);
        }
        let children: Vec<u32> = tree.children(cwd).collect();
        for c in children.iter().take(MAX_ROWS) {
            let n = tree.node(*c);
            let path = tree.path(*c);
            let meta = if n.unreadable {
                "无权限".to_string()
            } else {
                format!("{} 个文件", parts::count(n.all_files))
            };
            self.list.append(&parts::entry_row(
                "folder-symbolic",
                &tree.name(*c),
                &meta,
                n.total,
                n.total as f64 / total,
                &path,
                &path,
            ));
            ids.push(*c);
        }
        if node.files > 0 {
            let path = tree.path(cwd);
            self.list.append(&parts::entry_row(
                "text-x-generic-symbolic",
                "这一层的文件",
                &format!("{} 个", parts::count(node.files)),
                node.own,
                node.own as f64 / total,
                &path,
                &path,
            ));
            ids.push(NONE);
        }
        if children.len() > MAX_ROWS {
            let rest: u64 = children[MAX_ROWS..]
                .iter()
                .map(|c| tree.node(*c).total)
                .sum();
            self.list.append(&parts::note_row(&format!(
                "还有 {} 个更小的目录 · {}",
                children.len() - MAX_ROWS,
                size(rest)
            )));
            ids.push(NONE);
        }
        if ids.is_empty() {
            self.list.append(&parts::note_row("这里是空的"));
            ids.push(NONE);
        }
        self.state.borrow_mut().row_ids = ids;
    }
}
