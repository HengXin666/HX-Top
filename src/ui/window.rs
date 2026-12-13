//! The window: dotted page, profile column, the sheet with its header and pages, and the refresh loop

use std::cell::RefCell;
use std::rc::Rc;
use std::sync::Arc;
use std::sync::atomic::{AtomicBool, Ordering};
use std::time::Duration;

use adw::prelude::*;
use gtk::{gdk, glib};

use crate::gui::ARGS;
use crate::hx::devices::Enabled;
use crate::hx::frame::{Frame, Worker};
use crate::ui::kit::{self, Glyph, hbox, label, set, vbox};
use crate::ui::model::{Ctx, Model};
use crate::ui::pages::{self, Page};
use crate::ui::sidebar::Sidebar;
use crate::utils::settings::SETTINGS;

pub struct Window {
    pub window: adw::ApplicationWindow,
    ctx: Rc<Ctx>,
    sidebar: Sidebar,
    stack: gtk::Stack,
    pages: Vec<Rc<dyn Page>>,
    current: RefCell<String>,
    kick: gtk::Label,
    title: gtk::Label,
    desc: gtk::Label,
    extra: gtk::Box,
    search: gtk::Entry,
    want_hx: Arc<AtomicBool>,
}

/// Minimized, or suspended by the compositor (covered or on another workspace)
fn is_hidden(w: &gtk::Window) -> bool {
    w.is_suspended()
        || w.surface()
            .and_downcast::<gdk::Toplevel>()
            .is_some_and(|t| t.state().contains(gdk::ToplevelState::MINIMIZED))
}

/// Refresh slows down when the window is in the background and nearly stops when hidden
fn background_factor(w: &gtk::Window) -> f32 {
    if is_hidden(w) {
        10.0
    } else if !w.is_active() {
        3.0
    } else {
        1.0
    }
}

/// Old tab ids from `--open-tab-id` map onto the v7 pages
fn page_for_tab(tab: &str) -> &str {
    match tab {
        "process-table" => "processes",
        "applications" => "apps",
        t if t.starts_with("gpu") => "gpu",
        t if t.starts_with("drive") => "disk",
        t if t.starts_with("network") => "network",
        t if t.starts_with("battery") => "battery",
        t => t,
    }
}

impl Window {
    pub fn new(app: &adw::Application) -> Rc<Self> {
        let window = adw::ApplicationWindow::new(app);
        window.set_title(Some("HX-Top"));
        window.add_css_class("hx-window");
        window.set_default_size(
            SETTINGS.window_width().max(1100),
            SETTINGS.window_height().max(720),
        );
        if SETTINGS.maximized() {
            window.maximize();
        }
        let sm = adw::StyleManager::default();
        let w = window.clone();
        let dark = move |sm: &adw::StyleManager| kit::toggle_class(&w, "dark", sm.is_dark());
        dark(&sm);
        sm.connect_dark_notify(dark);

        let overlay = gtk::Overlay::new();
        let model = Rc::new(RefCell::new(Model::new()));
        let ctx = Ctx::new(model, overlay.clone(), window.clone().upcast());
        let sidebar = Sidebar::new(&ctx);

        let body = hbox(0, &[]);
        body.append(&sidebar.root);
        let sheet = gtk::Overlay::new();
        sheet.add_css_class("sheet");
        sheet.set_hexpand(true);
        sheet.set_overflow(gtk::Overflow::Hidden);
        let inner = vbox(0, &["sheet-in"]);
        let (header, kick, title, desc, extra, search) = header();
        inner.append(&header);
        let stack = gtk::Stack::new();
        stack.set_vexpand(true);
        stack.set_transition_type(gtk::StackTransitionType::None);
        inner.append(&stack);
        sheet.set_child(Some(&inner));
        let controls = gtk::WindowControls::new(gtk::PackType::End);
        controls.set_halign(gtk::Align::End);
        controls.set_valign(gtk::Align::Start);
        controls.set_margin_top(14);
        controls.set_margin_end(16);
        sheet.add_overlay(&controls);
        body.append(&sheet);
        overlay.set_child(Some(&body));
        window.set_content(Some(&overlay));

        let pages = pages::devices::all(&ctx);
        for p in &pages {
            stack.add_named(&p.root(), Some(p.id()));
        }

        let this = Rc::new(Self {
            window,
            ctx: ctx.clone(),
            sidebar,
            stack,
            pages,
            current: RefCell::new(String::new()),
            kick,
            title,
            desc,
            extra,
            search,
            want_hx: Arc::new(AtomicBool::new(true)),
        });
        let weak = Rc::downgrade(&this);
        ctx.set_navigate(Rc::new(move |id: &str| {
            if let Some(w) = weak.upgrade() {
                w.show(id);
            }
        }));
        let weak = Rc::downgrade(&this);
        ctx.set_refresh(Rc::new(move || {
            if let Some(w) = weak.upgrade() {
                w.update_shown();
            }
        }));
        this.connect_search();
        this.connect_keys();
        this.connect_close();
        let start = ARGS
            .open_tab_id
            .clone()
            .unwrap_or_else(|| "overview".into());
        this.show(page_for_tab(&start));
        this.start_refresh();
        this
    }

