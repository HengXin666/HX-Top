//! Feeds the Problems and Origins pages; gathers only while one of them is on screen

use std::collections::BTreeMap;
use std::rc::Rc;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant};

use adw::prelude::*;
use adw::subclass::prelude::*;
use gtk::gdk;
use gtk::glib::{self, timeout_future};
use log::debug;

use crate::hx::collector::Collector;
use crate::hx::origin::RepoCache;
use crate::hx::problems::{self, CrashGroup};
use crate::hx::{Analysis, ports};
use crate::ui::pages::hx_overview::Overview;
use crate::ui::pages::hx_page::{HxPageKind, ResHxPage};
use crate::ui::pages::hx_render::{self, HxData};
use crate::ui::window::MainWindow;
use crate::utils::settings::SETTINGS;

/// How often the loop wakes to check whether a page is shown and due
const TICK: Duration = Duration::from_millis(500);
/// Whether the upstream Apps or Processes page is on screen; the window skips their process data otherwise
static UPSTREAM_PROCESSES_WANTED: AtomicBool = AtomicBool::new(false);

pub fn upstream_processes_wanted() -> bool {
    UPSTREAM_PROCESSES_WANTED.load(Ordering::Relaxed)
}

const PORTS_EVERY: Duration = Duration::from_secs(30);
const CRASHES_EVERY: Duration = Duration::from_secs(60);

/// Minimized, or suspended by the compositor (fully covered or on another workspace)
pub fn is_hidden(w: &gtk::Window) -> bool {
    w.is_suspended()
        || w.surface()
            .and_downcast::<gdk::Toplevel>()
            .is_some_and(|t| t.state().contains(gdk::ToplevelState::MINIMIZED))
}

/// Refresh slows down when the window is in the background and stops when it is minimized
pub fn background_factor(window: &impl IsA<gtk::Window>) -> f32 {
    let w = window.as_ref();
    if is_hidden(w) {
        10.0
    } else if !w.is_active() {
        3.0
    } else {
        1.0
    }
}

#[derive(Default)]
struct Worker {
    collector: Option<Collector>,
    repos: RepoCache,
    ports: BTreeMap<i32, Vec<u16>>,
    ports_at: Option<Instant>,
    crashes: Vec<CrashGroup>,
    crashes_at: Option<Instant>,
}

impl Worker {
    fn gather(&mut self, with_crashes: bool) -> HxData {
        let collector = self.collector.get_or_insert_with(|| {
            // a first sample so CPU rates exist on the very first render
            let mut c = Collector::new();
            c.sample();
            std::thread::sleep(Duration::from_millis(500));
            c
        });
        let snap = collector.sample();
        if self.ports_at.is_none_or(|t| t.elapsed() >= PORTS_EVERY) {
            let own = snap
                .procs
                .values()
                .filter(|p| p.info.uid == snap.own_uid)
                .map(|p| p.info.pid);
            self.ports = ports::ports_by_pid(own);
            self.ports_at = Some(Instant::now());
        }
        if with_crashes && self.crashes_at.is_none_or(|t| t.elapsed() >= CRASHES_EVERY) {
            self.crashes = problems::read_crashes();
            self.crashes_at = Some(Instant::now());
        }
        let analysis = Analysis::with_ports(snap, &mut self.repos, self.ports.clone());
        let found = problems::detect(&analysis.snap, &analysis.attrs, &self.crashes);
        HxData {
            analysis,
            problems: found,
        }
    }
}

#[derive(Default, Clone, Copy)]
struct FrameStats {
    start: i64,
    last: i64,
    frames: u32,
    worst_gap: i64,
    slow: u32,
    layout_started: i64,
    paint_started: i64,
    worst_layout: i64,
    worst_paint: i64,
    /// longest the main loop was busy, seen as a late 5 ms timer
    worst_stall: i64,
    stalls: u32,
}

