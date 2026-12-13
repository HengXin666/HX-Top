//! A section that folds, as the blog player's playlist groups: title, count, total and a chevron
//! that turns when open, over a revealed body; the open state is kept in $XDG_CONFIG_HOME/hx-top/folds

use std::cell::RefCell;
use std::collections::HashMap;
use std::path::PathBuf;

use gtk::glib;
use gtk::prelude::*;

thread_local! {
    static STATE: RefCell<Option<HashMap<String, bool>>> = const { RefCell::new(None) };
}

fn state_file() -> PathBuf {
    glib::user_config_dir().join("hx-top").join("folds")
}

fn load() -> HashMap<String, bool> {
    std::fs::read_to_string(state_file())
        .unwrap_or_default()
        .lines()
        .filter_map(|l| l.rsplit_once('='))
        .map(|(k, v)| (k.to_string(), v == "1"))
        .collect()
}

/// The remembered state of a fold, or `default` when it was never toggled
pub fn is_open(key: &str, default: bool) -> bool {
    STATE.with(|s| {
        s.borrow_mut()
            .get_or_insert_with(load)
            .get(key)
            .copied()
            .unwrap_or(default)
    })
}

/// Remember a toggle; written at once, toggles are rare
pub fn remember(key: &str, open: bool) {
    STATE.with(|s| {
        let mut s = s.borrow_mut();
        let map = s.get_or_insert_with(load);
        if map.insert(key.to_string(), open) == Some(open) {
            return;
        }
        let mut lines: Vec<String> = map
            .iter()
            .map(|(k, v)| format!("{k}={}", u8::from(*v)))
            .collect();
        lines.sort();
        let path = state_file();
        if let Some(dir) = path.parent() {
            let _ = std::fs::create_dir_all(dir);
        }
        let _ = std::fs::write(path, lines.join("\n") + "\n");
    });
}

#[derive(Clone)]
pub struct Fold {
    pub root: gtk::Box,
    /// The header line; callers may add a widget before the total (a select-all check)
    pub head: gtk::Box,
    pub title: gtk::Label,
    pub count: gtk::Label,
    pub total: gtk::Label,
    pub revealer: gtk::Revealer,
}

impl Fold {
    /// `key` names the fold in the state file; `default_open` holds until the user toggles it
    pub fn new(key: &str, title: &str, default_open: bool) -> Self {
        let open = is_open(key, default_open);
        let root = gtk::Box::new(gtk::Orientation::Vertical, 0);
        root.add_css_class("hx-fold");
        let head = gtk::Box::new(gtk::Orientation::Horizontal, 8);
        let chevron = gtk::Image::from_icon_name("pan-end-symbolic");
        chevron.add_css_class("hx-fold-chevron");
        let title_label = gtk::Label::new(Some(title));
        title_label.set_xalign(0.0);
        title_label.set_ellipsize(gtk::pango::EllipsizeMode::End);
        title_label.add_css_class("hx-fold-title");
        let count = gtk::Label::new(None);
        count.add_css_class("hx-fold-count");
        count.set_visible(false);
        let spacer = gtk::Box::new(gtk::Orientation::Horizontal, 0);
        spacer.set_hexpand(true);
        let total = gtk::Label::new(None);
        total.set_xalign(1.0);
        total.add_css_class("hx-fold-total");
        total.set_visible(false);
        head.append(&title_label);
        head.append(&count);
        head.append(&spacer);
        head.append(&total);
        head.append(&chevron);
        let button = gtk::Button::new();
        button.set_child(Some(&head));
        button.add_css_class("flat");
        button.add_css_class("hx-fold-head");
        let revealer = gtk::Revealer::builder()
            .transition_type(gtk::RevealerTransitionType::SlideDown)
            .transition_duration(200)
            .reveal_child(open)
            .build();
        if open {
            root.add_css_class("hx-open");
        }
        root.append(&button);
        root.append(&revealer);
        let (key, r, rv) = (key.to_string(), root.clone(), revealer.clone());
        button.connect_clicked(move |_| {
            let open = !rv.reveals_child();
            rv.set_reveal_child(open);
            if open {
                r.add_css_class("hx-open");
            } else {
                r.remove_css_class("hx-open");
            }
            remember(&key, open);
        });
        Fold {
            root,
            head,
            title: title_label,
            count,
            total,
            revealer,
        }
    }

    pub fn set_child(&self, child: &impl IsA<gtk::Widget>) {
        self.revealer.set_child(Some(child));
    }

    pub fn set_count(&self, n: usize) {
        let text = n.to_string();
        if self.count.text().as_str() != text {
            self.count.set_text(&text);
        }
        self.count.set_visible(true);
    }

    pub fn set_total(&self, text: &str) {
        if self.total.text().as_str() != text {
            self.total.set_text(text);
        }
        self.total.set_visible(!text.is_empty());
    }

    pub fn is_open(&self) -> bool {
        self.revealer.reveals_child()
    }
}

/// A boxed list for a fold's body
pub fn list() -> gtk::ListBox {
    let l = gtk::ListBox::new();
    l.add_css_class("boxed-list");
    l.set_selection_mode(gtk::SelectionMode::None);
    l
}

/// A small heading above a group of folds or cards, like the WeChat IME page sections
pub fn section_label(text: &str) -> gtk::Label {
    let l = gtk::Label::new(Some(text));
    l.set_xalign(0.0);
    l.add_css_class("hx-section");
    l
}