    fn page(&self, id: &str) -> Option<&Rc<dyn Page>> {
        self.pages.iter().find(|p| p.id() == id)
    }

    pub fn show(&self, id: &str) {
        let id = if self.page(id).is_some() {
            id
        } else {
            "overview"
        };
        let old = self.current.replace(id.to_string());
        if old != id {
            if let Some(p) = self.page(&old) {
                p.hidden();
            }
        }
        let Some(p) = self.page(id).cloned() else {
            return;
        };
        self.stack.set_visible_child_name(id);
        self.sidebar.set_active(id);
        kit::clear(&self.extra);
        if let Some(e) = p.extra() {
            self.extra.append(&e);
        }
        self.extra.set_visible(self.extra.first_child().is_some());
        self.want_hx.store(p.needs_hx(), Ordering::Relaxed);
        if old != id {
            p.shown();
        }
        self.update_shown();
    }

    fn update_shown(&self) {
        let id = self.current.borrow().clone();
        let Some(p) = self.page(&id).cloned() else {
            return;
        };
        let m = self.ctx.model.borrow();
        let head = p.head(&m);
        set(&self.kick, head.kick);
        set(&self.title, head.title);
        set(&self.desc, &head.desc);
        p.update(&m);
    }

    fn connect_search(self: &Rc<Self>) {
        let weak = Rc::downgrade(self);
        self.search.connect_changed(move |e| {
            let Some(w) = weak.upgrade() else {
                return;
            };
            let q = e.text().trim().to_lowercase();
            if !q.is_empty() && *w.current.borrow() != "processes" {
                w.show("processes");
            }
            if let Some(p) = w.page("processes") {
                p.search(&q);
            }
        });
    }

    fn connect_keys(self: &Rc<Self>) {
        let keys = gtk::ShortcutController::new();
        keys.set_scope(gtk::ShortcutScope::Global);
        let weak = Rc::downgrade(self);
        let focus = gtk::CallbackAction::new(move |_, _| {
            if let Some(w) = weak.upgrade() {
                w.search.grab_focus();
            }
            glib::Propagation::Stop
        });
        for accel in ["<Control>k", "<Control>f"] {
            keys.add_shortcut(gtk::Shortcut::new(
                gtk::ShortcutTrigger::parse_string(accel),
                Some(focus.clone()),
            ));
        }
        let weak = Rc::downgrade(self);
        let esc = gtk::CallbackAction::new(move |_, _| {
            let Some(w) = weak.upgrade() else {
                return glib::Propagation::Proceed;
            };
            if crate::ui::dialogs::close_top(&w.ctx) {
                return glib::Propagation::Stop;
            }
            if !w.search.text().is_empty() {
                w.search.set_text("");
                return glib::Propagation::Stop;
            }
            glib::Propagation::Proceed
        });
        keys.add_shortcut(gtk::Shortcut::new(
            gtk::ShortcutTrigger::parse_string("Escape"),
            Some(esc),
        ));
        self.window.add_controller(keys);
    }

    fn connect_close(&self) {
        self.window.connect_close_request(|w| {
            let (width, height) = w.default_size();
            let _ = SETTINGS.set_window_width(width);
            let _ = SETTINGS.set_window_height(height);
            let _ = SETTINGS.set_maximized(w.is_maximized());
            glib::Propagation::Proceed
        });
    }

