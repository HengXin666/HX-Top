//! The Processes page's details pane: who the selected process is, where it came from, its command
//! line, and buttons to copy that or end it (protected processes are refused)

use std::cell::Cell;

use adw::prelude::*;

use crate::hx::Analysis;
use crate::hx::format::{bytes, duration};
use crate::ui::hx_tiles::{monogram, tile};

use super::hx_overview_lists::target_lines;
use super::hx_overview_parts::set_if_changed;
use super::hx_page::ResHxPage;
use super::hx_procs_model::{cpu_of, ports_text};

pub struct Detail {
    pub root: gtk::Box,
    stack: gtk::Stack,
    tile_box: gtk::Box,
    name: gtk::Label,
    meta: gtk::Label,
    badge: gtk::Label,
    what: gtk::Label,
    source: gtk::Label,
    mem: gtk::Label,
    cpu: gtk::Label,
    ports: (gtk::Box, gtk::Label),
    cmd: gtk::Label,
    pub copy: gtk::Button,
    pub end: gtk::Button,
    /// pid and start ticks of the process shown
    pub shown: Cell<Option<(i32, u64)>>,
    tile_for: std::cell::RefCell<String>,
}

fn kv(parent: &gtk::Box, key: &str, mono: bool) -> (gtk::Box, gtk::Label) {
    let row = gtk::Box::new(gtk::Orientation::Horizontal, 10);
    row.add_css_class("hx-kv");
    let k = gtk::Label::new(Some(key));
    k.set_xalign(0.0);
    k.set_valign(gtk::Align::Start);
    k.set_width_chars(5);
    k.add_css_class("hx-kv-key");
    let v = gtk::Label::new(None);
    v.set_xalign(0.0);
    v.set_hexpand(true);
    v.set_wrap(true);
    v.set_wrap_mode(gtk::pango::WrapMode::WordChar);
    v.set_selectable(mono);
    if mono {
        v.add_css_class("hx-code");
        v.set_lines(6);
        v.set_ellipsize(gtk::pango::EllipsizeMode::End);
    }
    row.append(&k);
    row.append(&v);
    parent.append(&row);
    (row, v)
}

impl Default for Detail {
    fn default() -> Self {
        Self::new()
    }
}

impl Detail {
    pub fn new() -> Self {
        let root = gtk::Box::new(gtk::Orientation::Vertical, 0);
        root.add_css_class("card");
        root.add_css_class("hx-detail");
        root.set_size_request(336, -1);
        root.set_hexpand(false);
        let stack = gtk::Stack::new();
        stack.set_vexpand(true);
        let empty = gtk::Label::new(Some("选一个进程看详情"));
        empty.add_css_class("hx-faint");
        empty.set_valign(gtk::Align::Center);
        stack.add_named(&empty, Some("empty"));

        let body = gtk::Box::new(gtk::Orientation::Vertical, 4);
        let big = gtk::Box::new(gtk::Orientation::Horizontal, 14);
        big.set_margin_bottom(10);
        let tile_box = gtk::Box::new(gtk::Orientation::Horizontal, 0);
        let names = gtk::Box::new(gtk::Orientation::Vertical, 0);
        names.set_valign(gtk::Align::Center);
        let name = gtk::Label::new(None);
        name.set_xalign(0.0);
        name.set_ellipsize(gtk::pango::EllipsizeMode::End);
        name.add_css_class("hx-detail-name");
        let meta = gtk::Label::new(None);
        meta.set_xalign(0.0);
        meta.add_css_class("hx-meta");
        names.append(&name);
        names.append(&meta);
        big.append(&tile_box);
        big.append(&names);
        let badge = gtk::Label::new(None);
        badge.add_css_class("hx-badge");
        badge.set_halign(gtk::Align::Start);
        badge.set_margin_bottom(8);
        let what = gtk::Label::new(None);
        what.set_xalign(0.0);
        what.set_wrap(true);
        what.add_css_class("hx-card-text");
        what.add_css_class("hx-dim");
        what.set_margin_bottom(10);
        body.append(&big);
        body.append(&badge);
        body.append(&what);
        let (_, source) = kv(&body, "来源", false);
        let (_, mem) = kv(&body, "内存", false);
        let (_, cpu) = kv(&body, "CPU", false);
        let ports = kv(&body, "端口", false);
        let (_, cmd) = kv(&body, "命令行", true);
        let scroll = gtk::ScrolledWindow::builder()
            .hscrollbar_policy(gtk::PolicyType::Never)
            .child(&body)
            .vexpand(true)
            .build();
        stack.add_named(&scroll, Some("detail"));

        let acts = gtk::Box::new(gtk::Orientation::Horizontal, 10);
        acts.set_homogeneous(true);
        acts.set_margin_top(12);
        let copy = gtk::Button::with_label("复制命令行");
        copy.add_css_class("hx-secondary");
        let end = gtk::Button::with_label("结束进程");
        end.add_css_class("hx-primary");
        acts.append(&copy);
        acts.append(&end);
        root.append(&stack);
        root.append(&acts);
        let d = Self {
            root,
            stack,
            tile_box,
            name,
            meta,
            badge,
            what,
            source,
            mem,
            cpu,
            ports,
            cmd,
            copy,
            end,
            shown: Cell::new(None),
            tile_for: Default::default(),
        };
        d.clear();
        d
    }

