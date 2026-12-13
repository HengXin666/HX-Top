//! The update dialogs: offer, download with steps, done with restart; network and disk work run off the main thread

use std::path::PathBuf;
use std::rc::Rc;
use std::time::Instant;

use adw::prelude::*;
use gtk::{gio, glib};

use crate::hx::format::bytes;
use crate::hx::update::{self, Check, Install, Release, State};
use crate::ui::dialogs::{self, Dialog};
use crate::ui::kit::{self, Glyph, hbox, label, set};
use crate::ui::mascot::Mood;
use crate::ui::model::Ctx;

const KICK: &str = "UPDATE · アップデート";

pub fn auto_enabled() -> bool {
    State::load().auto
}

pub fn set_auto(on: bool) {
    let mut s = State::load();
    s.auto = on;
    s.save();
}

fn record_check() {
    let mut s = State::load();
    s.last = update::now();
    s.save();
}

/// From the about dialog: always answers, including "up to date" and "managed by the package manager"
pub fn check_now(ctx: &Rc<Ctx>) {
    if let Some(msg) = Install::detect().managed_by() {
        dialogs::message(ctx, Mood::Idle, KICK, "检查更新", msg);
        return;
    }
    let ctx = ctx.clone();
    glib::spawn_future_local(async move {
        let result = gio::spawn_blocking(|| update::check(crate::config::VERSION)).await;
        record_check();
        match result {
            Ok(Ok(c)) if c.update_available => offer(&ctx, c),
            Ok(Ok(c)) => {
                let latest = c.latest.map(|r| r.version).unwrap_or_default();
                let body = format!("当前 {} (最新发布 {latest})", c.current);
                dialogs::message(&ctx, Mood::Happy, KICK, "已是最新版本", &body);
            }
            Ok(Err(e)) => dialogs::message(&ctx, Mood::Worried, KICK, "检查更新失败", &e),
            Err(_) => dialogs::message(
                &ctx,
                Mood::Worried,
                KICK,
                "检查更新失败",
                "检查线程意外退出",
            ),
        }
    });
}

/// At launch: only as an AppImage, at most once a day, silent unless a newer release exists
pub fn check_on_launch(ctx: &Rc<Ctx>) {
    if demo(ctx).is_some() {
        return;
    }
    if !matches!(Install::detect(), Install::AppImage(_)) || !State::load().due(update::now()) {
        return;
    }
    let ctx = ctx.clone();
    glib::spawn_future_local(async move {
        let result = gio::spawn_blocking(|| update::check(crate::config::VERSION)).await;
        record_check();
        if let Ok(Ok(c)) = result {
            if c.update_available {
                offer(&ctx, c);
            }
        }
    });
}

/// HX_TOP_UPDATE_DEMO=available|downloading|done opens a dialog with a made-up release, for screenshots
fn demo(ctx: &Rc<Ctx>) -> Option<()> {
    let which = std::env::var("HX_TOP_UPDATE_DEMO").ok()?;
    let release = Release {
        tag: "v9.9.9".into(),
        version: "9.9.9".into(),
        asset: "HX-Top-9.9.9-x86_64.AppImage".into(),
        url: String::new(),
        size: 31 << 20,
        sha1: String::new(),
        page: update::RELEASES.into(),
    };
    let path = PathBuf::from("/tmp/HX-Top-demo.AppImage");
    match which.as_str() {
        "available" => offer_dialog(ctx, crate::config::VERSION, release, path),
        "downloading" => {
            let p = progress_dialog(ctx, &release);
            p.show(14 << 20, 31 << 20, 3.1 * 1048576.0);
        }
        "done" => done_dialog(ctx, &release, path),
        _ => {}
    }
    Some(())
}

fn offer(ctx: &Rc<Ctx>, c: Check) {
    let (Some(release), Install::AppImage(path)) = (c.latest, c.install) else {
        return;
    };
    offer_dialog(ctx, &c.current, release, path);
}

fn step_row(done: usize, cur: Option<usize>) -> gtk::Box {
    let row = hbox(6, &["steps"]);
    for (i, name) in ["找到新版本", "下载", "按 SHA-1 校验", "替换文件"]
        .iter()
        .enumerate()
    {
        let s = hbox(4, &["step"]);
        if i < done {
            s.add_css_class("done");
            let g = kit::glyph(Glyph::Check, 12);
            g.add_css_class("pk");
            s.append(&g);
        } else if cur == Some(i) {
            s.add_css_class("cur");
        }
        let l = label(name, &[]);
        l.set_valign(gtk::Align::Center);
        s.append(&l);
        row.append(&s);
    }
    row
}

fn offer_dialog(ctx: &Rc<Ctx>, current: &str, release: Release, path: PathBuf) {
    let d = dialogs::open(
        ctx,
        Mood::Idle,
        460,
        KICK,
        &format!("HX-Top {} 可以更新了", release.version),
        &format!("现在是 {current} · 从 GitHub Releases 下载, 替换当前这个 AppImage"),
    );
    d.body.append(&label("这次会做的事", &["dlg-sub"]));
    for line in [
        format!("下载 {} ({})", release.asset, bytes(release.size)),
        "按 SHA-1 校验, 确认是 AppImage 后才替换, 保留文件权限".to_string(),
        format!(
            "更新内容见发布页 {}",
            release.page.trim_start_matches("https://")
        ),
    ] {
        let r = hbox(8, &["note"]);
        r.append(&label("•", &["note-dot"]));
        let l = kit::elabel(&line, &[]);
        l.set_wrap(true);
        l.set_ellipsize(gtk::pango::EllipsizeMode::None);
        r.append(&l);
        d.body.append(&r);
    }
    let auto = gtk::CheckButton::with_label("启动时检查更新");
    auto.add_css_class("cb");
    auto.add_css_class("t2");
    auto.set_margin_top(16);
    auto.set_active(auto_enabled());
    auto.connect_toggled(|b| set_auto(b.is_active()));
    d.body.append(&auto);
    let later = kit::btn("以后再说", &["gh"]);
    let go = kit::glyph_btn(Glyph::Down, "下载并更新", &["pri"]);
    d.acts.append(&later);
    d.acts.append(&go);
    let dd = d.clone();
    later.connect_clicked(move |_| dd.close());
    let c = ctx.clone();
    let dd = d.clone();
    go.connect_clicked(move |_| {
        dd.close();
        download(&c, release.clone(), path.clone());
    });
}

