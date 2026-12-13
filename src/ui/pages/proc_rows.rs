//! Rows of the process tree: group heads, indented members and "more" rows in one list view

use adw::prelude::*;
use gtk::{gio, glib};

use crate::ui::kit::{self, hbox, label};

#[derive(Debug, Clone, PartialEq)]
pub enum Kind {
    Head { open: bool },
    Kid { pid: i32 },
    More,
}

#[derive(Debug, Clone, PartialEq)]
pub struct Row {
    pub key: String,
    pub kind: Kind,
    pub name: String,
    pub hint: String,
    pub count: String,
    pub sub: String,
    pub ports: Vec<u16>,
    pub cols: [String; 4],
    pub sel: bool,
    pub flat: bool,
}

fn row_of(item: &glib::Object) -> Option<std::cell::Ref<'_, Row>> {
    item.downcast_ref::<glib::BoxedAnyObject>()
        .and_then(|b| b.try_borrow::<Row>().ok())
}

pub fn row_at(store: &gio::ListStore, pos: u32) -> Option<Row> {
    let item = store.item(pos)?;
    row_of(&item).map(|r| r.clone())
}

/// Children in a fixed order: chevron, tile slot, name, count, sub, ports, pid, four value columns
fn setup() -> gtk::Box {
    let b = hbox(10, &["prow"]);
    let chev = kit::chevron(14);
    b.append(&chev);
    b.append(&hbox(0, &[]));
    let name = label("", &["nm"]);
    name.set_ellipsize(gtk::pango::EllipsizeMode::End);
    name.set_max_width_chars(28);
    name.set_width_chars(10);
    b.append(&name);
    let count = label("", &["c", "mono"]);
    b.append(&count);
    let sub = kit::elabel("", &["k"]);
    b.append(&sub);
    b.append(&hbox(4, &[]));
    let pid = kit::elabel("", &["pid", "mono"]);
    pid.set_ellipsize(gtk::pango::EllipsizeMode::Middle);
    b.append(&pid);
    for i in 0..4 {
        let c = label("", &["col", "mono"]);
        c.set_xalign(1.0);
        if i == 3 {
            c.add_css_class("w");
        }
        b.append(&c);
    }
    b
}

fn children(b: &gtk::Box) -> Vec<gtk::Widget> {
    let mut out = Vec::with_capacity(11);
    let mut c = b.first_child();
    while let Some(w) = c {
        c = w.next_sibling();
        out.push(w);
    }
    out
}

fn bind(b: &gtk::Box, r: &Row) {
    let ch = children(b);
    let lab = |i: usize| ch[i].clone().downcast::<gtk::Label>().expect("label slot");
    let head = matches!(r.kind, Kind::Head { .. });
    let more = r.kind == Kind::More;
    b.set_css_classes(&["prow"]);
    if head {
        b.add_css_class("head");
    }
    if more {
        b.add_css_class("more");
    }
    if r.sel {
        b.add_css_class("sel");
    }
    if r.flat {
        b.set_margin_start(0);
        b.add_css_class("flatrow");
    }
    let chev = ch[0]
        .clone()
        .downcast::<gtk::DrawingArea>()
        .expect("chevron slot");
    chev.set_visible(head);
    if let Kind::Head { open } = r.kind {
        kit::set_open(&chev, open);
    }
    let slot = ch[1].clone().downcast::<gtk::Box>().expect("tile slot");
    kit::clear(&slot);
    if head {
        slot.append(&kit::tile(&[&r.hint, &r.name], &r.name, 22));
    }
    slot.set_visible(head);
    lab(2).set_label(&r.name);
    lab(3).set_label(&r.count);
    lab(3).set_visible(head);
    lab(4).set_label(&r.sub);
    lab(4).set_visible(head);
    let ports = ch[5].clone().downcast::<gtk::Box>().expect("ports slot");
    kit::clear(&ports);
    for p in r.ports.iter().take(3) {
        ports.append(&kit::tag(&p.to_string(), "mono"));
    }
    ports.set_visible(head && !r.ports.is_empty());
    lab(6).set_label(&r.sub);
    lab(6).set_visible(!head);
    for i in 0..4 {
        lab(7 + i).set_label(&r.cols[i]);
        lab(7 + i).set_visible(!more);
    }
}

pub fn view(store: &gio::ListStore) -> gtk::ListView {
    let f = gtk::SignalListItemFactory::new();
    f.connect_setup(|_, item| {
        let item = item.downcast_ref::<gtk::ListItem>().expect("list item");
        item.set_child(Some(&setup()));
    });
    f.connect_bind(|_, item| {
        let item = item.downcast_ref::<gtk::ListItem>().expect("list item");
        let (Some(obj), Some(child)) = (item.item(), item.child().and_downcast::<gtk::Box>())
        else {
            return;
        };
        if let Some(r) = row_of(&obj) {
            bind(&child, &r);
        }
    });
    let sel = gtk::NoSelection::new(Some(store.clone()));
    let v = gtk::ListView::new(Some(sel), Some(f));
    v.add_css_class("plist");
    v.set_single_click_activate(true);
    v
}

/// Replace the rows, touching only those that changed when the order is the same
pub fn apply(store: &gio::ListStore, rows: Vec<Row>) {
    let n = store.n_items();
    let same_keys = n as usize == rows.len()
        && rows.iter().enumerate().all(|(i, r)| {
            store
                .item(i as u32)
                .is_some_and(|o| row_of(&o).is_some_and(|x| x.key == r.key))
        });
    if !same_keys {
        let objs: Vec<glib::BoxedAnyObject> =
            rows.into_iter().map(glib::BoxedAnyObject::new).collect();
        store.splice(0, n, &objs);
        return;
    }
    for (i, r) in rows.into_iter().enumerate() {
        let changed = store
            .item(i as u32)
            .is_some_and(|o| row_of(&o).is_some_and(|x| *x != r));
        if changed {
            store.splice(i as u32, 1, &[glib::BoxedAnyObject::new(r)]);
        }
    }
}
