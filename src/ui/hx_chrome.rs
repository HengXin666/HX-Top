//! Window chrome after the WeChat IME settings window: the app name and host at the top of the
//! sidebar, and each page's title large at the left of its header instead of centered

use adw::prelude::*;
use gtk::glib;

use crate::ui::window::MainWindow;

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

fn brand() -> gtk::Box {
    // the window's own icon sits left of this when the decoration layout asks for it
    let b = gtk::Box::new(gtk::Orientation::Horizontal, 10);
    b.add_css_class("hx-brand");
    let names = gtk::Box::new(gtk::Orientation::Vertical, 0);
    names.set_valign(gtk::Align::Center);
    let name = gtk::Label::new(Some("HX-Top"));
    name.set_xalign(0.0);
    name.add_css_class("hx-brand-name");
    let host = std::fs::read_to_string("/proc/sys/kernel/hostname").unwrap_or_default();
    let sub = gtk::Label::new(Some(host.trim()));
    sub.set_xalign(0.0);
    sub.set_ellipsize(gtk::pango::EllipsizeMode::End);
    sub.add_css_class("hx-brand-sub");
    sub.set_visible(!host.trim().is_empty());
    names.append(&name);
    names.append(&sub);
    b.append(&names);
    b
}

/// Moves a page's centered title to a large label at the start of its header; done once per page
fn retitle(page: &gtk::Widget) {
    if page.has_css_class("hx-titled") {
        return;
    }
    let Some(header) = find::<adw::HeaderBar>(page) else {
        return;
    };
    page.add_css_class("hx-titled");
    let Some(title) = header.title_widget().and_downcast::<adw::WindowTitle>() else {
        return;
    };
    let label = gtk::Label::new(None);
    label.add_css_class("hx-page-title");
    label.set_ellipsize(gtk::pango::EllipsizeMode::End);
    title
        .bind_property("title", &label, "label")
        .sync_create()
        .build();
    header.set_show_title(false);
    header.pack_start(&label);
}

pub fn install(window: &MainWindow) {
    if let Some(split) = window
        .content()
        .and_then(|c| find::<adw::OverlaySplitView>(&c))
    {
        if let Some(header) = split.sidebar().and_then(|s| find::<adw::HeaderBar>(&s)) {
            header.set_show_title(false);
            header.pack_start(&brand());
            header.add_css_class("hx-sidebar-head");
        }
        if let Some(stack) = split.content().and_downcast::<gtk::Stack>() {
            let pages = stack.pages();
            for i in 0..pages.n_items() {
                if let Some(p) = pages.item(i).and_downcast::<gtk::StackPage>() {
                    retitle(&p.child());
                }
            }
            pages.connect_items_changed(|pages, pos, _, added| {
                for i in pos..pos + added {
                    if let Some(p) = pages.item(i).and_downcast::<gtk::StackPage>() {
                        // pages added later (drives, network) get their header set up after this
                        let child = p.child();
                        glib::idle_add_local_once(move || retitle(&child));
                    }
                }
            });
        }
    }
}
