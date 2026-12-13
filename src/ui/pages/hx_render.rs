//! Rows of the Problems and Origins pages, in folds by severity and by kind of source; rows are
//! rebuilt only when the set of items changes, otherwise their text is updated in place

use std::collections::HashMap;
use std::rc::Rc;

use adw::prelude::*;
use gtk::glib::markup_escape_text;

use crate::hx::Analysis;
use crate::hx::format::{bytes, duration};
use crate::hx::kill::Target;
use crate::hx::origin::{Group, SourceKind};
use crate::hx::problems::{Problem, ProblemKind};
use crate::ui::widgets::fold::{self, Fold};

use super::hx_page::{HxPageKind, ResHxPage};

pub struct HxData {
    pub analysis: Analysis,
    pub problems: Vec<Problem>,
}

const MAX_GROUPS: usize = 60;
const MAX_MEMBERS: usize = 40;
const MIN_GROUP_BYTES: u64 = 16 << 20;

/// Severity folds of the Problems page: key, title, kinds in it, open by default
const SEVERITIES: [(&str, &str, &[ProblemKind], bool); 3] = [
    ("high", "严重", &[ProblemKind::Crashes], true),
    (
        "mid",
        "一般",
        &[ProblemKind::SustainedCpu, ProblemKind::IdleHeavy],
        true,
    ),
    ("low", "轻微", &[ProblemKind::Duplicate], false),
];

/// Origin folds, in this order; open by default for what the user started
const SOURCE_KINDS: [(SourceKind, bool); 8] = [
    (SourceKind::App, true),
    (SourceKind::Agent, true),
    (SourceKind::Ide, true),
    (SourceKind::Terminal, true),
    (SourceKind::Container, false),
    (SourceKind::Unit, false),
    (SourceKind::Orphan, false),
    (SourceKind::Unknown, false),
];

fn esc(s: &str) -> String {
    markup_escape_text(s).to_string()
}

/// The first three ports and how many more
fn ports_text(ports: &[u16]) -> Option<String> {
    (!ports.is_empty()).then(|| {
        let list: Vec<String> = ports.iter().take(3).map(u16::to_string).collect();
        match ports.len() {
            0..=3 => format!("端口 {}", list.join(", ")),
            n => format!("端口 {} 等 {n} 个", list.join(", ")),
        }
    })
}

/// "容器 9cfef700cc43 (pid 2100)" -> "容器 9cfef700cc43"; the pid is in the member rows
fn without_pid(s: &str) -> &str {
    s.find(" (pid ").map_or(s, |i| &s[..i])
}

fn end_button(label: &str) -> gtk::Button {
    let b = gtk::Button::with_label(label);
    b.set_valign(gtk::Align::Center);
    b.add_css_class("destructive-action");
    b
}

fn value_label(text: &str) -> gtk::Label {
    let l = gtk::Label::new(Some(text));
    l.set_xalign(1.0);
    l.set_valign(gtk::Align::Center);
    l.add_css_class("hx-row-value");
    l
}

/// Chip text and its severity class (colors in style.css)
fn chip(kind: ProblemKind) -> (&'static str, &'static str) {
    match kind {
        ProblemKind::Crashes => ("hx-sev-high", "崩溃"),
        ProblemKind::SustainedCpu => ("hx-sev-mid", "吃 CPU"),
        ProblemKind::IdleHeavy => ("hx-sev-mid", "占内存"),
        ProblemKind::Duplicate => ("hx-sev-low", "重复"),
    }
}

pub fn render(page: &ResHxPage, data: Rc<HxData>) {
    page.set_latest(data.clone());
    match page.kind() {
        HxPageKind::Overview => {
            if let Some(o) = page.overview() {
                o.apply_hx(page, &data);
            }
        }
        HxPageKind::Problems => render_problems(page, &data),
        HxPageKind::Origins => render_origins(page, &data),
        HxPageKind::Processes => {
            if let Some(p) = page.procs() {
                p.apply(page, &data);
            }
        }
        HxPageKind::Storage => {}
    }
}

/// Setting an unchanged label still costs a relayout, so compare first
fn set_label(l: &gtk::Label, text: &str) {
    if l.text().as_str() != text {
        l.set_text(text);
    }
}

fn set_row(row: &adw::ActionRow, title: &str, subtitle: &str) {
    if row.title().as_str() != title {
        row.set_title(title);
    }
    if row.subtitle().is_none_or(|s| s.as_str() != subtitle) {
        row.set_subtitle(subtitle);
    }
}

fn problem_key(p: &Problem) -> String {
    format!("{:?}|{}|{:?}", p.kind, p.workspace, p.end_pids)
}

