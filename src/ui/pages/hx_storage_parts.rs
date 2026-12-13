//! Rows and the confirm dialog of the Storage page

use std::path::Path;

use adw::prelude::*;
use gtk::gio;

use crate::hx::storage::mounts::Filesystem;
use crate::hx::storage::scan::Tree;
use crate::hx::storage::suggest::Suggestion;

use super::hx_overview_parts::{size, used_of};

/// 7393785 -> "7,393,785"
pub fn count(n: u64) -> String {
    let digits = n.to_string();
    let mut out = String::with_capacity(digits.len() + digits.len() / 3);
    for (i, c) in digits.chars().enumerate() {
        if i > 0 && (digits.len() - i) % 3 == 0 {
            out.push(',');
        }
        out.push(c);
    }
    out
}

pub fn label(text: &str, classes: &[&str]) -> gtk::Label {
    let l = gtk::Label::new(Some(text));
    l.set_xalign(0.0);
    for c in classes {
        l.add_css_class(c);
    }
    l
}

/// 6 px pill bar; red past 90 % when `alert` is set
pub fn bar(fraction: f64, alert: bool, thin: bool) -> gtk::ProgressBar {
    let b = gtk::ProgressBar::new();
    b.add_css_class("hx-bar");
    if thin {
        b.add_css_class("hx-bar-thin");
    }
    b.set_fraction(fraction.clamp(0.0, 1.0));
    if alert && fraction > 0.9 {
        b.add_css_class("hx-bar-full");
    }
    b
}

pub fn fs_row(f: &Filesystem) -> gtk::ListBoxRow {
    let row = gtk::Box::new(gtk::Orientation::Vertical, 6);
    row.add_css_class("hx-row");
    let top = gtk::Box::new(gtk::Orientation::Horizontal, 8);
    let name = label(&f.mount, &["hx-row-title"]);
    name.set_ellipsize(gtk::pango::EllipsizeMode::Middle);
    let kind = label(&format!("{} · {}", f.fs_type, f.device), &["hx-meta"]);
    kind.set_hexpand(true);
    kind.set_ellipsize(gtk::pango::EllipsizeMode::End);
    let used = label(
        &format!("{} · 剩 {}", used_of(f.used, f.total), size(f.avail)),
        &["hx-row-value"],
    );
    if f.is_full() {
        used.add_css_class("hx-text-alert");
    }
    top.append(&name);
    top.append(&kind);
    top.append(&used);
    row.append(&top);
    row.append(&bar(f.used_fraction(), true, false));
    let r = gtk::ListBoxRow::new();
    r.set_child(Some(&row));
    r.set_activatable(false);
    r
}

pub fn open_folder(path: &Path) {
    let launcher = gtk::FileLauncher::new(Some(&gio::File::for_path(path)));
    launcher.launch(None::<&gtk::Window>, None::<&gio::Cancellable>, |_| {});
}

pub fn copy_text(widget: &impl IsA<gtk::Widget>, text: &str) {
    widget.as_ref().clipboard().set_text(text);
}

fn icon_button(icon: &str, tip: &str) -> gtk::Button {
    let b = gtk::Button::from_icon_name(icon);
    b.add_css_class("flat");
    b.set_valign(gtk::Align::Center);
    b.set_tooltip_text(Some(tip));
    b
}

