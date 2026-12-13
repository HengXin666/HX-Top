//! What every page reads: the latest frame, the series history, the mood, and the actions pages may ask for

use std::cell::{Cell, RefCell};
use std::rc::Rc;
use std::time::Instant;

use crate::hx::devices::Devices;
use crate::hx::frame::HxData;
use crate::hx::machine::Machine;
use crate::ui::chart::{self, History};
use crate::ui::mascot::Mood;

pub struct Model {
    pub dev: Devices,
    pub hx: Option<Rc<HxData>>,
    pub hist: History,
    pub machine: Machine,
    pub mood: Mood,
    pub busy_since: Option<Instant>,
    /// Since when the window has been in the background
    pub away_since: Option<Instant>,
    pub ticks: u64,
    /// Bumped with every new process analysis, so pages skip work when it did not change
    pub hx_gen: u64,
}

impl Default for Model {
    fn default() -> Self {
        Self::new()
    }
}

impl Model {
    pub fn new() -> Self {
        Self {
            dev: Devices::default(),
            hx: None,
            hist: History::default(),
            machine: Machine::read(),
            mood: Mood::Sleep,
            busy_since: None,
            away_since: None,
            ticks: 0,
            hx_gen: 0,
        }
    }

    /// Note whether the window is in the background; the mascot falls asleep after a minute of it
    pub fn set_away(&mut self, away: bool) {
        self.away_since = match (away, self.away_since) {
            (true, None) => Some(Instant::now()),
            (true, s) => s,
            (false, _) => None,
        };
    }

    /// Store a frame: series for every device, CPU busy tracking, the mood
    pub fn apply(&mut self, dev: Devices, hx: Option<HxData>) {
        let h = &self.hist;
        if let Some(c) = &dev.cpu {
            chart::push(h, "cpu", c.total * 100.0);
        }
        if let Some(m) = &dev.mem {
            chart::push(h, "mem", m.used() as f64 / m.total.max(1) as f64 * 100.0);
            chart::push(
                h,
                "swap",
                m.swap_used() as f64 / m.swap_total.max(1) as f64 * 100.0,
            );
        }
        let mut busiest: Option<f64> = None;
        for g in &dev.gpus {
            let u = g.usage.unwrap_or(0.0) * 100.0;
            busiest = Some(busiest.map_or(u, |b| b.max(u)));
            chart::push(h, &format!("gpu:{}", g.id), u);
            if let (Some(used), Some(total)) = (g.vram_used, g.vram_total) {
                chart::push(
                    h,
                    &format!("vram:{}", g.id),
                    used as f64 / total.max(1) as f64 * 100.0,
                );
            }
            chart::push(h, &format!("gtemp:{}", g.id), g.temp.unwrap_or(0.0));
            chart::push(h, &format!("gpow:{}", g.id), g.power.unwrap_or(0.0));
        }
        if let Some(b) = busiest {
            chart::push(h, "gpu", b);
        }
        for d in &dev.disks {
            chart::push(h, &format!("dr:{}", d.id), d.a);
            chart::push(h, &format!("dw:{}", d.id), d.b);
        }
        let (mut rx, mut tx) = (0.0, 0.0);
        for n in &dev.nics {
            chart::push(h, &format!("rx:{}", n.id), n.a);
            chart::push(h, &format!("tx:{}", n.id), n.b);
            rx += n.a;
            tx += n.b;
        }
        chart::push(h, "rx", rx);
        chart::push(h, "tx", tx);
        for b in &dev.bats {
            chart::push(h, &format!("bat:{}", b.id), b.charge.unwrap_or(0.0) * 100.0);
        }
        let busy = dev.cpu.as_ref().is_some_and(|c| c.total > 0.8);
        self.busy_since = match (busy, self.busy_since) {
            (true, None) => Some(Instant::now()),
            (true, s) => s,
            (false, _) => None,
        };
        let sustained = self.busy_since.is_some_and(|t| t.elapsed().as_secs() >= 10);
        if let Some(hx) = hx {
            self.hx = Some(Rc::new(hx));
            self.hx_gen += 1;
        }
        let away = self.away_since.is_some_and(|t| t.elapsed().as_secs() >= 60);
        self.mood = crate::ui::mascot::mood(self.hx.as_deref(), &dev, sustained, away);
        self.dev = dev;
        self.ticks += 1;
    }

    pub fn home_fs(&self) -> Option<&crate::hx::storage::mounts::Filesystem> {
        let home = crate::hx::storage::home()?;
        crate::hx::storage::mounts::containing(&self.dev.fs, &home)
    }
}

/// What a page can ask the window for
type Hook<T> = RefCell<Option<Rc<T>>>;

pub struct Ctx {
    pub model: Rc<RefCell<Model>>,
    pub overlay: gtk::Overlay,
    pub window: gtk::Window,
    navigate: Hook<dyn Fn(&str)>,
    refresh: Hook<dyn Fn()>,
    pub dialog_open: Cell<bool>,
}

impl Ctx {
    pub fn new(model: Rc<RefCell<Model>>, overlay: gtk::Overlay, window: gtk::Window) -> Rc<Self> {
        Rc::new(Self {
            model,
            overlay,
            window,
            navigate: RefCell::new(None),
            refresh: RefCell::new(None),
            dialog_open: Cell::new(false),
        })
    }

    pub fn set_navigate(&self, f: Rc<dyn Fn(&str)>) {
        *self.navigate.borrow_mut() = Some(f);
    }

    pub fn set_refresh(&self, f: Rc<dyn Fn()>) {
        *self.refresh.borrow_mut() = Some(f);
    }

    pub fn go(&self, page: &str) {
        let f = self.navigate.borrow().clone();
        if let Some(f) = f {
            f(page);
        }
    }

    /// Rebuild the shown page from the current model, after an action changed things
    pub fn refresh(&self) {
        let f = self.refresh.borrow().clone();
        if let Some(f) = f {
            f();
        }
    }

    pub fn toast(&self, text: &str) {
        crate::ui::dialogs::toast(self, text);
    }
}
