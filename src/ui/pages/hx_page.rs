//! Sidebar page hosting the Overview, Problems, Origins or Storage view

use std::cell::{Cell, RefCell};
use std::collections::{HashMap, HashSet};
use std::rc::Rc;
use std::time::{Duration, Instant};

use adw::{prelude::*, subclass::prelude::*};
use gtk::gio::ThemedIcon;
use gtk::glib;

use crate::hx::kill::{self, Target};

use super::hx_overview::Overview;
use super::hx_procs::ProcsView;
use super::hx_render::HxData;
use super::hx_storage::StorageView;

/// Widest the Problems and Origins lists grow
const LIST_MAX_WIDTH: i32 = 1240;

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub enum HxPageKind {
    #[default]
    Overview,
    Problems,
    Origins,
    Processes,
    Storage,
}

impl HxPageKind {
    pub fn tab_id(self) -> &'static str {
        match self {
            HxPageKind::Overview => "overview",
            HxPageKind::Problems => "problems",
            HxPageKind::Origins => "origins",
            HxPageKind::Processes => "processes",
            HxPageKind::Storage => "storage",
        }
    }

    pub fn title(self) -> &'static str {
        match self {
            HxPageKind::Overview => "总览",
            HxPageKind::Problems => "问题清单",
            HxPageKind::Origins => "来源",
            HxPageKind::Processes => "进程",
            HxPageKind::Storage => "存储",
        }
    }

    fn icon(self) -> &'static [&'static str] {
        match self {
            HxPageKind::Overview => &["view-grid-symbolic", "view-app-grid-symbolic"],
            HxPageKind::Problems => &["info-symbolic", "dialog-information-symbolic"],
            HxPageKind::Origins => &["vcs-branch-symbolic", "system-processes-symbolic"],
            HxPageKind::Processes => &["view-list-symbolic", "view-list-details-symbolic"],
            HxPageKind::Storage => &["drive-harddisk-symbolic", "hdd-symbolic"],
        }
    }

    fn ord(self) -> u32 {
        match self {
            HxPageKind::Overview => super::OVERVIEW_PRIMARY_ORD,
            HxPageKind::Problems => super::PROBLEMS_PRIMARY_ORD,
            HxPageKind::Origins => super::ORIGINS_PRIMARY_ORD,
            HxPageKind::Processes => super::HX_PROCESSES_PRIMARY_ORD,
            HxPageKind::Storage => super::STORAGE_PRIMARY_ORD,
        }
    }
}

mod imp {
    use super::*;

    use gtk::{
        gio::Icon,
        glib::{ParamSpec, Properties, Value},
    };

    #[derive(Properties)]
    #[properties(wrapper_type = super::ResHxPage)]
    pub struct ResHxPage {
        pub kind: Cell<HxPageKind>,
        pub toast_overlay: adw::ToastOverlay,
        pub stack: gtk::Stack,
        pub scroller: gtk::ScrolledWindow,
        pub content: gtk::Box,
        pub empty: adw::StatusPage,
        pub groups: RefCell<Vec<gtk::Widget>>,
        /// Item keys of the last build; while they match, rows are updated in place
        pub layout: RefCell<String>,
        /// Top-level rows by item key
        pub rows: RefCell<HashMap<String, gtk::Widget>>,
        pub built_at: Cell<Option<Instant>>,
        pub latest: RefCell<Option<Rc<HxData>>>,
        pub overview: RefCell<Option<Rc<Overview>>>,
        pub storage: RefCell<Option<Rc<StorageView>>>,
        pub procs: RefCell<Option<Rc<ProcsView>>>,
        pub expanded: RefCell<HashSet<String>>,
        /// Member rows of expanded origin groups
        pub members: RefCell<HashMap<String, Vec<adw::ActionRow>>>,

        #[property(get)]
        uses_progress_bar: Cell<bool>,
        #[property(get)]
        pub icon: RefCell<Icon>,
        #[property(get, set)]
        usage: Cell<f64>,
        #[property(get = Self::tab_name, type = glib::GString)]
        tab_name: Cell<glib::GString>,
        #[property(get = Self::tab_detail_string, set = Self::set_tab_detail_string, type = glib::GString)]
        tab_detail_string: Cell<glib::GString>,
        #[property(get = Self::tab_usage_string, set = Self::set_tab_usage_string, type = glib::GString)]
        tab_usage_string: Cell<glib::GString>,
        #[property(get = Self::tab_id, type = glib::GString)]
        tab_id: Cell<glib::GString>,
        #[property(get)]
        graph_locked_max_y: Cell<bool>,
        #[property(get)]
        pub primary_ord: Cell<u32>,
        #[property(get)]
        secondary_ord: Cell<u32>,
    }

