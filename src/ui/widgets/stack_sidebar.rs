use std::rc::Rc;

use adw::{prelude::*, subclass::prelude::*};
use gtk::{
    Ordering,
    glib::{self, GString, clone},
};
use log::trace;
use std::collections::HashMap;

use crate::utils::settings::SETTINGS;

use super::stack_sidebar_item::ResStackSidebarItem;
use crate::ui::device_groups;

mod imp {
    use std::{
        cell::{Cell, RefCell},
        collections::HashMap,
        rc::Rc,
    };

    use super::*;

    use gtk::{CompositeTemplate, SingleSelection, gio};

    #[derive(CompositeTemplate)]
    #[template(resource = "/com/hengxin666/HXTop/ui/widgets/stack_sidebar.ui")]
    pub struct ResStackSidebar {
        #[template_child]
        pub list_box: TemplateChild<gtk::ListBox>,

        pub stack: RefCell<Rc<gtk::Stack>>,
        pub pages: RefCell<Rc<gtk::SelectionModel>>,

        pub rows: RefCell<HashMap<gtk::ListBoxRow, gtk::StackPage>>,
        pub items: RefCell<HashMap<String, ResStackSidebarItem>>,
        /// Last value and meta line per tab id, kept across repopulation
        pub infos: RefCell<HashMap<String, (String, String)>>,
        /// The device page each kind's sidebar line opens
        pub current: RefCell<HashMap<&'static str, gtk::Widget>>,

        pub populating: Cell<bool>,
    }

    impl Default for ResStackSidebar {
        fn default() -> Self {
            Self {
                list_box: Default::default(),
                stack: Default::default(),
                pages: RefCell::new(Rc::new(SingleSelection::new(None::<gio::ListStore>).into())),
                rows: Default::default(),
                items: Default::default(),
                infos: Default::default(),
                current: Default::default(),
                populating: Default::default(),
            }
        }
    }

    #[glib::object_subclass]
    impl ObjectSubclass for ResStackSidebar {
        const NAME: &'static str = "ResStackSidebar";
        type Type = super::ResStackSidebar;
        type ParentType = adw::Bin;

        fn class_init(klass: &mut Self::Class) {
            Self::bind_template(klass);
        }

        // You must call `Widget`'s `init_template()` within `instance_init()`.
        fn instance_init(obj: &glib::subclass::InitializingObject<Self>) {
            obj.init_template();
        }
    }

    impl ObjectImpl for ResStackSidebar {
        fn constructed(&self) {
            self.parent_constructed();
        }
    }

    impl WidgetImpl for ResStackSidebar {}

    impl BinImpl for ResStackSidebar {}
}

glib::wrapper! {
    pub struct ResStackSidebar(ObjectSubclass<imp::ResStackSidebar>)
        @extends gtk::Widget, adw::Bin, adw::PreferencesRow,
        @implements gtk::Buildable, gtk::ConstraintTarget, gtk::Accessible;
}

impl Default for ResStackSidebar {
    fn default() -> Self {
        Self::new()
    }
}

impl ResStackSidebar {
    pub fn new() -> Self {
        trace!("Creating ResStackSidebar GObject…");

        glib::Object::new::<Self>()
    }

    /// Live text for one tile; unchanged text costs a map lookup
    pub fn set_info(&self, tab_id: &str, value: String, meta: String) {
        // the sidebar shows names only; the one number it carries is the problem count
        if tab_id != "problems" {
            return;
        }
        let imp = self.imp();
        let mut infos = imp.infos.borrow_mut();
        if infos
            .get(tab_id)
            .is_some_and(|(v, m)| *v == value && *m == meta)
        {
            return;
        }
        if let Some(item) = imp.items.borrow().get(tab_id) {
            item.set_info(&value, &meta);
        }
        infos.insert(tab_id.to_string(), (value, meta));
    }

