//! The detail pane beside a list: who it is, facts in two columns, advice, the command line, actions

use std::rc::Rc;

use adw::prelude::*;

use crate::hx::Analysis;
use crate::hx::format::bytes;
use crate::ui::dialogs;
use crate::ui::kit::{self, Glyph, hbox, label, vbox};
use crate::ui::model::Ctx;

pub struct Detail<'a> {
    pub kick: &'a str,
    pub hint: &'a str,
    pub title: &'a str,
    pub sub: gtk::Widget,
    pub summary: Option<&'a str>,
    pub facts: Vec<(&'a str, String)>,
    pub advice_head: gtk::Widget,
    pub advice: &'a str,
    pub cmd: Option<String>,
}

pub fn card(
    ctx: &Rc<Ctx>,
    d: Detail,
    end_pids: Vec<i32>,
    open_dir: Option<std::path::PathBuf>,
) -> gtk::Box {
    let card = kit::card(&[]);
    let root = vbox(0, &["dp"]);
    card.append(&root);
    root.append(&label(d.kick, &["kick", "round", "fs11"]));
    let who = hbox(10, &[]);
    who.set_margin_top(10);
    who.append(&kit::tile(&[d.hint, d.title], d.title, 36));
    let col = vbox(0, &[]);
    col.append(&kit::elabel(d.title, &["fs17", "b7"]));
    col.append(&d.sub);
    who.append(&col);
    root.append(&who);
    if let Some(s) = d.summary {
        let l = label(s, &["fs13"]);
        l.set_wrap(true);
        l.set_margin_top(14);
        root.append(&l);
    }
    let facts = gtk::Grid::new();
    facts.add_css_class("facts");
    facts.set_row_spacing(7);
    facts.set_column_spacing(10);
    for (i, (k, v)) in d.facts.iter().enumerate() {
        let kl = label(k, &["fk"]);
        kl.set_width_chars(4);
        facts.attach(&kl, 0, i as i32, 1, 1);
        let mono = v.is_ascii();
        let vl = kit::elabel(v, if mono { &["mono"] } else { &[] });
        facts.attach(&vl, 1, i as i32, 1, 1);
    }
    root.append(&facts);
    let adv = vbox(4, &["advice"]);
    adv.append(&d.advice_head);
    let a = label(d.advice, &[]);
    a.set_wrap(true);
    adv.append(&a);
    root.append(&adv);
    if let Some(cmd) = &d.cmd {
        let c = label(cmd, &["cmd", "mono"]);
        c.set_wrap(true);
        c.set_wrap_mode(gtk::pango::WrapMode::Char);
        c.set_lines(3);
        c.set_ellipsize(gtk::pango::EllipsizeMode::End);
        root.append(&c);
    }
    let acts = hbox(8, &[]);
    acts.set_margin_top(14);
    if let Some(cmd) = d.cmd.clone() {
        let copy = kit::glyph_btn(Glyph::Copy, "复制命令行", &["gh", "sm"]);
        let w = ctx.window.clone();
        let c = ctx.clone();
        copy.connect_clicked(move |_| {
            w.clipboard().set_text(&cmd);
            c.toast("命令行已复制");
        });
        acts.append(&copy);
    }
    if let Some(dir) = open_dir {
        let open = kit::btn("打开工作区", &["gh", "sm"]);
        let w = ctx.window.clone();
        open.connect_clicked(move |_| {
            let f = gtk::gio::File::for_path(&dir);
            gtk::FileLauncher::new(Some(&f)).launch(Some(&w), gtk::gio::Cancellable::NONE, |_| {});
        });
        acts.append(&open);
    }
    acts.append(&kit::spacer());
    if !end_pids.is_empty() {
        let end = kit::btn("结束进程", &["gh", "sm", "red"]);
        let c = ctx.clone();
        end.connect_clicked(move |_| {
            let Some(h) = c.model.borrow().hx.clone() else {
                return;
            };
            dialogs::confirm_kill(&c, &h.analysis, &end_pids, "");
        });
        acts.append(&end);
    }
    root.append(&acts);
    card
}

/// Facts about one process: source, memory, CPU, runtime, directory, ports
pub fn process_facts(a: &Analysis, pid: i32) -> Vec<(&'static str, String)> {
    let p = &a.snap.procs[&pid];
    let at = &a.attrs[&pid];
    let mut out = vec![("来源", at.source.display())];
    let ws = at.workspace.display();
    if ws.chars().any(char::is_alphanumeric) {
        out.push(("工作区", ws));
    }
    out.push((
        "内存",
        format!(
            "{} + 交换 {}",
            bytes(p.info.rss_bytes),
            bytes(p.info.swap_bytes)
        ),
    ));
    out.push((
        "CPU",
        crate::hx::format::cores(crate::hx::procs_model::cpu_of(a, pid)),
    ));
    out.push(("运行", crate::ui::pages::overview::uptime_text(p.age_secs)));
    if let Some(cwd) = &p.info.cwd {
        let home = std::env::var("HOME").unwrap_or_default();
        let s = cwd.to_string_lossy();
        out.push((
            "目录",
            if !home.is_empty() && s.starts_with(&home) {
                format!("~{}", &s[home.len()..])
            } else {
                s.into_owned()
            },
        ));
    }
    let ports = a.ports.get(&pid).cloned().unwrap_or_default();
    out.push((
        "端口",
        if ports.is_empty() {
            "无".into()
        } else {
            ports
                .iter()
                .map(u16::to_string)
                .collect::<Vec<_>>()
                .join(", ")
        },
    ));
    out.push(("pid", pid.to_string()));
    out
}