/// With HX_TOP_FRAME_STATS set, print frame pacing every 5 s: fps, the worst gap between frames,
/// and the worst layout and paint phase, so a slow frame can be told apart from a blocked main loop
fn frame_stats(window: &MainWindow) {
    if std::env::var_os("HX_TOP_FRAME_STATS").is_none() {
        return;
    }
    let stats = Rc::new(std::cell::Cell::new(FrameStats::default()));
    let now = || glib::monotonic_time();
    // a frame gap with an idle main loop is the compositor's; with a stall it is ours
    let s = stats.clone();
    let mut expected = now() + 5_000;
    glib::timeout_add_local(Duration::from_millis(5), move || {
        let t = now();
        let late = t - expected;
        let mut v = s.get();
        v.worst_stall = v.worst_stall.max(late);
        v.stalls += u32::from(late > 20_000);
        s.set(v);
        expected = t + 5_000;
        glib::ControlFlow::Continue
    });
    window.connect_realize(glib::clone!(
        #[strong]
        stats,
        move |w| {
            let Some(clock) = w.frame_clock() else {
                return;
            };
            let s = stats.clone();
            clock.connect_layout(move |_| {
                let mut v = s.get();
                v.layout_started = now();
                s.set(v);
            });
            let s = stats.clone();
            clock.connect_paint(move |_| {
                let mut v = s.get();
                v.paint_started = now();
                v.worst_layout = v.worst_layout.max(v.paint_started - v.layout_started);
                s.set(v);
            });
            let s = stats.clone();
            clock.connect_after_paint(move |_| {
                let mut v = s.get();
                v.worst_paint = v.worst_paint.max(now() - v.paint_started);
                s.set(v);
            });
        }
    ));
    window.add_tick_callback(move |_, clock| {
        let t = clock.frame_time();
        let mut v = stats.get();
        if v.last > 0 {
            let gap = t - v.last;
            v.worst_gap = v.worst_gap.max(gap);
            v.slow += u32::from(gap > 25_000);
        } else {
            v.start = t;
        }
        v.last = t;
        v.frames += 1;
        if t - v.start >= 5_000_000 {
            let secs = (t - v.start) as f64 / 1e6;
            eprintln!(
                "frame-stats fps={:.1} worst_gap_ms={:.1} gaps_over_25ms={} frames={} worst_layout_ms={:.1} worst_paint_ms={:.1} worst_stall_ms={:.1} stalls_over_20ms={}",
                f64::from(v.frames) / secs,
                v.worst_gap as f64 / 1e3,
                v.slow,
                v.frames,
                v.worst_layout as f64 / 1e3,
                v.worst_paint as f64 / 1e3,
                v.worst_stall as f64 / 1e3,
                v.stalls
            );
            v = FrameStats {
                start: t,
                last: t,
                layout_started: v.layout_started,
                paint_started: v.paint_started,
                ..FrameStats::default()
            };
            stats.set(v);
            return glib::ControlFlow::Continue;
        }
        stats.set(v);
        glib::ControlFlow::Continue
    });
}

/// The overview page when it is the one on screen
pub fn visible_overview(window: &MainWindow) -> Option<Rc<Overview>> {
    let page = window.get_selected_page()?.downcast::<ResHxPage>().ok()?;
    (page.kind() == HxPageKind::Overview && !is_hidden(window.upcast_ref()))
        .then(|| page.overview())
        .flatten()
}

/// Switch the main stack and sidebar to the page with this tab id
pub fn show_tab(window: &MainWindow, tab_id: &str) {
    let imp = window.imp();
    for page in imp.content_stack.pages().iter::<gtk::StackPage>().flatten() {
        let Ok(toolbar) = page.child().downcast::<adw::ToolbarView>() else {
            continue;
        };
        let id = toolbar
            .content()
            .map(|c| c.property::<glib::GString>("tab_id"))
            .unwrap_or_default();
        if id == tab_id {
            imp.content_stack.set_visible_child(&toolbar);
            imp.resources_sidebar
                .set_selected_list_item_by_tab_id(tab_id);
            return;
        }
    }
}