/// Title: the program (with the copy count for duplicates); value: what makes it a problem;
/// subtitle: where it runs and for how long, then what to do
pub(crate) fn problem_text(p: &Problem) -> (String, String, String) {
    let title = match p.kind {
        ProblemKind::Duplicate => format!("{} × {}", p.name, p.count),
        _ => p.name.clone(),
    };
    let value = match p.kind {
        ProblemKind::SustainedCpu => format!("{:.0}%", p.cpu_percent),
        ProblemKind::Crashes => format!("{} 次", p.count),
        _ => bytes(p.rss_bytes + p.swap_bytes),
    };
    let mut place: Vec<String> = Vec::new();
    match p.kind {
        ProblemKind::Crashes => place.push(format!("{} · 最近 24 小时", p.workspace)),
        _ => {
            place.push(without_pid(&p.source).to_string());
            if p.workspace != "-" {
                place.push(p.workspace.clone());
            }
            place.push(format!("已运行 {}", duration(p.runtime_secs)));
        }
    }
    let subtitle = format!("{}\n{}", place.join(" · "), p.recommendation);
    (esc(&title), esc(&subtitle), value)
}

fn render_problems(page: &ResHxPage, data: &HxData) {
    let items = &data.problems;
    page.set_usage_text(&match items.len() {
        0 => "没有问题".to_string(),
        n => format!("{n} 项"),
    });
    let layout: String = SEVERITIES
        .iter()
        .flat_map(|(_, _, kinds, _)| items.iter().filter(|p| kinds.contains(&p.kind)))
        .map(|p| problem_key(p) + "\n")
        .collect();

    if !page.needs_rebuild(&layout) {
        for p in items {
            let key = problem_key(p);
            let (title, subtitle, value) = problem_text(p);
            if let Some(row) = page.row(&key).and_downcast::<adw::ActionRow>() {
                set_row(&row, &title, &subtitle);
            }
            if let Some(v) = page.row(&format!("{key}#v")).and_downcast::<gtk::Label>() {
                set_label(&v, &value);
            }
        }
        return;
    }

    let mut sections: Vec<gtk::Widget> = Vec::new();
    let mut rows: HashMap<String, gtk::Widget> = HashMap::new();
    for (key, title, kinds, open) in SEVERITIES {
        let of_sev: Vec<&Problem> = items.iter().filter(|p| kinds.contains(&p.kind)).collect();
        if of_sev.is_empty() {
            continue;
        }
        let f = Fold::new(&format!("problems/{key}"), title, open);
        f.root.add_css_class(match key {
            "high" => "hx-sev-high",
            "mid" => "hx-sev-mid",
            _ => "hx-sev-low",
        });
        f.set_count(of_sev.len());
        let mem: u64 = of_sev.iter().map(|p| p.rss_bytes + p.swap_bytes).sum();
        f.set_total(&if mem > 0 { bytes(mem) } else { String::new() });
        let list = fold::list();
        for p in of_sev {
            let (row, value) = problem_row(page, &data.analysis, p);
            list.append(&row);
            let k = problem_key(p);
            rows.insert(format!("{k}#v"), value.upcast());
            rows.insert(k, row.upcast());
        }
        f.set_child(&list);
        sections.push(f.root.upcast());
    }
    page.replace_groups(layout, sections, rows);
}

/// A problem row and its value label (updated in place)
pub(crate) fn problem_row(
    page: &ResHxPage,
    a: &Analysis,
    p: &Problem,
) -> (adw::ActionRow, gtk::Label) {
    let (title, subtitle, value) = problem_text(p);
    let row = adw::ActionRow::builder()
        .title(title)
        .subtitle(subtitle)
        .build();
    row.set_title_lines(1);
    row.set_subtitle_lines(2);
    row.set_tooltip_text(Some(&p.summary));
    let (class, text) = chip(p.kind);
    row.add_css_class(class);
    let c = gtk::Label::new(Some(text));
    c.add_css_class("hx-chip");
    c.set_width_chars(6);
    c.set_valign(gtk::Align::Center);
    row.add_prefix(&c);
    let v = value_label(&value);
    row.add_suffix(&v);

    if !p.end_pids.is_empty() {
        let label = match p.end_pids.len() {
            1 => "结束".to_string(),
            n => format!("结束 {n} 个"),
        };
        let button = end_button(&label);
        let targets: Vec<Target> = p
            .end_pids
            .iter()
            .filter_map(|pid| a.snap.procs.get(pid))
            .map(|proc| Target {
                pid: proc.info.pid,
                start_ticks: proc.info.start_ticks,
            })
            .collect();
        let pids: Vec<String> = p.end_pids.iter().map(i32::to_string).collect();
        let body = format!(
            "{}\n\n先发 SIGTERM, 5 秒后还在的发 SIGKILL; pid {}",
            p.recommendation,
            pids.join(", ")
        );
        let heading = format!("结束 {}?", p.name);
        let page = page.downgrade();
        button.connect_clicked(move |_| {
            if let Some(page) = page.upgrade() {
                page.confirm_end(&heading, &body, targets.clone());
            }
        });
        row.add_suffix(&button);
    }
    (row, v)
}

