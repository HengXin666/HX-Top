//! Topi, the mascot: which mood the app is in and her pictures, decoded only when shown and cached

use std::cell::RefCell;
use std::collections::HashMap;

use gtk::{gdk, gdk_pixbuf};

use crate::hx::devices::Devices;
use crate::hx::frame::HxData;

#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub enum Mood {
    Idle,
    Busy,
    Happy,
    Worried,
    Sleep,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub enum Crop {
    Bust,
    Peek,
    Head,
}

impl Mood {
    fn key(self) -> &'static str {
        match self {
            Mood::Idle => "idle",
            Mood::Busy => "busy",
            Mood::Happy => "happy",
            Mood::Worried => "worried",
            Mood::Sleep => "sleep",
        }
    }
}

/// The worst current state: problems or a nearly full filesystem, then sustained CPU, else all clear
pub fn mood(hx: Option<&HxData>, dev: &Devices, cpu_busy: bool) -> Mood {
    let full = dev.fs.iter().any(|f| f.is_full());
    match hx {
        None if dev.cpu.is_none() => Mood::Sleep,
        Some(h) if !h.problems.is_empty() => Mood::Worried,
        _ if full => Mood::Worried,
        _ if cpu_busy => Mood::Busy,
        None => Mood::Idle,
        Some(_) => Mood::Happy,
    }
}

thread_local! {
    static CACHE: RefCell<HashMap<(Mood, Crop, i32), gdk::Texture>> = RefCell::new(HashMap::new());
}

fn texture(m: Mood, c: Crop, px: i32) -> Option<gdk::Texture> {
    if let Some(t) = CACHE.with(|cache| cache.borrow().get(&(m, c, px)).cloned()) {
        return Some(t);
    }
    let suffix = match c {
        Crop::Bust => "",
        Crop::Peek => "-peek",
        Crop::Head => "-head",
    };
    let path = format!("/com/hengxin666/HXTop/mascot/topi-{}{suffix}.svg", m.key());
    // decoded at twice the shown size so it stays sharp on HiDPI
    let pb = gdk_pixbuf::Pixbuf::from_resource_at_scale(&path, px * 2, px * 2, true).ok()?;
    #[allow(deprecated)]
    let t = gdk::Texture::for_pixbuf(&pb);
    CACHE.with(|cache| cache.borrow_mut().insert((m, c, px), t.clone()));
    Some(t)
}

/// A picture of Topi that fits a `px` square
pub struct Topi {
    pub image: gtk::Image,
    crop: Crop,
    px: i32,
    shown: std::cell::Cell<Option<Mood>>,
}

impl Topi {
    pub fn new(m: Mood, crop: Crop, px: i32) -> Self {
        let image = gtk::Image::new();
        image.set_pixel_size(px);
        let t = Self {
            image,
            crop,
            px,
            shown: std::cell::Cell::new(None),
        };
        t.set(m);
        t
    }

    pub fn set(&self, m: Mood) {
        if self.shown.get() == Some(m) {
            return;
        }
        self.shown.set(Some(m));
        if let Some(t) = texture(m, self.crop, self.px) {
            self.image.set_paintable(Some(&t));
        }
    }
}
