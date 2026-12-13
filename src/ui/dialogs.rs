//! Dialogs drawn on the window: a scrim, an 18 px card and the mascot peeking over its top edge; plus toasts

use std::cell::RefCell;
use std::rc::Rc;

use adw::prelude::*;
use gtk::glib;

use crate::hx::Analysis;
use crate::hx::format::bytes;
use crate::hx::kill::{self, Target};
use crate::ui::kit::{self, Glyph, hbox, label, vbox};
use crate::ui::mascot::{Crop, Mascot, Mood};
use crate::ui::model::Ctx;

thread_local! {
    static OPEN: RefCell<Vec<gtk::Widget>> = const { RefCell::new(Vec::new()) };
}

pub struct Dialog {
    pub layer: gtk::Widget,
    pub body: gtk::Box,
    pub acts: gtk::Box,
    overlay: gtk::Overlay,
}

impl Dialog {
    pub fn close(&self) {
        close_widget(&self.overlay, &self.layer);
    }
}

fn close_widget(overlay: &gtk::Overlay, w: &gtk::Widget) {
    if w.parent().is_some() {
        overlay.remove_overlay(w);
    }
    OPEN.with(|o| o.borrow_mut().retain(|x| x != w));
}

/// Close the dialog on top; false when none is open
pub fn close_top(ctx: &Ctx) -> bool {
    let top = OPEN.with(|o| o.borrow().last().cloned());
    match top {
        Some(w) => {
            close_widget(&ctx.overlay, &w);
            true
        }
        None => false,
    }
}

/// Open a dialog of `width` px with the mascot in `mood`; fill `body` and `acts`, then it is shown
pub fn open(ctx: &Ctx, mood: Mood, width: i32, kick: &str, title: &str, sub: &str) -> Rc<Dialog> {
    let layer = gtk::Overlay::new();
    let scrim = hbox(0, &["scrim"]);
    scrim.set_hexpand(true);
    scrim.set_vexpand(true);
    // clicks on the scrim must not reach the page under it
    scrim.add_controller(gtk::GestureClick::new());
    layer.set_child(Some(&scrim));
    let holder = gtk::Overlay::new();
    holder.set_halign(gtk::Align::Center);
    holder.set_valign(gtk::Align::Center);
    let card = vbox(0, &["dlg"]);
    card.set_size_request(width, -1);
    card.set_margin_top(92);
    card.append(&label(kick, &["kick", "round"]));
    card.append(&label(title, &["dlg-h"]));
    if !sub.is_empty() {
        let s = label(sub, &["fs13", "t2"]);
        s.set_use_markup(true);
        s.set_wrap(true);
        card.append(&s);
    }
    let body = vbox(0, &[]);
    card.append(&body);
    let acts = hbox(10, &[]);
    acts.set_halign(gtk::Align::End);
    acts.set_margin_top(18);
    card.append(&acts);
    holder.set_child(Some(&card));
    let peek = Mascot::new(mood, Crop::Peek, 112);
    peek.image.set_halign(gtk::Align::Start);
    peek.image.set_valign(gtk::Align::Start);
    peek.image.set_margin_start(26);
    peek.image.set_can_target(false);
    holder.add_overlay(&peek.image);
    layer.add_overlay(&holder);
    let layer: gtk::Widget = layer.upcast();
    ctx.overlay.add_overlay(&layer);
    OPEN.with(|o| o.borrow_mut().push(layer.clone()));
    Rc::new(Dialog {
        layer,
        body,
        acts,
        overlay: ctx.overlay.clone(),
    })
}

pub fn toast(ctx: &Ctx, text: &str) {
    let l = label(text, &["toast-box"]);
    l.set_halign(gtk::Align::Center);
    l.set_valign(gtk::Align::End);
    l.set_can_target(false);
    ctx.overlay.add_overlay(&l);
    let overlay = ctx.overlay.clone();
    glib::timeout_add_local_once(std::time::Duration::from_secs(4), move || {
        overlay.remove_overlay(&l);
    });
}