    fn start_refresh(self: &Rc<Self>) {
        let on = Enabled {
            cpu: !ARGS.disable_cpu_monitoring,
            mem: !ARGS.disable_memory_monitoring,
            gpu: !ARGS.disable_gpu_monitoring,
            disk: !ARGS.disable_drive_monitoring,
            net: !ARGS.disable_network_interface_monitoring,
            bat: !ARGS.disable_battery_monitoring,
        };
        let processes = !ARGS.disable_process_monitoring;
        let (tx, rx) = async_channel::bounded::<Frame>(1);
        let (go_tx, go_rx) = std::sync::mpsc::sync_channel::<()>(1);
        let want = self.want_hx.clone();
        std::thread::Builder::new()
            .name("hx-gather".into())
            .spawn(move || {
                let mut worker = Worker::new(on, processes);
                let mut n: u64 = 0;
                loop {
                    // the process analysis runs every 3rd tick while a page lists processes, every 15th for
                    // the sidebar counts otherwise
                    let every = if want.load(Ordering::Relaxed) { 3 } else { 15 };
                    let hx = n % every == 0;
                    n += 1;
                    if tx.send_blocking(worker.next(hx)).is_err() || go_rx.recv().is_err() {
                        break;
                    }
                }
            })
            .expect("could not start the gather thread");
        let weak = Rc::downgrade(self);
        glib::spawn_future_local(async move {
            while let Ok(frame) = rx.recv().await {
                let Some(w) = weak.upgrade() else {
                    break;
                };
                let first_hx = frame.hx.is_some() && w.ctx.model.borrow().hx.is_none();
                w.ctx.model.borrow_mut().set_away(!w.window.is_active());
                w.ctx.model.borrow_mut().apply(frame.dev, frame.hx);
                if first_hx {
                    demo_dialog(&w.ctx);
                }
                w.sidebar.update(&w.ctx.model.borrow());
                if !is_hidden(w.window.upcast_ref()) {
                    w.update_shown();
                }
                let total = SETTINGS.refresh_speed().ui_refresh_interval()
                    * background_factor(w.window.upcast_ref());
                drop(w);
                let gather = 0.2;
                glib::timeout_future(Duration::from_secs_f32((total - gather).max(0.1))).await;
                if go_tx.send(()).is_err() {
                    break;
                }
                glib::timeout_future(Duration::from_secs_f32(gather)).await;
            }
        });
    }

    pub fn ctx(&self) -> Rc<Ctx> {
        self.ctx.clone()
    }

    pub fn present(&self) {
        self.window.present();
        // the search pill must not take focus at launch
        let w = self.window.clone();
        kit::idle(move || GtkWindowExt::set_focus(&w, None::<&gtk::Widget>));
    }
}

/// HX_TOP_DIALOG_DEMO=kill|about opens that dialog once data is in, for screenshots; it is never answered
fn demo_dialog(ctx: &Rc<Ctx>) {
    let Ok(which) = std::env::var("HX_TOP_DIALOG_DEMO") else {
        return;
    };
    let Some(h) = ctx.model.borrow().hx.clone() else {
        return;
    };
    match which.as_str() {
        "kill" => {
            let safe = crate::ui::pages::overview::safe_problems(&h.problems);
            let mut pids: Vec<i32> = safe
                .iter()
                .flat_map(|p| p.end_pids.iter().copied())
                .collect();
            if pids.is_empty() {
                pids = h
                    .problems
                    .iter()
                    .flat_map(|p| p.end_pids.iter().copied())
                    .take(3)
                    .collect();
            }
            crate::ui::dialogs::confirm_kill(ctx, &h.analysis, &pids, "都标着可以关");
        }
        "about" => crate::ui::dialogs::about(ctx),
        _ => {}
    }
}

type HeaderParts = (
    gtk::WindowHandle,
    gtk::Label,
    gtk::Label,
    gtk::Label,
    gtk::Box,
    gtk::Entry,
);

fn header() -> HeaderParts {
    let row = hbox(16, &[]);
    row.set_margin_end(96);
    row.set_margin_bottom(18);
    let left = vbox(8, &[]);
    let kick = label("", &["kick", "round"]);
    left.append(&kick);
    let ttl = hbox(12, &[]);
    let title = label("", &["ttl"]);
    title.set_valign(gtk::Align::Center);
    ttl.append(&title);
    let extra = hbox(0, &[]);
    extra.set_valign(gtk::Align::Center);
    extra.set_margin_start(4);
    ttl.append(&extra);
    let desc = label("", &["desc"]);
    desc.set_valign(gtk::Align::Center);
    desc.set_margin_top(4);
    ttl.append(&desc);
    left.append(&ttl);
    row.append(&left);
    row.append(&kit::spacer());
    let sb = hbox(8, &["search"]);
    sb.set_valign(gtk::Align::Center);
    sb.append(&kit::glyph(Glyph::Search, 15));
    let search = gtk::Entry::new();
    search.set_placeholder_text(Some("搜索进程, 端口, 项目"));
    search.set_has_frame(false);
    search.set_hexpand(true);
    sb.append(&search);
    let kbd = hbox(3, &[]);
    kbd.set_valign(gtk::Align::Center);
    kbd.append(&label("ctrl", &["kbd", "mono"]));
    kbd.append(&label("K", &["kbd", "mono"]));
    sb.append(&kbd);
    row.append(&sb);
    let handle = gtk::WindowHandle::new();
    handle.set_child(Some(&row));
    (handle, kick, title, desc, extra, search)
}
