//! 检查更新 in the app menu and the daily launch check; network and disk work runs off the main thread

use adw::prelude::*;
use gtk::{gio, glib};

use crate::hx::update::{self, Check, Install, Release, State};

fn alert(heading: &str, body: &str) -> adw::AlertDialog {
    let d = adw::AlertDialog::new(Some(heading), Some(body));
    d.add_response("close", "好");
    d.set_default_response(Some("close"));
    d
}

/// Menu entry: always answers, including "up to date" and "updated by the package manager"
pub fn check_now(window: &gtk::Window) {
    let install = Install::detect();
    if let Some(msg) = install.managed_by() {
        alert("检查更新", msg).present(Some(window));
        return;
    }
    let window = window.clone();
    glib::spawn_future_local(async move {
        let result = gio::spawn_blocking(|| update::check(crate::config::VERSION)).await;
        record_check();
        match result {
            Ok(Ok(c)) if c.update_available => offer(&window, c).await,
            Ok(Ok(c)) => {
                let latest = c.latest.map(|r| r.version).unwrap_or_default();
                let body = format!("当前 {} (最新发布 {latest})", c.current);
                alert("已是最新版本", &body).present(Some(&window));
            }
            Ok(Err(e)) => alert("检查更新失败", &e).present(Some(&window)),
            Err(_) => alert("检查更新失败", "检查线程意外退出").present(Some(&window)),
        }
    });
}

/// Launch check: only as an AppImage, at most once a day, silent unless there is a newer release
pub fn check_on_launch(window: &gtk::Window) {
    if !matches!(Install::detect(), Install::AppImage(_)) || !State::load().due(update::now()) {
        return;
    }
    let window = window.clone();
    glib::spawn_future_local(async move {
        let result = gio::spawn_blocking(|| update::check(crate::config::VERSION)).await;
        record_check();
        if let Ok(Ok(c)) = result {
            if c.update_available {
                offer(&window, c).await;
            }
        }
    });
}

fn record_check() {
    let mut s = State::load();
    s.last = update::now();
    s.save();
}

pub fn auto_enabled() -> bool {
    State::load().auto
}

pub fn set_auto(on: bool) {
    let mut s = State::load();
    s.auto = on;
    s.save();
}

async fn offer(window: &gtk::Window, c: Check) {
    let (Some(release), Install::AppImage(path)) = (c.latest, c.install) else {
        return;
    };
    let d = adw::AlertDialog::new(
        Some(&format!("有新版本 {}", release.version)),
        Some(&format!(
            "当前 {}; 下载后替换 {}",
            c.current,
            path.display()
        )),
    );
    d.add_responses(&[("later", "以后再说"), ("update", "下载并更新")]);
    d.set_response_appearance("update", adw::ResponseAppearance::Suggested);
    d.set_default_response(Some("update"));
    d.set_close_response("later");
    if d.choose_future(Some(window)).await == "update" {
        download(window, release, path).await;
    }
}

async fn download(window: &gtk::Window, release: Release, path: std::path::PathBuf) {
    let bar = gtk::ProgressBar::new();
    bar.set_show_text(true);
    bar.set_margin_top(12);
    let d = adw::AlertDialog::new(
        Some(&format!("正在下载 {}", release.version)),
        Some(&release.asset),
    );
    d.set_extra_child(Some(&bar));
    d.set_can_close(false);
    d.present(Some(window));

    let (tx, rx) = async_channel::unbounded::<(u64, u64)>();
    let target = path.clone();
    let rel = release.clone();
    let job = gio::spawn_blocking(move || {
        update::install(&rel, &target, &|done, total| {
            let _ = tx.send_blocking((done, total));
        })
    });
    glib::spawn_future_local({
        let bar = bar.clone();
        async move {
            while let Ok((done, total)) = rx.recv().await {
                if total > 0 {
                    bar.set_fraction(done as f64 / total as f64);
                    bar.set_text(Some(&format!("{} / {} MB", done >> 20, total >> 20)));
                }
            }
        }
    });
    let result = job.await;
    d.set_can_close(true);
    d.close();
    match result {
        Ok(Ok(())) => restart_offer(window, &release, &path).await,
        Ok(Err(e)) => alert("更新失败", &e).present(Some(window)),
        Err(_) => alert("更新失败", "下载线程意外退出").present(Some(window)),
    }
}

async fn restart_offer(window: &gtk::Window, release: &Release, path: &std::path::Path) {
    let d = adw::AlertDialog::new(
        Some(&format!("已更新到 {}", release.version)),
        Some("重启后用新版本"),
    );
    d.add_responses(&[("later", "稍后"), ("restart", "现在重启")]);
    d.set_response_appearance("restart", adw::ResponseAppearance::Suggested);
    d.set_default_response(Some("restart"));
    d.set_close_response("later");
    if d.choose_future(Some(window)).await != "restart" {
        return;
    }
    let mut cmd = std::process::Command::new(path);
    // the new copy mounts its own AppDir; drop the old one's paths
    for var in ["APPDIR", "APPIMAGE", "ARGV0", "OWD", "LD_LIBRARY_PATH"] {
        cmd.env_remove(var);
    }
    match cmd.spawn() {
        Ok(_) => {
            if let Some(app) = window.application() {
                window.close();
                app.quit();
            }
        }
        Err(e) => alert("重启失败", &e.to_string()).present(Some(window)),
    }
}
