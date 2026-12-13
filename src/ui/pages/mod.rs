//! The pages on the sheet; each builds its own widgets from the shared model

pub mod apps;
pub mod detail;
pub mod device;
pub mod devices;
pub mod origins;
pub mod overview;
pub mod problems;
pub mod proc_rows;
pub mod processes;
pub mod storage;
pub mod storage_clean;

use crate::ui::model::Model;

/// Kicker, title and description shown in the sheet header
pub struct Head {
    pub kick: &'static str,
    pub title: &'static str,
    pub desc: String,
}

pub trait Page {
    fn id(&self) -> &'static str;
    fn root(&self) -> gtk::Widget;
    fn head(&self, m: &Model) -> Head;
    /// A control shown after the title (segmented box, device switch)
    fn extra(&self) -> Option<gtk::Widget> {
        None
    }
    /// Needs the process analysis every tick while shown
    fn needs_hx(&self) -> bool {
        false
    }
    fn update(&self, m: &Model);
    fn shown(&self) {}
    fn hidden(&self) {}
    fn search(&self, _q: &str) {}
}
