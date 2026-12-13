//! Window chrome in direction B: the sidebar floats as a card with the app tile, host and system at
//! the top and battery and sampling lines at the foot; each page header carries a large title, the
//! page's own line or switch, and a search pill that searches processes

use adw::prelude::*;
use gtk::glib;

use crate::hx::machine::Machine;
use crate::ui::pages::hx_page::ResHxPage;
use crate::ui::window::MainWindow;
use crate::utils::settings::SETTINGS;

const SIDEBAR_WIDTH: f64 = 262.0;
const FOOT_EVERY: u32 = 60;

/// The first descendant of `root` of type T, depth first
fn find<T: IsA<gtk::Widget>>(root: &gtk::Widget) -> Option<T> {
    if let Some(t) = root.downcast_ref::<T>() {
        return Some(t.clone());
    }
    let mut child = root.first_child();
    while let Some(c) = child {
        if let Some(t) = find::<T>(&c) {
            return Some(t);
        }
        child = c.next_sibling();
    }
    None
}

/// The search pill in a page's header
pub fn search_entry(page: &gtk::Widget) -> Option<gtk::SearchEntry> {
    let header = find::<adw::HeaderBar>(page)?;
    find::<gtk::SearchEntry>(header.upcast_ref())
}

/// The 38 px pink tile, "HX-Top" and "host · system"; pressing it opens the app menu
fn brand(menu: Option<gtk::gio::MenuModel>) -> gtk::MenuButton {
    let b = gtk::Box::new(gtk::Orientation::Horizontal, 12);
    let tile = gtk::Box::new(gtk::Orientation::Horizontal, 0);
    tile.add_css_class("hx-app-tile");
    tile.set_valign(gtk::Align::Center);
    let icon = gtk::Image::from_icon_name("hx-layers-symbolic");
    icon.set_pixel_size(20);
    icon.set_hexpand(true);
    icon.set_halign(gtk::Align::Center);
    tile.append(&icon);
    let names = gtk::Box::new(gtk::Orientation::Vertical, 0);
    names.set_valign(gtk::Align::Center);
    let name = gtk::Label::new(Some("HX-Top"));
    name.set_xalign(0.0);
    name.add_css_class("hx-brand-name");
    let m = Machine::read();
    let sub_text = [m.host, m.os]
        .into_iter()
        .filter(|s| !s.is_empty())
        .collect::<Vec<_>>()
        .join(" · ");
    let sub = gtk::Label::new(Some(&sub_text));
    sub.set_xalign(0.0);
    sub.set_ellipsize(gtk::pango::EllipsizeMode::End);
    sub.add_css_class("hx-brand-sub");
    names.append(&name);
    names.append(&sub);
    b.append(&tile);
    b.append(&names);
    let button = gtk::MenuButton::new();
    button.set_child(Some(&b));
    button.add_css_class("flat");
    button.add_css_class("hx-brand");
    button.set_hexpand(true);
    button.set_menu_model(menu.as_ref());
    button.set_tooltip_text(Some("菜单"));
    button
}

/// "80% · 接电" from the first battery, or None without one
fn battery() -> Option<String> {
    let dir = std::fs::read_dir("/sys/class/power_supply").ok()?;
    let bat = dir.flatten().map(|e| e.path()).find(|p| {
        p.file_name()
            .is_some_and(|n| n.to_string_lossy().starts_with("BAT"))
    })?;
    let read = |f: &str| std::fs::read_to_string(bat.join(f)).unwrap_or_default();
    let cap = read("capacity");
    let cap = cap.trim();
    if cap.is_empty() {
        return None;
    }
    let power = if read("status").trim() == "Discharging" {
        "用电池"
    } else {
        "接电"
    };
    Some(format!("{cap}% · {power}"))
}

fn sampling() -> String {
    let every = SETTINGS.refresh_speed().ui_refresh_interval();
    let base = if (every - 1.0).abs() < f32::EPSILON {
        "每秒".to_string()
    } else {
        format!("每 {every} 秒")
    };
    format!("{base} · 后台降频")
}

fn foot_line(grid: &gtk::Grid, row: i32, key: &str) -> gtk::Label {
    let k = gtk::Label::new(Some(key));
    k.set_xalign(0.0);
    k.set_hexpand(true);
    let v = gtk::Label::new(None);
    v.set_xalign(1.0);
    v.add_css_class("hx-foot-value");
    grid.attach(&k, 0, row, 1, 1);
    grid.attach(&v, 1, row, 1, 1);
    v
}

