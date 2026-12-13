//! 存储: every filesystem's use, a scan of where the space went, and what can safely go

use std::cell::{Cell, RefCell};
use std::path::PathBuf;
use std::rc::{Rc, Weak};
use std::sync::Arc;
use std::time::Duration;

use adw::prelude::*;
use gtk::glib;

use super::storage_clean::Clean;
use super::{Head, Page};
use crate::hx::format::bytes;
use crate::hx::storage::mounts::Filesystem;
use crate::hx::storage::scan::{NONE, Scan, Tree};
use crate::hx::storage::{self, suggest};
use crate::ui::kit::{self, Glyph, hbox, label, set, vbox};
use crate::ui::mascot::{Crop, Mascot, Mood};
use crate::ui::model::{Ctx, Model};
use crate::ui::palette::Tone;

const TOP_FILES: usize = 50;
const ROWS: usize = 6;

pub struct Storage {
    ctx: Rc<Ctx>,
    root: gtk::Box,
    disks: gtk::Box,
    disks_head: kit::Section,
    roots: gtk::DropDown,
    root_paths: RefCell<Vec<PathBuf>>,
    status: gtk::Label,
    scan_btn: gtk::Button,
    bars: gtk::Box,
    scan_card: gtk::Box,
    right: gtk::Box,
    empty: gtk::Box,
    clean: Rc<Clean>,
    scan: RefCell<Option<Scan>>,
    tree: RefCell<Option<Arc<Tree>>>,
    dir: Cell<u32>,
    fs_key: RefCell<String>,
    me: RefCell<Weak<Self>>,
}

fn scan_text(t: &Tree) -> String {
    let s = &t.stats;
    let mut out = format!(
        "{} · {} 个文件 · {:.1} 秒",
        bytes(s.bytes),
        s.files,
        s.elapsed_ms as f64 / 1000.0
    );
    if s.errors > 0 {
        out.push_str(&format!(" · {} 处无权限", s.errors));
    }
    out
}