fn shown_groups(a: &Analysis) -> Vec<&Group> {
    a.groups
        .iter()
        .filter(|g| g.rss_bytes + g.swap_bytes >= MIN_GROUP_BYTES || !a.group_ports(g).is_empty())
        .take(MAX_GROUPS)
        .collect()
}

fn origin_title(g: &Group) -> String {
    let workspace = g.workspace.display();
    if workspace == "-" {
        g.source.name.clone()
    } else {
        format!("{} · {workspace}", g.source.name)
    }
}

fn group_subtitle(a: &Analysis, g: &Group) -> String {
    let mut sub = vec![format!("{} 个进程", g.pids.len())];
    if g.cpu_percent >= 1.0 {
        sub.push(format!("CPU {:.0}%", g.cpu_percent));
    }
    sub.extend(ports_text(&a.group_ports(g)));
    esc(&sub.join(" · "))
}

fn render_origins(page: &ResHxPage, data: &HxData) {
    let a = &data.analysis;
    let shown = shown_groups(a);
    page.set_usage_text(&format!("{} 组", shown.len()));
    let layout: String = SOURCE_KINDS
        .iter()
        .flat_map(|(k, _)| shown.iter().filter(move |g| g.source.kind == *k))
        .map(|g| format!("{}|{}\n", g.id, a.group_targets(g).len()))
        .collect();

    if !page.needs_rebuild(&layout) {
        for g in &shown {
            if let Some(row) = page.row(&g.id).and_downcast::<adw::ExpanderRow>() {
                let subtitle = group_subtitle(a, g);
                if row.subtitle().as_str() != subtitle {
                    row.set_subtitle(&subtitle);
                }
                if row.is_expanded() {
                    fill_members(page, &row, &g.id);
                }
            }
            if let Some(v) = page
                .row(&format!("{}#v", g.id))
                .and_downcast::<gtk::Label>()
            {
                set_label(&v, &bytes(g.rss_bytes + g.swap_bytes));
            }
        }
        return;
    }

    let mut sections: Vec<gtk::Widget> = Vec::new();
    let mut rows: HashMap<String, gtk::Widget> = HashMap::new();
    for (kind, open) in SOURCE_KINDS {
        let of_kind: Vec<&&Group> = shown.iter().filter(|g| g.source.kind == kind).collect();
        if of_kind.is_empty() {
            continue;
        }
        let f = Fold::new(&format!("origins/{kind:?}"), kind.label(), open);
        f.set_count(of_kind.len());
        f.set_total(&bytes(
            of_kind.iter().map(|g| g.rss_bytes + g.swap_bytes).sum(),
        ));
        let list = fold::list();
        for g in of_kind {
            let (row, value) = origin_row(page, a, g);
            list.append(&row);
            rows.insert(format!("{}#v", g.id), value.upcast());
            rows.insert(g.id.clone(), row.upcast());
        }
        f.set_child(&list);
        sections.push(f.root.upcast());
    }
    page.replace_groups(layout, sections, rows);
}

/// The app's own icon when the theme has one by its name, else one for its kind of source
fn source_icon(g: &Group) -> gtk::Image {
    let name = g.source.name.to_lowercase();
    let theme = gtk::gdk::Display::default().map(|d| gtk::IconTheme::for_display(&d));
    let own = (g.source.kind == SourceKind::App || g.source.kind == SourceKind::Ide)
        && theme.as_ref().is_some_and(|t| t.has_icon(&name));
    // symbolic names first that Breeze has, so it never falls back to a full-color dark-theme icon
    let names: &[&str] = if own {
        &[name.as_str()]
    } else {
        match g.source.kind {
            SourceKind::Agent => &["system-run-symbolic"],
            SourceKind::Ide => &["document-edit-symbolic"],
            SourceKind::Terminal => &["utilities-terminal-symbolic"],
            SourceKind::App => &["view-app-grid-symbolic"],
            SourceKind::Container => &["package-symbolic", "package-x-generic-symbolic"],
            SourceKind::Unit => &["emblem-system-symbolic"],
            SourceKind::Orphan | SourceKind::Unknown => {
                &["question-symbolic", "dialog-question-symbolic"]
            }
        }
    };
    let img = gtk::Image::from_gicon(&gtk::gio::ThemedIcon::from_names(names));
    img.set_pixel_size(if own { 24 } else { 16 });
    img.set_size_request(24, 24);
    if !own {
        img.add_css_class("hx-dim");
    }
    img
}

