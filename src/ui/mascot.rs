//! The 看板娘 (the HXLoLi blog mascot): which mood the app is in and her pictures, decoded only when shown and cached

use std::cell::RefCell;
use std::collections::HashMap;

use gtk::{gdk, gdk_pixbuf};

use crate::hx::devices::Devices;
use crate::hx::frame::HxData;

#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub enum Mood {
    /// normal
    Idle,
    /// high load, downloading
    Busy,
    /// all clear, done
    Happy,
    /// protected or refused, something failed
    Annoyed,
    /// problems open, a disk nearly full, asking to confirm
    Worried,
    /// in the background for a while, no data yet
    Sleep,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub enum Crop {
    /// the whole bust, about 0.7 as wide as tall
    Bust,
    /// head and shoulders peeking over a dialog edge
    Peek,
    /// a square around the face, for the avatar
    Head,
}

impl Mood {
    fn key(self) -> &'static str {
        match self {
            Mood::Idle => "idle",
            Mood::Busy => "busy",
            Mood::Happy => "happy",
            Mood::Annoyed => "annoyed",
            Mood::Worried => "worried",
            Mood::Sleep => "sleep",
        }
    }
}

/// The worst current state: problems or a nearly full filesystem, then sustained CPU, else all clear.
/// `away` is true once the window has been in the background for a while
pub fn mood(hx: Option<&HxData>, dev: &Devices, cpu_busy: bool, away: bool) -> Mood {
    let full = dev.fs.iter().any(|f| f.is_full());
    match hx {
        None if dev.cpu.is_none() => Mood::Sleep,
        _ if away => Mood::Sleep,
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
    let (suffix, native) = match c {
        Crop::Bust => ("", 400),
        Crop::Peek | Crop::Head => ("-head", 224),
    };
    let path = format!("/com/hengxin666/HXTop/mascot/{}{suffix}.png", m.key());
    // decoded at twice the shown size so it stays sharp on HiDPI, never above the stored size
    let size = (px * 2).min(native);
    let pb = gdk_pixbuf::Pixbuf::from_resource_at_scale(&path, size, size, true).ok()?;
    #[allow(deprecated)]
    let t = gdk::Texture::for_pixbuf(&pb);
    CACHE.with(|cache| cache.borrow_mut().insert((m, c, px), t.clone()));
    Some(t)
}

/// A picture of the mascot that fits a `px` square
pub struct Mascot {
    pub image: gtk::Image,
    crop: Crop,
    px: i32,
    shown: std::cell::Cell<Option<Mood>>,
}

impl Mascot {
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