impl Storage {
    pub fn new(ctx: &Rc<Ctx>) -> Rc<Self> {
        let root = hbox(22, &[]);
        let left = vbox(0, &[]);
        left.set_size_request(470, -1);
        let disks_head = kit::section("磁盘", "每个真实文件系统的用量", None);
        left.append(&disks_head.root);
        let disks = vbox(0, &["card"]);
        disks.set_margin_bottom(20);
        left.append(&disks);
        let scan_card = vbox(0, &[]);
        scan_card.append(&kit::section("占用", "只算这一个文件系统, 点一行进去看", None).root);
        let card = vbox(0, &["card"]);
        let inner = vbox(0, &[]);
        inner.set_margin_top(12);
        inner.set_margin_bottom(12);
        inner.set_margin_start(16);
        inner.set_margin_end(16);
        let ctl = hbox(10, &[]);
        let roots = gtk::DropDown::from_strings(&["主目录"]);
        roots.add_css_class("btn");
        roots.add_css_class("gh");
        roots.add_css_class("sm");
        ctl.append(&roots);
        let scan_btn = kit::glyph_btn(Glyph::Refresh, "重新扫描", &["pri", "sm"]);
        ctl.append(&scan_btn);
        inner.append(&ctl);
        let status = label("", &["mono", "fs11", "t3"]);
        status.set_margin_top(10);
        status.set_margin_bottom(6);
        inner.append(&status);
        let bars = vbox(0, &[]);
        inner.append(&bars);
        card.append(&inner);
        scan_card.append(&card);
        scan_card.set_visible(false);
        left.append(&scan_card);
        root.append(&kit::scroller(&left));

        let right = vbox(0, &[]);
        right.set_hexpand(true);
        let empty = vbox(0, &[]);
        empty.set_vexpand(true);
        empty.append(
            &kit::section(
                "占用与可清理",
                "按下扫描才开始, 离开这页就停下并释放结果",
                None,
            )
            .root,
        );
        let ec = vbox(0, &["card", "empty"]);
        ec.set_vexpand(true);
        ec.set_valign(gtk::Align::Fill);
        let inner = vbox(0, &[]);
        inner.set_valign(gtk::Align::Center);
        inner.set_vexpand(true);
        let kanban = Mascot::new(Mood::Sleep, Crop::Bust, 190);
        kanban.image.set_halign(gtk::Align::Center);
        inner.append(&kanban.image);
        let et = label("还没扫描主目录", &["empty-t"]);
        et.set_halign(gtk::Align::Center);
        inner.append(&et);
        let es = label(
            "只读文件大小, 不改动任何东西; 扫完会列出占用最多的目录和能安全清掉的缓存",
            &["empty-s"],
        );
        es.set_halign(gtk::Align::Center);
        es.set_justify(gtk::Justification::Center);
        es.set_wrap(true);
        es.set_max_width_chars(36);
        inner.append(&es);
        let start = kit::btn("开始扫描", &["pri"]);
        start.set_halign(gtk::Align::Center);
        start.set_margin_top(18);
        inner.append(&start);
        ec.append(&inner);
        empty.append(&ec);
        right.append(&empty);
        let clean = Clean::new(ctx);
        clean.root.set_visible(false);
        right.append(&clean.root);
        root.append(&right);

        let this = Rc::new(Self {
            ctx: ctx.clone(),
            root,
            disks,
            disks_head,
            roots,
            root_paths: RefCell::new(Vec::new()),
            status,
            scan_btn,
            bars,
            scan_card,
            right,
            empty,
            clean,
            scan: RefCell::new(None),
            tree: RefCell::new(None),
            dir: Cell::new(0),
            fs_key: RefCell::new(String::new()),
            me: RefCell::new(Weak::new()),
        });
        *this.me.borrow_mut() = Rc::downgrade(&this);
        let w = Rc::downgrade(&this);
        let toggle = move || {
            if let Some(s) = w.upgrade() {
                if s.scan.borrow().is_some() {
                    s.stop();
                    set_status(&s.status, "已停止");
                } else {
                    s.start();
                }
            }
        };
        let t2 = toggle.clone();
        this.scan_btn.connect_clicked(move |_| toggle());
        start.connect_clicked(move |_| t2());
        let w = Rc::downgrade(&this);
        this.clean.set_on_done(Rc::new(move || {
            if let Some(s) = w.upgrade() {
                set_status(&s.status, "已清理; 重新扫描后数字才会更新");
            }
        }));
        this
    }

    fn disks(&self, fs: &[Filesystem]) {
        let key: String = fs
            .iter()
            .map(|f| format!("{}{}", f.mount, f.used >> 26))
            .collect();
        if *self.fs_key.borrow() == key {
            return;
        }
        *self.fs_key.borrow_mut() = key;
        set(&self.disks_head.count, &fs.len().to_string());
        kit::clear(&self.disks);
        let home = storage::home();
        let home_mount = home
            .as_deref()
            .and_then(|h| crate::hx::storage::mounts::containing(fs, h))
            .map(|f| f.mount.clone());
        let mut paths = Vec::new();
        let mut names = Vec::new();
        if let Some(h) = &home {
            paths.push(h.clone());
            names.push("主目录".to_string());
        }
        let inner = vbox(0, &[]);
        inner.set_margin_start(16);
        inner.set_margin_end(16);
        inner.set_margin_top(4);
        inner.set_margin_bottom(4);
        for (i, f) in fs.iter().enumerate() {
            paths.push(PathBuf::from(&f.mount));
            names.push(f.mount.clone());
            let r = vbox(7, &["dr"]);
            if i + 1 == fs.len() {
                r.add_css_class("end");
            }
            let top = hbox(8, &[]);
            top.append(&label(&f.mount, &["mono", "b6", "fs13"]));
            let dev = f.device.trim_start_matches("/dev/");
            top.append(&kit::elabel(&format!("{} · {dev}", f.fs_type), &["dk"]));
            let du = label(
                &format!(
                    "{} / {} · 剩 {}",
                    bytes(f.used),
                    bytes(f.total),
                    bytes(f.avail)
                ),
                &["du", "mono"],
            );
            kit::toggle_class(&du, "bad", f.is_full());
            top.append(&du);
            r.append(&top);
            let meter = kit::Meter::new(5);
            let tone = if f.is_full() {
                Tone::Danger
            } else if Some(&f.mount) == home_mount.as_ref() {
                Tone::Accent
            } else {
                Tone::Neutral
            };
            meter.set(f.used_fraction(), tone);
            r.append(&meter.area);
            inner.append(&r);
        }
        self.disks.append(&inner);
        if self.scan.borrow().is_none() && *self.root_paths.borrow() != paths {
            let n: Vec<&str> = names.iter().map(String::as_str).collect();
            self.roots.set_model(Some(&gtk::StringList::new(&n)));
            *self.root_paths.borrow_mut() = paths;
        }
    }