    pub fn stack(&self) -> Rc<gtk::Stack> {
        self.imp().stack.borrow().clone()
    }

    fn clear(&self) -> HashMap<String, Vec<f64>> {
        let imp = self.imp();
        let mut return_map = HashMap::with_capacity(imp.rows.borrow().len());

        for item in imp.rows.borrow().keys() {
            let child = item.child().and_downcast::<ResStackSidebarItem>();

            if let Some(child) = child {
                return_map.insert(child.property("tab_id"), child.graph().data_points());
            }

            imp.list_box.remove(item);
        }

        imp.rows.borrow_mut().clear();
        imp.items.borrow_mut().clear();

        return_map
    }

    fn populate_list(&self, last_data_points: &HashMap<String, Vec<f64>>) {
        let imp = self.imp();
        imp.populating.set(true);

        for page in imp
            .stack
            .borrow()
            .pages()
            .iter::<gtk::StackPage>()
            .flatten()
        {
            let child = page
                .child()
                .downcast::<adw::ToolbarView>()
                .unwrap()
                .content()
                .unwrap();

            let kind = device_groups::kind(&child.property::<String>("tab_id"));
            let sidebar_item = ResStackSidebarItem::new(
                kind.map_or_else(|| child.property("tab_name"), |(_, name)| name.to_string()),
                child.property("icon"),
                child.property("tab_detail_string"),
                child.property("tab_usage_string"),
                child.property("graph_locked_max_y"),
                child.property("tab_id"),
                child.property("primary_ord"),
                child.property("secondary_ord"),
            );

            let tab_id = child.property::<String>("tab_id");
            if let Some((value, meta)) = imp.infos.borrow().get(&tab_id) {
                sidebar_item.set_info(value, meta);
            }
            imp.items.borrow_mut().insert(tab_id, sidebar_item.clone());

            if kind.is_none() {
                child
                    .bind_property("tab_name", &sidebar_item, "name")
                    .sync_create()
                    .build();
            }

            child
                .bind_property("icon", &sidebar_item, "icon")
                .sync_create()
                .build();

            child
                .bind_property("tab_usage_string", &sidebar_item, "subtitle")
                .sync_create()
                .build();

            child
                .bind_property("tab_detail_string", &sidebar_item, "detail")
                .sync_create()
                .build();

            sidebar_item.set_usage_label_visible(false);
            sidebar_item.set_detail_label_visible(false);
            sidebar_item.set_progress_bar_visible(false);
            sidebar_item.graph().set_visible(false);
            if let Some(data) = last_data_points.get(&child.property::<String>("tab_id")) {
                sidebar_item.graph().clear_data_points();
                sidebar_item.graph().push_data_points(data);
            }

            let row = gtk::ListBoxRow::builder()
                .child(&sidebar_item)
                .selectable(true)
                .can_focus(true)
                .can_target(true)
                .build();

            imp.list_box.append(&row);
            // the upstream process table stays reachable by its tab id but is not listed
            row.set_visible(
                child.property::<String>("tab_id") != crate::ui::pages::processes::TAB_ID,
            );

            row.set_focus_on_click(false);

            if let Some(visible_page) = imp.stack.borrow().visible_child() {
                if visible_page == page.child() {
                    imp.list_box.select_row(Some(&row));
                }
            }

            imp.rows.borrow_mut().insert(row, page);
        }

        self.show_one_per_kind();
        imp.populating.set(false);
    }