    pub fn clear(&self) {
        self.shown.set(None);
        self.stack.set_visible_child_name("empty");
        self.copy.set_sensitive(false);
        self.end.set_sensitive(false);
    }

    /// Show the process, or clear the pane when it is gone
    pub fn show(&self, a: &Analysis, pid: i32, start: u64) {
        let Some(p) = a
            .snap
            .procs
            .get(&pid)
            .filter(|p| p.info.start_ticks == start)
        else {
            self.clear();
            return;
        };
        self.shown.set(Some((pid, start)));
        self.stack.set_visible_child_name("detail");
        self.copy.set_sensitive(true);
        self.end.set_sensitive(true);
        let attr = &a.attrs[&pid];
        let name = p.info.exe_name().to_string();
        if *self.tile_for.borrow() != name {
            while let Some(c) = self.tile_box.first_child() {
                self.tile_box.remove(&c);
            }
            let hint = attr.source.name.clone();
            self.tile_box
                .append(&tile(&[&name, &hint], &monogram(&name, 2), 48));
            *self.tile_for.borrow_mut() = name.clone();
        }
        set_if_changed(&self.name, &name);
        set_if_changed(
            &self.meta,
            &format!("pid {pid} · 运行 {}", duration(p.age_secs)),
        );
        match attr.rule {
            Some(r) => {
                set_if_changed(&self.badge, r.safety.label());
                set_if_changed(&self.what, &format!("{}. {}", r.what, r.advice));
            }
            None => {
                set_if_changed(&self.badge, "");
                set_if_changed(&self.what, &crate::hx::cli::explain_summary(a, pid));
            }
        }
        self.badge.set_visible(attr.rule.is_some());
        let ws = attr.workspace.display();
        let mut src = attr.source.display();
        if ws != "-" {
            src.push_str(&format!(" · {ws}"));
        }
        set_if_changed(&self.source, &src);
        let mem = if p.info.swap_bytes > 0 {
            format!(
                "{} · 交换 {}",
                bytes(p.info.rss_bytes),
                bytes(p.info.swap_bytes)
            )
        } else {
            bytes(p.info.rss_bytes)
        };
        set_if_changed(&self.mem, &mem);
        set_if_changed(&self.cpu, &format!("{:.1}%", cpu_of(a, pid)));
        let ports = ports_text(a.ports.get(&pid).map(Vec::as_slice).unwrap_or(&[]));
        self.ports.0.set_visible(ports.is_some());
        set_if_changed(&self.ports.1, &ports.unwrap_or_default());
        set_if_changed(&self.cmd, &p.info.command_line());
    }

    pub fn copy_command(&self, page: &ResHxPage) {
        let text = self.cmd.text();
        if let Some(d) = gtk::gdk::Display::default() {
            d.clipboard().set_text(&text);
            page.toast("已复制命令行");
        }
    }

    /// Confirm and end the shown process; protected ones are refused with the reason
    pub fn end_shown(&self, page: &ResHxPage, a: &Analysis) {
        let Some((pid, start)) = self.shown.get() else {
            return;
        };
        if a.snap
            .procs
            .get(&pid)
            .is_none_or(|p| p.info.start_ticks != start)
        {
            page.toast("这个进程已经不在了");
            return;
        }
        if let Some(why) = a.protected_reason(pid) {
            page.toast(&format!("不能结束: {why}"));
            return;
        }
        let (targets, body) = target_lines(a, &[pid]);
        let name = a.snap.procs[&pid].info.exe_name().to_string();
        page.confirm_end(
            &format!("结束 {name}?"),
            &format!("{body}\n\n先发 SIGTERM, 5 秒后还在的发 SIGKILL"),
            targets,
        );
    }
}
