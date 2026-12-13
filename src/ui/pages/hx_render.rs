//! Rows of the Problems and Origins pages; rows are rebuilt only when the set of items changes,
//! otherwise their text is updated in place

use std::collections::HashMap;
use std::rc::Rc;

use adw::prelude::*;
use gtk::glib::markup_escape_text;

use crate::hx::Analysis;
use crate::hx::format::{bytes, duration};
use crate::hx::kill::Target;
use crate::hx::origin::Group;
use crate::hx::problems::{Problem, ProblemKind};

use super::hx_page::{HxPageKind, ResHxPage};

pub struct HxData {
    pub analysis: Analysis,
    pub problems: Vec<Problem>,
}

const MAX_GROUPS: usize = 60;
const MAX_MEMBERS: usize = 40;
const MIN_GROUP_BYTES: u64 = 16 << 20;
const KINDS: [ProblemKind; 4] = [
    ProblemKind::IdleHeavy,
    ProblemKind::Duplicate,
    ProblemKind::SustainedCpu,
    ProblemKind::Crashes,
];

fn esc(s: &str) -> String {
    markup_escape_text(s).to_string()
}

fn mem(rss: u64, swap: u64) -> String {
    if swap > 0 {
        format!("内存 {} + 交换 {}", bytes(rss), bytes(swap))
    } else {
        format!("内存 {}", bytes(rss))
    }
}

fn ports_text(ports: &[u16]) -> Option<String> {
    (!ports.is_empty()).then(|| {
        let list: Vec<String> = ports.iter().map(u16::to_string).collect();
        format!("端口 {}", list.join(", "))
    })
}

fn end_button(label: &str) -> gtk::Button {
    let b = gtk::Button::with_label(label);
    b.set_valign(gtk::Align::Center);
    b.add_css_class("destructive-action");
    b
}

fn kind_hint(kind: ProblemKind) -> &'static str {
    match kind {
        ProblemKind::IdleHeavy => {
            "几乎不用 CPU, 但内存加交换超过 256 MB, 且已运行 10 分钟以上; 桌面应用自己的进程不算"
        }
        ProblemKind::Duplicate => "同一个目录或仓库里命令行完全一样的进程",
        ProblemKind::SustainedCpu => "几分钟内平均占用超过大半个核心",
        ProblemKind::Crashes => "来自 coredumpctl, 只在打开这一页时读取",
    }
}

/// Severity class (colors in style.css) and chip text per kind: crashes high, CPU and memory mid, duplicates low
fn severity(kind: ProblemKind) -> (&'static str, &'static str) {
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
        HxPageKind::Storage => {}
    }
}

/// Setting an unchanged label still costs a relayout, so compare first
fn set_text(row: &adw::PreferencesRow, title: &str, subtitle: &str) {
    if row.title().as_str() != title {
        row.set_title(title);
    }
    if let Some(r) = row.downcast_ref::<adw::ActionRow>() {
        if r.subtitle().is_none_or(|s| s.as_str() != subtitle) {
            r.set_subtitle(subtitle);
        }
    }
}

fn problem_key(p: &Problem) -> String {
    format!("{:?}|{}|{:?}", p.kind, p.workspace, p.end_pids)
}

fn problem_text(p: &Problem) -> (String, String) {
    let mut place = format!("来源: {}", p.source);
    if p.workspace != "-" {
        place.push_str(&format!(" · 在 {}", p.workspace));
    }
    let mut lines = vec![place];
    if p.kind != ProblemKind::Crashes {
        lines.push(format!(
            "{} · CPU {:.0}% · 已运行 {}",
            mem(p.rss_bytes, p.swap_bytes),
            p.cpu_percent,
            duration(p.runtime_secs)
        ));
    }
    lines.push(format!("建议: {}", p.recommendation));
    (esc(&p.summary), esc(&lines.join("\n")))
}

fn ordered(problems: &[Problem]) -> Vec<&Problem> {
    KINDS
        .iter()
        .flat_map(|k| problems.iter().filter(move |p| p.kind == *k))
        .collect()
}

fn render_problems(page: &ResHxPage, data: &HxData) {
    let items = ordered(&data.problems);
    page.set_usage_text(&match items.len() {
        0 => "没有问题".to_string(),
        n => format!("{n} 项"),
    });
    let layout: String = items.iter().map(|p| problem_key(p) + "\n").collect();

    if !page.needs_rebuild(&layout) {
        for p in &items {
            if let Some(row) = page.row(&problem_key(p)) {
                let (title, subtitle) = problem_text(p);
                set_text(row.downcast_ref().unwrap(), &title, &subtitle);
            }
        }
        return;
    }

    let mut groups = Vec::new();
    let mut rows: HashMap<String, gtk::Widget> = HashMap::new();
    for kind in KINDS {
        let of_kind: Vec<&&Problem> = items.iter().filter(|p| p.kind == kind).collect();
        if of_kind.is_empty() {
            continue;
        }
        let group = adw::PreferencesGroup::builder()
            .title(kind.title())
            .description(kind_hint(kind))
            .build();
        for p in of_kind {
            let row = problem_row(page, &data.analysis, p);
            group.add(&row);
            rows.insert(problem_key(p), row.upcast());
        }
        groups.push(group);
    }
    page.replace_groups(layout, groups, rows);
}