    impl ResHxPage {
        gstring_getter_setter!(tab_name, tab_detail_string, tab_usage_string, tab_id);
    }

    impl Default for ResHxPage {
        fn default() -> Self {
            Self {
                kind: Cell::default(),
                toast_overlay: adw::ToastOverlay::new(),
                stack: gtk::Stack::new(),
                scroller: gtk::ScrolledWindow::new(),
                content: gtk::Box::new(gtk::Orientation::Vertical, 12),
                empty: adw::StatusPage::new(),
                groups: RefCell::default(),
                layout: RefCell::default(),
                rows: RefCell::default(),
                built_at: Cell::default(),
                latest: RefCell::default(),
                overview: RefCell::default(),
                storage: RefCell::default(),
                procs: RefCell::default(),
                expanded: RefCell::default(),
                members: RefCell::default(),
                uses_progress_bar: Cell::new(false),
                icon: RefCell::new(ThemedIcon::new("dialog-warning-symbolic").into()),
                usage: Cell::default(),
                tab_name: Cell::default(),
                tab_detail_string: Cell::default(),
                tab_usage_string: Cell::default(),
                tab_id: Cell::default(),
                graph_locked_max_y: Cell::new(true),
                primary_ord: Cell::default(),
                secondary_ord: Cell::default(),
            }
        }
    }

    #[glib::object_subclass]
    impl ObjectSubclass for ResHxPage {
        const NAME: &'static str = "ResHxPage";
        type Type = super::ResHxPage;
        type ParentType = adw::Bin;
    }

    impl ObjectImpl for ResHxPage {
        fn constructed(&self) {
            self.parent_constructed();
            self.content.add_css_class("hx-page-content");
            let clamp = adw::Clamp::builder()
                .maximum_size(LIST_MAX_WIDTH)
                .tightening_threshold(LIST_MAX_WIDTH * 3 / 4)
                .child(&self.content)
                .build();
            self.scroller.set_hscrollbar_policy(gtk::PolicyType::Never);
            self.scroller.set_child(Some(&clamp));
            self.stack.add_named(&self.scroller, Some("list"));
            self.stack.add_named(&self.empty, Some("empty"));
            self.empty.set_icon_name(Some("emblem-ok-symbolic"));
            self.empty.set_title("正在读取…");
            self.stack.set_visible_child_name("empty");
            self.toast_overlay.set_child(Some(&self.stack));
            self.obj().set_child(Some(&self.toast_overlay));
        }

        fn properties() -> &'static [ParamSpec] {
            Self::derived_properties()
        }

        fn set_property(&self, id: usize, value: &Value, pspec: &ParamSpec) {
            self.derived_set_property(id, value, pspec);
        }

        fn property(&self, id: usize, pspec: &ParamSpec) -> Value {
            self.derived_property(id, pspec)
        }
    }

    impl WidgetImpl for ResHxPage {}
    impl BinImpl for ResHxPage {}
}

glib::wrapper! {
    pub struct ResHxPage(ObjectSubclass<imp::ResHxPage>)
        @extends gtk::Widget, adw::Bin,
        @implements gtk::Buildable, gtk::ConstraintTarget, gtk::Accessible;
}

impl ResHxPage {
    pub fn new(kind: HxPageKind) -> Self {
        let page: Self = glib::Object::new();
        let imp = page.imp();
        imp.kind.set(kind);
        imp.set_tab_id(kind.tab_id());
        imp.set_tab_name(kind.title());
        *imp.icon.borrow_mut() = ThemedIcon::from_names(kind.icon()).into();
        imp.primary_ord.set(kind.ord());
        if kind == HxPageKind::Overview {
            let overview = Overview::new();
            imp.stack.add_named(&overview.root, Some("overview"));
            imp.stack.set_visible_child_name("overview");
            *imp.overview.borrow_mut() = Some(overview);
        } else if kind == HxPageKind::Processes {
            let procs = ProcsView::new();
            imp.stack.add_named(&procs.root, Some("procs"));
            imp.stack.set_visible_child_name("procs");
            *imp.procs.borrow_mut() = Some(procs);
        } else if kind == HxPageKind::Storage {
            let storage = StorageView::new();
            imp.stack.add_named(&storage.root, Some("storage"));
            imp.stack.set_visible_child_name("storage");
            *imp.storage.borrow_mut() = Some(storage);
        }
        page
    }

    pub fn overview(&self) -> Option<Rc<Overview>> {
        self.imp().overview.borrow().clone()
    }

    pub fn procs(&self) -> Option<Rc<ProcsView>> {
        self.imp().procs.borrow().clone()
    }