    /// Hides all but one line per device kind: the shown page's, else the last chosen, else the first
    fn show_one_per_kind(&self) {
        let imp = self.imp();
        let visible = imp.stack.borrow().visible_child();
        let mut shown: HashMap<&'static str, (gtk::ListBoxRow, (u32, u32), u8)> = HashMap::new();
        for (row, page) in imp.rows.borrow().iter() {
            let child = page.child();
            let Some(content) = child
                .downcast_ref::<adw::ToolbarView>()
                .and_then(adw::ToolbarView::content)
            else {
                continue;
            };
            let Some((kind, _)) = device_groups::kind(&content.property::<String>("tab_id")) else {
                continue;
            };
            row.set_visible(false);
            // lower rank wins: 0 shown now, 1 last chosen, 2 by order
            let rank = if visible.as_ref() == Some(&child) {
                0
            } else if imp.current.borrow().get(kind) == Some(&child) {
                1
            } else {
                2
            };
            let ord = (
                content.property::<u32>("primary_ord"),
                content.property::<u32>("secondary_ord"),
            );
            let better = shown
                .get(kind)
                .is_none_or(|(_, o, r)| (rank, ord) < (*r, *o));
            if better {
                shown.insert(kind, (row.clone(), ord, rank));
            }
        }
        for (row, _, _) in shown.values() {
            row.set_visible(true);
        }
    }

    /// Opens a device page and makes its kind's sidebar line point at it
    pub fn show_device(&self, page: &gtk::Widget) {
        let imp = self.imp();
        let Some(content) = page
            .downcast_ref::<adw::ToolbarView>()
            .and_then(adw::ToolbarView::content)
        else {
            return;
        };
        if let Some((kind, _)) = device_groups::kind(&content.property::<String>("tab_id")) {
            imp.current.borrow_mut().insert(kind, page.clone());
        }
        let row = imp
            .rows
            .borrow()
            .iter()
            .find(|(_, p)| p.child() == *page)
            .map(|(r, _)| r.clone());
        imp.stack.borrow().set_visible_child(page);
        self.show_one_per_kind();
        if let Some(row) = row {
            imp.list_box.select_row(Some(&row));
        }
    }

    pub fn set_selected_list_item_by_tab_id<S: AsRef<str>>(&self, id: S) {
        let imp = self.imp();
        let id = id.as_ref();

        let mut found = None;
        for (row, page) in imp.rows.borrow().iter() {
            let child = page
                .child()
                .downcast::<adw::ToolbarView>()
                .unwrap()
                .content()
                .unwrap();

            if child.property::<GString>("tab_id").as_str() == id {
                found = Some((row.clone(), page.child()));
                break;
            }
        }
        if let Some((row, page)) = found {
            if device_groups::kind(id).is_some() {
                self.show_device(&page);
            } else {
                imp.list_box.select_row(Some(&row));
            }
        }
    }

    pub fn set_stack(&self, stack: &gtk::Stack) {
        let imp = self.imp();

        *imp.stack.borrow_mut() = Rc::from(stack.clone());
        *imp.pages.borrow_mut() = Rc::from(stack.clone().pages());

        imp.pages.borrow().connect_items_changed(clone!(
            #[weak(rename_to = this)]
            self,
            move |_, _, _, _| {
                this.populate_list(&this.clear());
            }
        ));

        imp.list_box.set_sort_func(|a, b| {
            let a_item = a.child().and_downcast::<ResStackSidebarItem>();
            let b_item = b.child().and_downcast::<ResStackSidebarItem>();

            if let (Some(a_item), Some(b_item)) = (a_item, b_item) {
                a_item.ord(&b_item)
            } else {
                Ordering::Equal
            }
        });

        imp.list_box.connect_selected_rows_changed(clone!(
            #[weak(rename_to = this)]
            self,
            move |list_box| {
                let imp = this.imp();
                if let Some(selected) = list_box.selected_row() {
                    if !imp.populating.get() {
                        let child = imp.rows.borrow().get(&selected).unwrap().child();

                        imp.stack.borrow().set_visible_child(&child);

                        if let Some(page) = child
                            .downcast_ref::<adw::ToolbarView>()
                            .and_then(adw::ToolbarView::content)
                        {
                            let _ = SETTINGS
                                .set_last_viewed_page(page.property::<GString>("tab-id").as_str());
                        }
                    }
                }
            }
        ));
    }
}