fn origin_row(page: &ResHxPage, a: &Analysis, g: &Group) -> (adw::ExpanderRow, gtk::Label) {
    let row = adw::ExpanderRow::builder()
        .title(esc(&origin_title(g)))
        .subtitle(group_subtitle(a, g))
        .build();
    row.add_prefix(&source_icon(g));
    row.set_title_lines(1);
    row.set_subtitle_lines(1);
    let v = value_label(&bytes(g.rss_bytes + g.swap_bytes));

    if page.is_expanded(&g.id) {
        row.set_expanded(true);
        fill_members(page, &row, &g.id);
    }
    let id = g.id.clone();
    let weak = page.downgrade();
    row.connect_expanded_notify(move |r| {
        let Some(page) = weak.upgrade() else {
            return;
        };
        page.set_expanded(&id, r.is_expanded());
        if r.is_expanded() {
            fill_members(&page, r, &id);
        } else {
            page.clear_members(r, &id);
        }
    });

    let endable = a.group_targets(g);
    if !endable.is_empty() {
        let button = end_button("结束");
        button.set_tooltip_text(Some("结束这一组的进程"));
        let protected = g.pids.len() - endable.len();
        let names: Vec<String> = endable
            .iter()
            .take(12)
            .map(|t| format!("{} ({})", a.snap.procs[&t.pid].info.exe_name(), t.pid))
            .collect();
        let mut body = format!(
            "{} 个进程: {}{}",
            endable.len(),
            names.join(", "),
            if endable.len() > 12 { " …" } else { "" }
        );
        if protected > 0 {
            body.push_str(&format!(
                "\n\n另有 {protected} 个是来源本身, 桌面组件或别的用户的, 不动"
            ));
        }
        body.push_str("\n\n先发 SIGTERM, 5 秒后还在的发 SIGKILL");
        let heading = format!("结束 {} 这一组?", origin_title(g));
        let weak = page.downgrade();
        button.connect_clicked(move |_| {
            if let Some(page) = weak.upgrade() {
                page.confirm_end(&heading, &body, endable.clone());
            }
        });
        row.add_suffix(&button);
    }
    // an expander row stacks suffixes from its arrow outwards: added last, shown first
    row.add_suffix(&v);
    (row, v)
}

/// Member rows of an expanded group, from the latest data; collapsed groups hold none
fn fill_members(page: &ResHxPage, row: &adw::ExpanderRow, id: &str) {
    page.clear_members(row, id);
    let Some(data) = page.latest() else {
        return;
    };
    let a = &data.analysis;
    let Some(g) = a.groups.iter().find(|g| g.id == id) else {
        return;
    };
    let mut members = g.pids.clone();
    members.sort_by_key(|pid| std::cmp::Reverse(a.snap.procs[pid].mem_bytes()));
    let mut built: Vec<adw::ActionRow> = members
        .iter()
        .take(MAX_MEMBERS)
        .map(|pid| member_row(a, *pid))
        .collect();
    if members.len() > MAX_MEMBERS {
        built.push(
            adw::ActionRow::builder()
                .title(format!("还有 {} 个较小的进程", members.len() - MAX_MEMBERS))
                .build(),
        );
    }
    for m in &built {
        row.add_row(m);
    }
    page.set_members(id, built);
}

fn member_row(a: &Analysis, pid: i32) -> adw::ActionRow {
    let p = &a.snap.procs[&pid];
    let rule = a.attrs[&pid].rule;
    let title = match rule {
        Some(r) => format!("{} · {}", p.info.exe_name(), r.title),
        None => p.info.exe_name().to_string(),
    };
    let mut parts = vec![
        format!("pid {pid}"),
        format!("CPU {:.0}%", p.cpu_now.unwrap_or(p.cpu_lifetime) * 100.0),
        format!("已运行 {}", duration(p.age_secs)),
    ];
    if let Some(r) = rule {
        parts.push(r.safety.label().to_string());
    }
    parts.extend(ports_text(
        a.ports.get(&pid).map(Vec::as_slice).unwrap_or(&[]),
    ));
    let mut cmd = p.info.command_line();
    if cmd.chars().count() > 160 {
        cmd = cmd.chars().take(160).collect::<String>() + "…";
    }
    let row = adw::ActionRow::builder()
        .title(esc(&title))
        .subtitle(esc(&format!("{}\n{cmd}", parts.join(" · "))))
        .build();
    row.set_subtitle_lines(2);
    row.add_suffix(&value_label(&bytes(p.info.rss_bytes + p.info.swap_bytes)));
    let mut tip = crate::hx::cli::explain_summary(a, pid);
    if let Some(r) = rule {
        tip = format!("{}\n\n{tip}", r.what);
    }
    row.set_tooltip_text(Some(&tip));
    row
}