    /// What sits right of the title in the page header: the overview's machine line, the
    /// Processes page's grouping switch
    pub fn header_extra(&self) -> Option<gtk::Widget> {
        if let Some(o) = self.overview() {
            return Some(o.meta.clone().upcast());
        }
        self.procs().map(|p| p.seg.clone().upcast())
    }

    pub fn kind(&self) -> HxPageKind {
        self.imp().kind.get()
    }

    /// A changed item set or order rebuilds the rows at most this often, so the list does not
    /// jump around while short-lived processes come and go
    const REBUILD_EVERY: Duration = Duration::from_secs(15);

    pub fn needs_rebuild(&self, layout: &str) -> bool {
        let imp = self.imp();
        let current = imp.layout.borrow();
        *current != layout
            && (current.is_empty()
                || imp
                    .built_at
                    .get()
                    .is_none_or(|t| t.elapsed() >= Self::REBUILD_EVERY))
    }

    pub fn row(&self, key: &str) -> Option<gtk::Widget> {
        self.imp().rows.borrow().get(key).cloned()
    }

    pub fn set_latest(&self, data: Rc<HxData>) {
        *self.imp().latest.borrow_mut() = Some(data);
    }

    pub fn latest(&self) -> Option<Rc<HxData>> {
        self.imp().latest.borrow().clone()
    }

    /// Replace every group with freshly built ones
    pub fn replace_groups(
        &self,
        layout: String,
        groups: Vec<gtk::Widget>,
        rows: HashMap<String, gtk::Widget>,
    ) {
        let imp = self.imp();
        *imp.layout.borrow_mut() = layout;
        *imp.rows.borrow_mut() = rows;
        imp.built_at.set(Some(Instant::now()));
        imp.members.borrow_mut().clear();
        for g in imp.groups.borrow_mut().drain(..) {
            imp.content.remove(&g);
        }
        if groups.is_empty() {
            imp.empty.set_title(match self.kind() {
                HxPageKind::Origins => "没有读到进程",
                _ => "没有问题",
            });
            imp.stack.set_visible_child_name("empty");
        } else {
            for g in &groups {
                imp.content.append(g);
            }
            imp.stack.set_visible_child_name("list");
        }
        *imp.groups.borrow_mut() = groups;
    }

    pub fn set_members(&self, id: &str, rows: Vec<adw::ActionRow>) {
        self.imp().members.borrow_mut().insert(id.to_string(), rows);
    }

    pub fn clear_members(&self, row: &adw::ExpanderRow, id: &str) {
        if let Some(old) = self.imp().members.borrow_mut().remove(id) {
            for m in old {
                row.remove(&m);
            }
        }
    }

    pub fn set_usage_text(&self, text: &str) {
        self.set_tab_usage_string(text);
    }

    pub fn toast(&self, text: &str) {
        self.imp().toast_overlay.add_toast(adw::Toast::new(text));
    }

    /// Confirm, then end the targets off the main thread and report in a toast
    pub fn confirm_end(&self, heading: &str, body: &str, targets: Vec<Target>) {
        let dialog = adw::AlertDialog::builder()
            .heading(heading)
            .body(body)
            .build();
        dialog.add_response("cancel", "取消");
        dialog.add_response("end", "结束");
        dialog.set_response_appearance("end", adw::ResponseAppearance::Destructive);
        dialog.set_default_response(Some("cancel"));
        dialog.set_close_response("cancel");
        let page = self.downgrade();
        dialog.connect_response(None, move |_, response| {
            if response != "end" {
                return;
            }
            let targets = targets.clone();
            let page = page.clone();
            glib::spawn_future_local(async move {
                let report = gtk::gio::spawn_blocking(move || {
                    kill::end(&targets, std::time::Duration::from_secs(5))
                })
                .await
                .unwrap_or_default();
                let Some(page) = page.upgrade() else {
                    return;
                };
                let done = report.ended.len() + report.killed.len() + report.gone.len();
                let text = if report.ok() {
                    format!("已结束 {done} 个进程")
                } else {
                    let (pid, why) = &report.failed[0];
                    format!(
                        "结束了 {done} 个, {} 个没能结束 (pid {pid}: {why})",
                        report.failed.len()
                    )
                };
                page.toast(&text);
                page.imp().layout.borrow_mut().clear();
            });
        });
        dialog.present(Some(self));
    }

    pub fn set_expanded(&self, id: &str, expanded: bool) {
        let mut set = self.imp().expanded.borrow_mut();
        if expanded {
            set.insert(id.to_string());
        } else {
            set.remove(id);
        }
    }

    pub fn is_expanded(&self, id: &str) -> bool {
        self.imp().expanded.borrow().contains(id)
    }
}