pub struct KillItem {
    pub name: String,
    pub pid: i32,
    pub bytes: u64,
    pub source: String,
    pub refused: Option<&'static str>,
    pub target: Target,
}

pub fn kill_items(a: &Analysis, pids: &[i32]) -> Vec<KillItem> {
    pids.iter()
        .filter(|pid| a.snap.procs.contains_key(pid))
        .map(|pid| {
            let p = &a.snap.procs[pid];
            let at = &a.attrs[pid];
            KillItem {
                name: at
                    .rule
                    .map_or_else(|| p.info.exe_name().to_string(), |r| r.title.to_string()),
                pid: *pid,
                bytes: p.mem_bytes(),
                source: [at.source.display(), at.workspace.display()]
                    .into_iter()
                    .filter(|s| s.chars().any(char::is_alphanumeric))
                    .collect::<Vec<_>>()
                    .join(" · "),
                refused: a.protected_reason(*pid),
                target: Target {
                    pid: *pid,
                    start_ticks: p.info.start_ticks,
                },
            }
        })
        .collect()
}

/// List the processes, refuse the protected ones, and end the rest after a yes
pub fn confirm_kill(ctx: &Rc<Ctx>, a: &Analysis, pids: &[i32], why: &str) {
    let items = kill_items(a, pids);
    if items.is_empty() {
        return;
    }
    let ok: Vec<&KillItem> = items.iter().filter(|i| i.refused.is_none()).collect();
    let total: u64 = ok.iter().map(|i| i.bytes).sum();
    let mut sub = if why.is_empty() {
        String::new()
    } else {
        format!("{why}, ")
    };
    sub.push_str(&format!(
        "合计腾出 <span font_family=\"monospace\" weight=\"bold\">{}</span>",
        bytes(total)
    ));
    let title = if ok.len() == 1 {
        format!("结束 {}?", ok[0].name)
    } else {
        format!("结束这 {} 个进程?", ok.len())
    };
    let mood = if items.iter().all(|i| i.refused.is_some()) {
        Mood::Annoyed
    } else {
        Mood::Worried
    };
    let d = open(ctx, mood, 500, "CONFIRM · かくにん", &title, &sub);
    let list = vbox(0, &["klist"]);
    let shown = items.len().min(8);
    for (i, it) in items.iter().take(shown).enumerate() {
        let r = hbox(12, &["kr2"]);
        if i + 1 == shown {
            r.add_css_class("end");
        }
        r.append(&kit::tile(&[&it.name], &it.name, 28));
        let col = vbox(0, &[]);
        col.set_hexpand(true);
        col.append(&kit::elabel(&it.name, &["b6", "fs13"]));
        col.append(&kit::elabel(&it.source, &["fs11", "t3"]));
        r.append(&col);
        r.append(&label(&format!("pid {}", it.pid), &["mono", "fs12", "t3"]));
        match it.refused {
            Some(why) => r.append(&kit::tag(&format!("不会结束: {why}"), "bad")),
            None => {
                let v = label(&bytes(it.bytes), &["mono", "b6", "fs12"]);
                v.set_width_chars(8);
                v.set_xalign(1.0);
                r.append(&v);
            }
        }
        list.append(&r);
    }
    d.body.append(&list);
    if items.len() > shown {
        d.body.append(&label(
            &format!("还有 {} 个", items.len() - shown),
            &["fs12", "t3"],
        ));
    }
    let note = label(
        "先发 SIGTERM 让它们自己退出, 宽限期后还在才 SIGKILL; 动手前按 pid 和启动时间再核对一次, 不会误杀新起的进程",
        &["fs12", "t3"],
    );
    note.set_wrap(true);
    note.set_max_width_chars(60);
    note.set_margin_top(12);
    d.body.append(&note);
    let cancel = kit::btn("取消", &["gh"]);
    let end = kit::glyph_btn(Glyph::Power, &format!("结束 {} 个", ok.len()), &["dan"]);
    end.set_sensitive(!ok.is_empty());
    d.acts.append(&cancel);
    d.acts.append(&end);
    let dd = d.clone();
    cancel.connect_clicked(move |_| dd.close());
    let targets: Vec<Target> = ok.iter().map(|i| i.target).collect();
    let c = ctx.clone();
    let dd = d.clone();
    end.connect_clicked(move |_| {
        dd.close();
        let targets = targets.clone();
        let c = c.clone();
        glib::spawn_future_local(async move {
            let report = gtk::gio::spawn_blocking(move || {
                kill::end(&targets, std::time::Duration::from_secs(5))
            })
            .await
            .unwrap_or_default();
            let done = report.ended.len() + report.killed.len() + report.gone.len();
            let text = if report.ok() {
                format!("已结束 {done} 个进程")
            } else {
                let (pid, why) = &report.failed[0];
                format!(
                    "结束了 {done} 个, {} 个没能结束 (pid {pid}: {why})",
                    report.failed.len()
                )
            };
            c.toast(&text);
            c.refresh();
        });
    });
}

