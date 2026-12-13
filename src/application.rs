//! The GTK application: one window, the about and quit actions, the launch update check

use std::cell::RefCell;
use std::rc::Rc;

use adw::prelude::*;
use gtk::{gio, glib};
use log::{info, trace};

use crate::config::{APP_ID, PKGDATADIR, PROFILE, VERSION};
use crate::ui::window::Window;

pub struct Application {
    app: adw::Application,
}

impl Default for Application {
    fn default() -> Self {
        Self::new()
    }
}

impl Application {
    pub fn new() -> Self {
        trace!("Creating Application");
        let app = adw::Application::builder()
            .application_id(APP_ID)
            .flags(gio::ApplicationFlags::empty())
            .resource_base_path("/com/hengxin666/HXTop/")
            .build();
        let window: Rc<RefCell<Option<Rc<Window>>>> = Rc::default();
        app.connect_startup(|app| {
            gtk::Window::set_default_icon_name(APP_ID);
            let quit = gio::SimpleAction::new("quit", None);
            let a = app.clone();
            quit.connect_activate(move |_, _| a.quit());
            app.add_action(&quit);
            app.set_accels_for_action("app.quit", &["<Control>q", "<Control>w"]);
        });
        app.connect_activate(move |app| {
            if let Some(w) = window.borrow().as_ref() {
                w.present();
                return;
            }
            let w = Window::new(app);
            w.present();
            let about = gio::SimpleAction::new("about", None);
            let ctx = w.ctx();
            about.connect_activate(move |_, _| crate::ui::dialogs::about(&ctx));
            app.add_action(&about);
            app.set_accels_for_action("app.about", &["F1"]);
            crate::ui::update::check_on_launch(&w.ctx());
            *window.borrow_mut() = Some(w);
        });
        Self { app }
    }

    pub fn run(&self) -> glib::ExitCode {
        info!("HX-Top ({APP_ID})");
        info!("Version: {VERSION} ({PROFILE})");
        info!("Datadir: `{PKGDATADIR}`");
        self.app.run_with_args::<&str>(&[])
    }
}