/// One entry of the explore list: name over a proportional bar, size, open and copy buttons
pub fn entry_row(
    icon: &str,
    name: &str,
    meta: &str,
    bytes: u64,
    fraction: f64,
    path: &Path,
    open_dir: &Path,
) -> gtk::ListBoxRow {
    let h = gtk::Box::new(gtk::Orientation::Horizontal, 12);
    h.add_css_class("hx-row");
    h.add_css_class("hx-row-tight");
    let img = gtk::Image::from_icon_name(icon);
    img.add_css_class("hx-dim");
    let v = gtk::Box::new(gtk::Orientation::Vertical, 4);
    v.set_hexpand(true);
    v.set_valign(gtk::Align::Center);
    let line = gtk::Box::new(gtk::Orientation::Horizontal, 8);
    let n = label(name, &["hx-row-title"]);
    n.set_ellipsize(gtk::pango::EllipsizeMode::Middle);
    n.set_hexpand(true);
    let m = label(meta, &["hx-meta"]);
    line.append(&n);
    line.append(&m);
    v.append(&line);
    v.append(&bar(fraction, false, true));
    let s = label(&size(bytes), &["hx-row-value"]);
    s.set_xalign(1.0);
    s.set_width_chars(8);
    let open = icon_button("folder-open-symbolic", "在文件管理器里打开");
    let dir = open_dir.to_path_buf();
    open.connect_clicked(move |_| open_folder(&dir));
    let copy = icon_button("edit-copy-symbolic", "复制路径");
    let text = path.to_string_lossy().into_owned();
    copy.connect_clicked(move |b| copy_text(b, &text));
    h.append(&img);
    h.append(&v);
    h.append(&s);
    h.append(&open);
    h.append(&copy);
    let row = gtk::ListBoxRow::new();
    row.set_child(Some(&h));
    row.set_tooltip_text(Some(&path.to_string_lossy()));
    row
}

pub fn note_row(text: &str) -> gtk::ListBoxRow {
    let l = label(text, &["hx-meta", "hx-row"]);
    l.set_wrap(true);
    let row = gtk::ListBoxRow::new();
    row.set_child(Some(&l));
    row.set_activatable(false);
    row.set_selectable(false);
    row
}

/// A suggestion: check box (none for information-only items), what it is and where, and its size;
/// the one tag marks what does not come back by itself, the rule's explanation is the tooltip
pub fn suggestion_row(
    s: &Suggestion,
    active: bool,
    on_toggle: impl Fn(bool) + 'static,
) -> gtk::ListBoxRow {
    let h = gtk::Box::new(gtk::Orientation::Horizontal, 12);
    h.add_css_class("hx-row");
    let check = gtk::CheckButton::new();
    check.set_valign(gtk::Align::Center);
    check.set_active(active && !s.info_only);
    check.connect_toggled(move |c| on_toggle(c.is_active()));
    check.set_visible(!s.info_only);
    let v = gtk::Box::new(gtk::Orientation::Vertical, 3);
    v.set_hexpand(true);
    v.set_valign(gtk::Align::Center);
    let top = gtk::Box::new(gtk::Orientation::Horizontal, 8);
    let title = label(s.title, &["hx-row-title"]);
    top.append(&title);
    if !s.info_only && !s.regenerable {
        let holder = gtk::Box::new(gtk::Orientation::Horizontal, 0);
        holder.add_css_class("hx-sev-mid");
        let c = label("删了不会回来", &["hx-chip"]);
        c.set_valign(gtk::Align::Center);
        holder.append(&c);
        top.append(&holder);
    }
    let mut path_text = s.path.to_string_lossy().into_owned();
    if let Some(note) = &s.note {
        path_text = format!("{path_text} · {note}");
    }
    let path = label(&path_text, &["hx-meta"]);
    path.set_ellipsize(gtk::pango::EllipsizeMode::Middle);
    v.append(&top);
    v.append(&path);
    let sz = label(&size(s.bytes), &["hx-row-value"]);
    sz.set_xalign(1.0);
    sz.set_width_chars(8);
    sz.set_valign(gtk::Align::Center);
    h.append(&check);
    h.append(&v);
    h.append(&sz);
    let row = gtk::ListBoxRow::new();
    row.set_child(Some(&h));
    row.set_tooltip_text(Some(&format!("{}\n{path_text}", s.what)));
    row.set_activatable(!s.info_only);
    row.set_selectable(false);
    if !s.info_only {
        row.connect_activate(move |_| check.set_active(!check.is_active()));
    }
    row
}