fn foot() -> gtk::Grid {
    let grid = gtk::Grid::new();
    grid.set_row_spacing(6);
    grid.add_css_class("hx-sidebar-foot");
    let bat = foot_line(&grid, 0, "电池");
    let bat_key = grid.child_at(0, 0);
    let samp = foot_line(&grid, 1, "采集");
    let update = move || {
        let b = battery();
        bat.set_visible(b.is_some());
        if let Some(k) = &bat_key {
            k.set_visible(b.is_some());
        }
        bat.set_text(&b.unwrap_or_default());
        samp.set_text(&sampling());
    };
    update();
    glib::timeout_add_seconds_local(FOOT_EVERY, move || {
        update();
        glib::ControlFlow::Continue
    });
    grid
}

/// Moves a page's centered title to a large label at the start of its header, adds the page's
/// extra widget and the search pill; done once per page
fn retitle(window: &glib::WeakRef<MainWindow>, page: &gtk::Widget) {
    if page.has_css_class("hx-titled") {
        return;
    }
    let Some(header) = find::<adw::HeaderBar>(page) else {
        return;
    };
    page.add_css_class("hx-titled");
    header.add_css_class("hx-page-head");
    let Some(title) = header.title_widget().and_downcast::<adw::WindowTitle>() else {
        return;
    };
    let label = gtk::Label::new(None);
    label.add_css_class("hx-page-title");
    title
        .bind_property("title", &label, "label")
        .sync_create()
        .build();
    header.set_show_title(false);
    let head = gtk::Box::new(gtk::Orientation::Horizontal, 14);
    head.add_css_class("hx-head");
    head.set_valign(gtk::Align::Center);
    head.append(&label);
    let content = page
        .downcast_ref::<adw::ToolbarView>()
        .and_then(adw::ToolbarView::content);
    if let Some(extra) = content
        .as_ref()
        .and_then(|c| c.downcast_ref::<ResHxPage>())
        .and_then(ResHxPage::header_extra)
    {
        extra.set_valign(gtk::Align::Center);
        head.append(&extra);
    }
    header.pack_start(&head);

    let tab = content
        .map(|c| c.property::<glib::GString>("tab_id").to_string())
        .unwrap_or_default();
    // the upstream tables keep their own search bars
    if tab == crate::ui::pages::applications::TAB_ID || tab == crate::ui::pages::processes::TAB_ID {
        return;
    }
    let entry = gtk::SearchEntry::new();
    entry.set_placeholder_text(Some("搜索进程, 端口, 项目"));
    entry.add_css_class("hx-search");
    entry.set_valign(gtk::Align::Center);
    let window = window.clone();
    entry.connect_search_changed(move |e| {
        let Some(w) = window.upgrade() else { return };
        let text = e.text().to_string();
        crate::ui::hx_driver::route_search(&w, &tab, &text);
        if tab != crate::ui::pages::hx_page::HxPageKind::Processes.tab_id() && !text.is_empty() {
            e.set_text("");
        }
    });
    header.pack_end(&entry);
}

pub fn install(window: &MainWindow) {
    let weak = window.downgrade();
    let Some(split) = window
        .content()
        .and_then(|c| find::<adw::OverlaySplitView>(&c))
    else {
        return;
    };
    split.set_min_sidebar_width(SIDEBAR_WIDTH);
    split.set_max_sidebar_width(SIDEBAR_WIDTH);
    if let Some(sidebar) = split.sidebar().and_downcast::<adw::ToolbarView>() {
        sidebar.add_css_class("hx-sidebar-card");
        sidebar.add_bottom_bar(&foot());
        if let Some(header) = find::<adw::HeaderBar>(sidebar.upcast_ref()) {
            let old = find::<gtk::MenuButton>(header.upcast_ref());
            let menu = old.as_ref().and_then(gtk::MenuButton::menu_model);
            if let Some(old) = old {
                old.set_visible(false);
            }
            header.set_show_title(false);
            header.set_show_end_title_buttons(false);
            header.set_show_start_title_buttons(false);
            header.pack_start(&brand(menu));
        }
    }
    if let Some(stack) = split.content().and_downcast::<gtk::Stack>() {
        let pages = stack.pages();
        for i in 0..pages.n_items() {
            if let Some(p) = pages.item(i).and_downcast::<gtk::StackPage>() {
                retitle(&weak, &p.child());
            }
        }
        pages.connect_items_changed(move |pages, pos, _, added| {
            for i in pos..pos + added {
                if let Some(p) = pages.item(i).and_downcast::<gtk::StackPage>() {
                    // pages added later (drives, network) get their header set up after this
                    let child = p.child();
                    let weak = weak.clone();
                    glib::idle_add_local_once(move || retitle(&weak, &child));
                }
            }
        });
    }
}