/// About HX-Top, with the update check and the launch check switch
pub fn about(ctx: &Rc<Ctx>) {
    let d = open(
        ctx,
        Mood::Happy,
        460,
        "ABOUT · について",
        &format!("HX-Top {}", crate::config::VERSION),
        "看看电脑在忙什么, 哪些进程该处理, 空间去了哪",
    );
    let facts = vbox(0, &["klist"]);
    for (i, (k, v)) in [
        ("作者", "HengXin666"),
        ("看板娘", "HXLoLi 博客的看板娘"),
        ("许可", "GPL-3.0-or-later"),
        ("来历", "nokyan/resources 的分支, 界面全部重写"),
    ]
    .iter()
    .enumerate()
    {
        let r = hbox(12, &["kr2"]);
        if i == 3 {
            r.add_css_class("end");
        }
        let kl = label(k, &["fs12", "t3"]);
        kl.set_width_chars(6);
        r.append(&kl);
        r.append(&kit::elabel(v, &["fs13"]));
        facts.append(&r);
    }
    d.body.append(&facts);
    let auto = gtk::CheckButton::with_label("启动时检查更新");
    auto.add_css_class("cb");
    auto.set_margin_top(14);
    auto.set_active(crate::ui::update::auto_enabled());
    auto.connect_toggled(|b| crate::ui::update::set_auto(b.is_active()));
    d.body.append(&auto);
    let site = kit::btn("项目主页", &["gh"]);
    let check = kit::glyph_btn(Glyph::Refresh, "检查更新", &["gh"]);
    let close = kit::btn("好", &["pri"]);
    d.acts.append(&site);
    d.acts.append(&check);
    d.acts.append(&close);
    let dd = d.clone();
    close.connect_clicked(move |_| dd.close());
    let w = ctx.window.clone();
    site.connect_clicked(move |_| {
        gtk::UriLauncher::new("https://github.com/HengXin666/HX-Top").launch(
            Some(&w),
            gtk::gio::Cancellable::NONE,
            |_| {},
        );
    });
    let c = ctx.clone();
    let dd = d.clone();
    check.connect_clicked(move |_| {
        dd.close();
        crate::ui::update::check_now(&c);
    });
}

/// A plain message with one button
pub fn message(ctx: &Rc<Ctx>, mood: Mood, kick: &str, title: &str, body: &str) {
    let d = open(ctx, mood, 440, kick, title, &glib::markup_escape_text(body));
    let ok = kit::btn("好", &["pri"]);
    d.acts.append(&ok);
    let dd = d.clone();
    ok.connect_clicked(move |_| dd.close());
}