    fn start(&self) {
        let Some(path) = self
            .root_paths
            .borrow()
            .get(self.roots.selected() as usize)
            .cloned()
        else {
            return;
        };
        match Scan::start(&path, TOP_FILES) {
            Ok(s) => *self.scan.borrow_mut() = Some(s),
            Err(e) => {
                self.ctx.toast(&format!("扫描不了 {}: {e}", path.display()));
                return;
            }
        }
        self.empty.set_visible(false);
        self.scan_card.set_visible(true);
        self.clean.root.set_visible(true);
        self.clean.loading();
        kit::set_btn_text(&self.scan_btn, "停止");
        self.roots.set_sensitive(false);
        set_status(&self.status, "扫描中…");
        let w = self.me.borrow().clone();
        glib::timeout_add_local(Duration::from_millis(250), move || {
            let Some(s) = w.upgrade() else {
                return glib::ControlFlow::Break;
            };
            s.poll()
        });
    }

    fn poll(self: &Rc<Self>) -> glib::ControlFlow {
        let finished = match &*self.scan.borrow() {
            None => return glib::ControlFlow::Break,
            Some(s) => {
                let p = s.progress();
                set_status(
                    &self.status,
                    &format!("扫描中… {} · {} 个文件", bytes(p.bytes), p.files),
                );
                kit::clear(&self.bars);
                let max = p.top.first().map_or(1, |t| t.1).max(1);
                for (i, (name, b)) in p.top.iter().take(ROWS).enumerate() {
                    self.bars.append(&bar_row(name, *b, max, i == 0));
                }
                s.is_finished()
            }
        };
        if !finished {
            return glib::ControlFlow::Continue;
        }
        let scan = self.scan.borrow_mut().take();
        self.reset_button();
        if let Some(tree) = scan.and_then(Scan::join) {
            let tree = Arc::new(tree);
            set_status(&self.status, &scan_text(&tree));
            *self.tree.borrow_mut() = Some(tree.clone());
            self.dir.set(0);
            self.show_dir();
            let w = Rc::downgrade(self);
            glib::spawn_future_local(async move {
                let list = gtk::gio::spawn_blocking(move || {
                    storage::home()
                        .map(|h| suggest::suggest(Some(&tree), &h))
                        .unwrap_or_default()
                })
                .await
                .unwrap_or_default();
                if let Some(s) = w.upgrade() {
                    s.clean.set(list);
                    if std::env::var("HX_TOP_STORAGE_DEMO").as_deref() == Ok("confirm") {
                        s.clean.demo_confirm();
                    }
                }
            });
        }
        glib::ControlFlow::Break
    }