/// The search pill on any page but Processes opens Processes with the typed text
pub fn route_search(window: &MainWindow, from_tab: &str, text: &str) {
    let imp = window.imp();
    let mut target: Option<(adw::ToolbarView, ResHxPage)> = None;
    for page in imp.content_stack.pages().iter::<gtk::StackPage>().flatten() {
        let Ok(toolbar) = page.child().downcast::<adw::ToolbarView>() else {
            continue;
        };
        if let Some(p) = toolbar.content().and_downcast::<ResHxPage>() {
            if p.kind() == HxPageKind::Processes {
                target = Some((toolbar, p));
            }
        }
    }
    let Some((toolbar, page)) = target else {
        return;
    };
    if from_tab == HxPageKind::Processes.tab_id() {
        if let Some(v) = page.procs() {
            v.set_query(text);
        }
        return;
    }
    if text.is_empty() {
        return;
    }
    show_tab(window, HxPageKind::Processes.tab_id());
    if let Some(entry) = crate::ui::hx_chrome::search_entry(toolbar.upcast_ref()) {
        entry.set_text(text);
        entry.grab_focus();
        entry.set_position(-1);
    }
}

pub fn install(window: &MainWindow) {
    frame_stats(window);
    let overview = ResHxPage::new(HxPageKind::Overview);
    let problems = ResHxPage::new(HxPageKind::Problems);
    let origins = ResHxPage::new(HxPageKind::Origins);
    let processes = ResHxPage::new(HxPageKind::Processes);
    // the Storage page runs nothing until its scan button is pressed
    let storage = ResHxPage::new(HxPageKind::Storage);
    window.add_page(&overview, HxPageKind::Overview.title(), "");
    window.add_page(&problems, HxPageKind::Problems.title(), "");
    window.add_page(&origins, HxPageKind::Origins.title(), "");
    window.add_page(&processes, HxPageKind::Processes.title(), "");
    window.add_page(&storage, HxPageKind::Storage.title(), "");
    if let Some(o) = overview.overview() {
        let weak = window.downgrade();
        o.connect_more(move || {
            if let Some(window) = weak.upgrade() {
                show_tab(&window, HxPageKind::Problems.tab_id());
            }
        });
    }

    let worker = Arc::new(Mutex::new(Worker::default()));
    let weak = window.downgrade();
    glib::spawn_future_local(async move {
        let mut last: Option<(ResHxPage, Instant)> = None;
        loop {
            timeout_future(TICK).await;
            let Some(window) = weak.upgrade() else {
                break;
            };
            let base = SETTINGS.refresh_speed().ui_refresh_interval().max(1.0) * 3.0;
            let interval = Duration::from_secs_f32(base * background_factor(&window));
            let selected = window.get_selected_page();
            let tab = selected
                .as_ref()
                .map(|w| w.property::<glib::GString>("tab_id"));
            UPSTREAM_PROCESSES_WANTED.store(
                tab.as_deref().is_some_and(|t| {
                    t == crate::ui::pages::applications::TAB_ID
                        || t == crate::ui::pages::processes::TAB_ID
                }),
                Ordering::Relaxed,
            );
            let visible = selected
                .and_downcast::<ResHxPage>()
                .filter(|p| *p == overview || *p == problems || *p == origins || *p == processes);
            let paused = is_hidden(window.upcast_ref());
            drop(window);

            let Some(page) = visible.filter(|_| !paused) else {
                continue;
            };
            let due = match &last {
                Some((prev, at)) => *prev != page || at.elapsed() >= interval,
                None => true,
            };
            if !due {
                continue;
            }
            last = Some((page.clone(), Instant::now()));
            let worker = worker.clone();
            let with_crashes = !matches!(page.kind(), HxPageKind::Origins | HxPageKind::Processes);
            let data = gtk::gio::spawn_blocking(move || {
                worker.lock().map(|mut w| w.gather(with_crashes)).ok()
            })
            .await
            .ok()
            .flatten();
            if let Some(data) = data {
                let started = Instant::now();
                let n = data.problems.len();
                hx_render::render(&page, Rc::new(data));
                // pages that skip the crash log would report a smaller count
                if let Some(window) = weak.upgrade().filter(|_| with_crashes) {
                    window.imp().resources_sidebar.set_info(
                        HxPageKind::Problems.tab_id(),
                        n.to_string(),
                        String::new(),
                    );
                }
                debug!("hx render {:?} took {:.2?}", page.kind(), started.elapsed());
            }
        }
    });
}