struct Progress {
    dialog: Rc<Dialog>,
    pct: gtk::Label,
    detail: gtk::Label,
    bar: gtk::ProgressBar,
}

impl Progress {
    fn show(&self, done: u64, total: u64, speed: f64) {
        let f = done as f64 / total.max(1) as f64;
        set(&self.pct, &format!("{:.0}", f * 100.0));
        let left = if speed > 0.0 {
            format!(
                " · 还要 {:.0} 秒",
                total.saturating_sub(done) as f64 / speed
            )
        } else {
            String::new()
        };
        set(
            &self.detail,
            &format!(
                "{:.1} / {:.1} MB · {:.1} MB/s{left}",
                done as f64 / 1048576.0,
                total as f64 / 1048576.0,
                speed / 1048576.0
            ),
        );
        self.bar.set_fraction(f);
    }
}

fn progress_dialog(ctx: &Rc<Ctx>, release: &Release) -> Progress {
    let d = dialogs::open(
        ctx,
        Mood::Busy,
        460,
        KICK,
        &format!("正在下载 {}", release.version),
        "下载完才替换; 中途失败, 现在的版本不受影响",
    );
    let top = hbox(0, &[]);
    top.set_margin_top(20);
    let pct = label("0", &["huge", "round"]);
    top.append(&pct);
    let unit = label("%", &["big-u"]);
    unit.set_valign(gtk::Align::End);
    unit.set_margin_bottom(5);
    top.append(&unit);
    top.append(&kit::spacer());
    let detail = label("", &["mono", "fs12", "t2"]);
    detail.set_valign(gtk::Align::End);
    detail.set_margin_bottom(5);
    top.append(&detail);
    d.body.append(&top);
    let bar = gtk::ProgressBar::new();
    bar.add_css_class("thick");
    bar.set_margin_top(8);
    d.body.append(&bar);
    d.body.append(&step_row(1, Some(1)));
    let hide = kit::btn("收起, 在后台下载", &["gh"]);
    d.acts.append(&hide);
    let dd = d.clone();
    hide.connect_clicked(move |_| dd.close());
    Progress {
        dialog: d,
        pct,
        detail,
        bar,
    }
}

fn download(ctx: &Rc<Ctx>, release: Release, path: PathBuf) {
    let p = progress_dialog(ctx, &release);
    let (tx, rx) = async_channel::unbounded::<(u64, u64)>();
    let target = path.clone();
    let rel = release.clone();
    let job = gio::spawn_blocking(move || {
        update::install(&rel, &target, &|done, total| {
            let _ = tx.send_blocking((done, total));
        })
    });
    let ctx = ctx.clone();
    glib::spawn_future_local(async move {
        let started = Instant::now();
        let pump = async {
            while let Ok((done, total)) = rx.recv().await {
                let speed = done as f64 / started.elapsed().as_secs_f64().max(0.2);
                p.show(done, total, speed);
            }
        };
        pump.await;
        let result = job.await;
        p.dialog.close();
        match result {
            Ok(Ok(())) => done_dialog(&ctx, &release, path),
            Ok(Err(e)) => dialogs::message(&ctx, Mood::Worried, KICK, "更新失败", &e),
            Err(_) => dialogs::message(&ctx, Mood::Worried, KICK, "更新失败", "下载线程意外退出"),
        }
    });
}

fn done_dialog(ctx: &Rc<Ctx>, release: &Release, path: PathBuf) {
    let d = dialogs::open(
        ctx,
        Mood::Happy,
        460,
        KICK,
        &format!("已更新到 {}", release.version),
        "新文件已经校验并替换, 重启 HX-Top 后生效",
    );
    let steps = step_row(4, None);
    steps.set_margin_top(20);
    d.body.append(&steps);
    let later = kit::btn("稍后", &["gh"]);
    let restart = kit::glyph_btn(Glyph::Refresh, "立即重启", &["pri"]);
    d.acts.append(&later);
    d.acts.append(&restart);
    let dd = d.clone();
    later.connect_clicked(move |_| dd.close());
    let c = ctx.clone();
    restart.connect_clicked(move |_| {
        let mut cmd = std::process::Command::new(&path);
        // the new copy mounts its own AppDir; drop the old one's paths
        for var in ["APPDIR", "APPIMAGE", "ARGV0", "OWD", "LD_LIBRARY_PATH"] {
            cmd.env_remove(var);
        }
        match cmd.spawn() {
            Ok(_) => {
                if let Some(app) = c.window.application() {
                    c.window.close();
                    app.quit();
                }
            }
            Err(e) => dialogs::message(&c, Mood::Worried, KICK, "重启失败", &e.to_string()),
        }
    });
}