pub(crate) fn problem_row(page: &ResHxPage, a: &Analysis, p: &Problem) -> adw::ActionRow {
    let (title, subtitle) = problem_text(p);
    let row = adw::ActionRow::builder()
        .title(title)
        .subtitle(subtitle)
        .title_lines(2)
        .build();
    row.set_subtitle_lines(0);
    let (class, text) = severity(p.kind);
    row.add_css_class(class);
    let chip = gtk::Label::new(Some(text));
    chip.add_css_class("hx-chip");
    chip.set_width_chars(7);
    chip.set_valign(gtk::Align::Center);
    row.add_prefix(&chip);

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
            "{}\n\n将先发送 SIGTERM, 5 秒后仍未退出的发送 SIGKILL; pid: {}",
            p.recommendation,
            pids.join(", ")
        );
        let heading = format!("结束「{}」?", p.summary);
        let page = page.downgrade();
        button.connect_clicked(move |_| {
            if let Some(page) = page.upgrade() {
                page.confirm_end(&heading, &body, targets.clone());
            }
        });
        row.add_suffix(&button);
    }
    row
}

fn shown_groups(a: &Analysis) -> Vec<&Group> {
    a.groups
        .iter()
        .filter(|g| g.rss_bytes + g.swap_bytes >= MIN_GROUP_BYTES || !a.group_ports(g).is_empty())
        .take(MAX_GROUPS)
        .collect()
}

fn group_subtitle(a: &Analysis, g: &Group) -> String {
    let workspace = g.workspace.display();
    let mut sub: Vec<String> = (workspace != "-")
        .then_some(workspace)
        .into_iter()
        .collect();
    sub.push(format!("{} 个进程", g.pids.len()));
    sub.push(mem(g.rss_bytes, g.swap_bytes));
    sub.extend(ports_text(&a.group_ports(g)));
    esc(&sub.join(" · "))
}

fn render_origins(page: &ResHxPage, data: &HxData) {
    let a = &data.analysis;
    let shown = shown_groups(a);
    page.set_usage_text(&format!("{} 组", shown.len()));
    let layout: String = shown
        .iter()
        .map(|g| format!("{}|{}\n", g.id, a.group_targets(g).len()))
        .collect();

    if !page.needs_rebuild(&layout) {
        for g in &shown {
            let Some(row) = page.row(&g.id).and_downcast::<adw::ExpanderRow>() else {
                continue;
            };
            let subtitle = group_subtitle(a, g);
            if row.subtitle().as_str() != subtitle {
                row.set_subtitle(&subtitle);
            }
            if row.is_expanded() {
                fill_members(page, &row, &g.id);
            }
        }
        return;
    }

    let group = adw::PreferencesGroup::builder()
        .title("按来源合计")
        .description("每组是同一个 Agent, 编辑器, 终端, 应用或系统服务在同一个仓库或工作树里启动的进程, 按内存加交换从大到小排")
        .build();
    let mut rows: HashMap<String, gtk::Widget> = HashMap::new();
    for g in &shown {
        let row = origin_row(page, a, g);
        group.add(&row);
        rows.insert(g.id.clone(), row.upcast());
    }
    let groups = if rows.is_empty() {
        Vec::new()
    } else {
        vec![group]
    };
    page.replace_groups(layout, groups, rows);
}

fn origin_row(page: &ResHxPage, a: &Analysis, g: &Group) -> adw::ExpanderRow {
    let row = adw::ExpanderRow::builder()
        .title(esc(&g.source.display()))
        .subtitle(group_subtitle(a, g))
        .build();
    row.set_subtitle_lines(2);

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
        let button = end_button("结束整组");
        let protected = g.pids.len() - endable.len();
        let names: Vec<String> = endable
            .iter()
            .take(12)
            .map(|t| format!("{} ({})", a.snap.procs[&t.pid].info.exe_name(), t.pid))
            .collect();
        let mut body = format!(
            "将结束 {} 个进程: {}{}",
            endable.len(),
            names.join(", "),
            if endable.len() > 12 { " …" } else { "" }
        );
        if protected > 0 {
            body.push_str(&format!(
                "\n\n另有 {protected} 个是来源本身, 桌面组件或其他用户的进程, 不会动"
            ));
        }
        body.push_str("\n\n先发送 SIGTERM, 5 秒后仍未退出的发送 SIGKILL");
        let heading = format!("结束 {} 的整组进程?", g.source.display());
        let weak = page.downgrade();
        button.connect_clicked(move |_| {
            if let Some(page) = weak.upgrade() {
                page.confirm_end(&heading, &body, endable.clone());
            }
        });
        row.add_suffix(&button);
    }
    row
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
        Some(r) => format!("{} · {} · {}", p.info.exe_name(), r.title, r.safety.label()),
        None => p.info.exe_name().to_string(),
    };
    let mut parts = vec![
        format!("pid {pid}"),
        mem(p.info.rss_bytes, p.info.swap_bytes),
        format!("CPU {:.0}%", p.cpu_now.unwrap_or(p.cpu_lifetime) * 100.0),
        format!("已运行 {}", duration(p.age_secs)),
    ];
    parts.extend(ports_text(
        a.ports.get(&pid).map(Vec::as_slice).unwrap_or(&[]),
    ));
    let mut cmd = p.info.command_line();
    if cmd.chars().count() > 160 {
        cmd = cmd.chars().take(160).collect::<String>() + "…";
    }
    let mut lines = vec![parts.join(" · "), cmd];
    if let Some(r) = rule {
        lines.push(r.what.to_string());
    }
    let row = adw::ActionRow::builder()
        .title(esc(&title))
        .subtitle(esc(&lines.join("\n")))
        .build();
    row.set_subtitle_lines(3);
    row.set_tooltip_text(Some(&crate::hx::cli::explain_summary(a, pid)));
    row
}