/// Lists the exact paths and sizes; trash is the suggested answer, permanent delete only when
/// every item allows it, and Escape or Cancel touches nothing
pub fn confirm_dialog(items: &[Suggestion]) -> adw::AlertDialog {
    let total: u64 = items.iter().map(|s| s.bytes).sum();
    let can_trash = items.iter().all(|s| s.trash_ok);
    let can_delete = items.iter().all(|s| s.permanent_ok);
    let mut body = String::from("移到回收站还能找回; 清空回收站后才腾出空间");
    if !can_trash {
        body = "回收站本身只能永久删除".into();
    }
    if !can_delete && !can_trash {
        body = "有的只能移到回收站, 有的只能永久删除, 分开清理".into();
    }
    let dialog = adw::AlertDialog::builder()
        .heading(format!("清理 {} 项 · {}?", items.len(), size(total)))
        .body(body)
        .prefer_wide_layout(true)
        .build();
    let list = gtk::Box::new(gtk::Orientation::Vertical, 4);
    for s in items {
        let line = gtk::Box::new(gtk::Orientation::Horizontal, 12);
        let sz = label(&size(s.bytes), &["hx-num", "hx-meta"]);
        sz.set_width_chars(8);
        sz.set_xalign(1.0);
        let p = label(&s.path.to_string_lossy(), &["hx-meta", "hx-dim"]);
        p.set_wrap(true);
        p.set_wrap_mode(gtk::pango::WrapMode::WordChar);
        p.set_hexpand(true);
        line.append(&sz);
        line.append(&p);
        list.append(&line);
    }
    let scroller = gtk::ScrolledWindow::builder()
        .hscrollbar_policy(gtk::PolicyType::Never)
        .propagate_natural_height(true)
        .max_content_height(260)
        .child(&list)
        .build();
    dialog.set_extra_child(Some(&scroller));
    dialog.add_response("cancel", "取消");
    dialog.add_response("trash", "移到回收站");
    dialog.add_response("delete", "永久删除");
    dialog.set_response_appearance("trash", adw::ResponseAppearance::Suggested);
    dialog.set_response_appearance("delete", adw::ResponseAppearance::Destructive);
    dialog.set_response_enabled("trash", can_trash);
    dialog.set_response_enabled("delete", can_delete);
    dialog.set_default_response(Some("cancel"));
    dialog.set_close_response("cancel");
    dialog
}

pub fn breadcrumb(text: &str, current: bool) -> gtk::Button {
    let b = gtk::Button::with_label(text);
    b.add_css_class("flat");
    b.add_css_class("hx-crumb");
    if current {
        b.add_css_class("hx-crumb-current");
    }
    if let Some(l) = b.child().and_downcast::<gtk::Label>() {
        l.set_ellipsize(gtk::pango::EllipsizeMode::Middle);
        l.set_max_width_chars(24);
    }
    b
}

/// The largest files of a scan, paths shown relative to its root; false when there are none
pub fn fill_files(list: &gtk::ListBox, tree: &Tree, shown: usize) -> bool {
    list.remove_all();
    let biggest = tree.top_files.first().map_or(1, |f| f.bytes.max(1)) as f64;
    for f in tree.top_files.iter().take(shown) {
        let path = tree.file_path(f);
        let rel = path
            .strip_prefix(&tree.root)
            .unwrap_or(&path)
            .to_string_lossy()
            .into_owned();
        let row = entry_row(
            "text-x-generic-symbolic",
            &rel,
            "",
            f.bytes,
            f.bytes as f64 / biggest,
            &path,
            &tree.path(f.dir),
        );
        row.set_activatable(false);
        list.append(&row);
    }
    !tree.top_files.is_empty()
}

#[cfg(test)]
mod tests {
    #[test]
    fn counts_get_separators() {
        assert_eq!(super::count(7), "7");
        assert_eq!(super::count(1000), "1,000");
        assert_eq!(super::count(7393785), "7,393,785");
    }
}