    fn show_dir(self: &Rc<Self>) {
        let Some(tree) = self.tree.borrow().clone() else {
            return;
        };
        kit::clear(&self.bars);
        let id = self.dir.get();
        if id != 0 {
            let up = gtk::Button::with_label(&format!("↑ 上一级 · {}", tree.path(id).display()));
            up.add_css_class("sh-a");
            up.add_css_class("flat");
            up.set_halign(gtk::Align::Start);
            let w = Rc::downgrade(self);
            let parent = tree.node(id).parent;
            up.connect_clicked(move |_| {
                if let Some(s) = w.upgrade() {
                    s.dir.set(if parent == NONE { 0 } else { parent });
                    s.show_dir();
                }
            });
            self.bars.append(&up);
        }
        let kids: Vec<u32> = tree.children(id).take(ROWS + 4).collect();
        let max = kids.first().map_or(1, |k| tree.node(*k).total).max(1);
        for (i, k) in kids.iter().enumerate() {
            let r = bar_row(&tree.name(*k), tree.node(*k).total, max, i == 0);
            if tree.children(*k).next().is_some() {
                let w = Rc::downgrade(self);
                let k = *k;
                kit::on_click(&r, move || {
                    if let Some(s) = w.upgrade() {
                        s.dir.set(k);
                        s.show_dir();
                    }
                });
            }
            self.bars.append(&r);
        }
    }

    fn reset_button(&self) {
        kit::set_btn_text(&self.scan_btn, "重新扫描");
        self.roots.set_sensitive(true);
    }

    fn stop(&self) {
        if let Some(s) = self.scan.borrow_mut().take() {
            s.cancel();
        }
        self.reset_button();
    }

    /// Leaving the page stops a scan and frees its result, so a closed page costs nothing
    fn release(&self) {
        self.stop();
        if self.tree.borrow_mut().take().is_some() {
            kit::clear(&self.bars);
            self.clean.clear();
            self.scan_card.set_visible(false);
            self.clean.root.set_visible(false);
            self.empty.set_visible(true);
            // SAFETY: malloc_trim only hands free heap pages back to the kernel
            unsafe { libc::malloc_trim(0) };
        }
        let _ = &self.right;
    }
}

fn set_status(l: &gtk::Label, t: &str) {
    set(l, t);
}

fn bar_row(name: &str, b: u64, max: u64, first: bool) -> gtk::Box {
    let r = hbox(12, &["sr"]);
    let n = label(name, &["mono", "t2"]);
    n.set_width_chars(12);
    n.set_max_width_chars(12);
    n.set_ellipsize(gtk::pango::EllipsizeMode::Middle);
    r.append(&n);
    let m = kit::Meter::new(5);
    m.area.set_valign(gtk::Align::Center);
    m.set(
        b as f64 / max as f64,
        if first { Tone::Accent } else { Tone::Neutral },
    );
    r.append(&m.area);
    let v = label(&bytes(b), &["mono", "b6"]);
    v.set_width_chars(8);
    v.set_xalign(1.0);
    r.append(&v);
    r
}

impl Page for Storage {
    fn id(&self) -> &'static str {
        "storage"
    }
    fn root(&self) -> gtk::Widget {
        self.root.clone().upcast()
    }
    fn head(&self, _m: &Model) -> Head {
        Head {
            kick: "STORAGE · ストレージ",
            title: "存储",
            desc: "还剩多少, 空间去了哪, 哪些能安全清掉".into(),
        }
    }
    fn update(&self, m: &Model) {
        self.disks(&m.dev.fs);
    }
    fn shown(&self) {
        if std::env::var_os("HX_TOP_STORAGE_DEMO").is_some() && self.tree.borrow().is_none() {
            let w = self.me.borrow().clone();
            glib::timeout_add_local_once(Duration::from_millis(600), move || {
                if let Some(s) = w.upgrade() {
                    s.start();
                }
            });
        }
    }
    fn hidden(&self) {
        self.release();
    }
}
