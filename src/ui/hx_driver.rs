//! Feeds the Problems and Origins pages; gathers only while one of them is on screen

use std::collections::BTreeMap;
use std::rc::Rc;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant};

use adw::prelude::*;
use gtk::gdk;
use gtk::glib::{self, timeout_future};

use crate::hx::collector::Collector;
use crate::hx::origin::RepoCache;
use crate::hx::problems::{self, CrashGroup};
use crate::hx::{Analysis, ports};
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

pub fn install(window: &MainWindow) {
    let problems = ResHxPage::new(HxPageKind::Problems);
    let origins = ResHxPage::new(HxPageKind::Origins);
    window.add_page(&problems, HxPageKind::Problems.title(), "");
    window.add_page(&origins, HxPageKind::Origins.title(), "");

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
                .filter(|p| *p == problems || *p == origins);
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
            let with_crashes = page.kind() == HxPageKind::Problems;
            let data = gtk::gio::spawn_blocking(move || {
                worker.lock().map(|mut w| w.gather(with_crashes)).ok()
            })
            .await
            .ok()
            .flatten();
            if let Some(data) = data {
                hx_render::render(&page, Rc::new(data));
            }
        }
    });
}
