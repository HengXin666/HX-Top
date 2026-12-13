//! The overview's summary card, its list of top problems and the top five groups by memory

use std::cell::RefCell;
use std::rc::Rc;

use adw::prelude::*;
use gtk::glib::{self, markup_escape_text};

use crate::hx::Analysis;
use crate::hx::format::{bytes, duration};
use crate::hx::kill::Target;
use crate::hx::problems::{Problem, ProblemKind};
use crate::hx::rules::Safety;
use crate::hx::shares::group_shares;
use crate::ui::hx_tiles::{monogram, tile};

use super::hx_overview_parts::{set_if_changed, set_markup_if_changed, size};
use super::hx_page::ResHxPage;
use super::hx_render::HxData;

const TOP_PROBLEMS: usize = 5;
const TOP_GROUPS: usize = 5;

type More = RefCell<Option<Rc<dyn Fn()>>>;

fn is_safe(p: &Problem) -> bool {
    p.safety == Some(Safety::Safe) && !p.end_pids.is_empty()
}

fn mem_of(p: &Problem) -> u64 {
    match p.kind {
        ProblemKind::Crashes => 0,
        _ => p.rss_bytes + p.swap_bytes,
    }
}

/// "其中 4 项可以直接关, 能腾出 2.2 GB; 全部处理约 5.6 GB. /home 只剩 13 GB"
pub fn hero_text(problems: &[Problem], home_avail: Option<u64>) -> String {
    let safe: Vec<&Problem> = problems.iter().filter(|p| is_safe(p)).collect();
    let mut first = Vec::new();
    if !safe.is_empty() {
        first.push(format!(
            "其中 {} 项可以直接关, 能腾出 {}",
            safe.len(),
            bytes(safe.iter().map(|p| mem_of(p)).sum())
        ));
    }
    let all: u64 = problems.iter().map(mem_of).sum();
    if all > 0 {
        first.push(format!("全部处理约 {}", bytes(all)));
    }
    let mut out = first.join("; ");
    if let Some(h) = home_avail {
        if !out.is_empty() {
            out.push_str(". ");
        }
        out.push_str(&format!("/home 只剩 {}", bytes(h)));
    }
    out
}

fn label(text: &str, class: &str) -> gtk::Label {
    let l = gtk::Label::new(Some(text));
    l.set_xalign(0.0);
    l.add_css_class(class);
    l
}

fn button(text: &str, class: &str) -> gtk::Button {
    let b = gtk::Button::with_label(text);
    b.add_css_class(class);
    b.set_valign(gtk::Align::Center);
    b
}

/// The confirm dialog's lines: one per process with its name, pid and size
pub fn target_lines(a: &Analysis, pids: &[i32]) -> (Vec<Target>, String) {
    let mut targets = Vec::new();
    let mut lines = Vec::new();
    for pid in pids {
        let Some(p) = a.snap.procs.get(pid) else {
            continue;
        };
        targets.push(Target {
            pid: *pid,
            start_ticks: p.info.start_ticks,
        });
        if lines.len() < 16 {
            lines.push(format!(
                "{}  pid {pid}  {}",
                p.info.exe_name(),
                bytes(p.mem_bytes())
            ));
        }
    }
    if pids.len() > 16 {
        lines.push(format!("还有 {} 个", pids.len() - 16));
    }
    (targets, lines.join("\n"))
}

pub struct Lists {
    pub hero: gtk::Box,
    hero_count: gtk::Label,
    hero_pre: gtk::Label,
    hero_post: gtk::Label,
    hero_text: gtk::Label,
    end_button: gtk::Button,
    pub problem_card: gtk::Box,
    items: gtk::Box,
    all_link: gtk::Button,
    pub top_card: gtk::Box,
    top_rows: gtk::Box,
    layout: RefCell<String>,
    item_refs: RefCell<Vec<(gtk::Label, gtk::Label)>>,
    top_names: RefCell<Vec<String>>,
    top_refs: RefCell<Vec<(gtk::Label, gtk::ProgressBar)>>,
    safe: RefCell<(Vec<Target>, String)>,
    page: RefCell<glib::WeakRef<ResHxPage>>,
    pub more: More,
}

impl Lists {
    pub fn new() -> Rc<Self> {
        let hero = gtk::Box::new(gtk::Orientation::Horizontal, 24);
        hero.add_css_class("card");
        hero.add_css_class("hx-hero");
        let left = gtk::Box::new(gtk::Orientation::Vertical, 4);
        left.set_hexpand(true);
        left.append(&label("现在", "hx-hero-kicker"));
        let title = gtk::Box::new(gtk::Orientation::Horizontal, 0);
        let hero_pre = label("有 ", "hx-hero-title");
        let hero_count = label("-", "hx-hero-title");
        hero_count.add_css_class("hx-accent-text");
        let hero_post = label(" 项值得看一眼", "hx-hero-title");
        title.append(&hero_pre);
        title.append(&hero_count);
        title.append(&hero_post);
        left.append(&title);
        let hero_text = label("", "hx-hero-text");
        hero_text.set_wrap(true);
        left.append(&hero_text);
        let acts = gtk::Box::new(gtk::Orientation::Horizontal, 10);
        acts.set_valign(gtk::Align::Center);
        let all_button = button("查看全部", "hx-secondary");
        let end_button = gtk::Button::new();
        end_button.add_css_class("hx-primary");
        end_button.set_valign(gtk::Align::Center);
        let end_inner = gtk::Box::new(gtk::Orientation::Horizontal, 8);
        end_inner.append(&gtk::Image::from_icon_name("object-select-symbolic"));
        end_inner.append(&gtk::Label::new(None));
        end_button.set_child(Some(&end_inner));
        acts.append(&all_button);
        acts.append(&end_button);
        hero.append(&left);
        hero.append(&acts);

        let problem_card = gtk::Box::new(gtk::Orientation::Vertical, 0);
        problem_card.add_css_class("card");
        problem_card.set_valign(gtk::Align::Start);
        let head = gtk::Box::new(gtk::Orientation::Horizontal, 0);
        head.add_css_class("hx-card-head");
        head.append(&label("需要处理", "hx-card-title"));
        let note = label("按影响排序", "hx-card-note");
        note.set_hexpand(true);
        head.append(&note);
        let all_link = gtk::Button::new();
        all_link.add_css_class("hx-link");
        let link_inner = gtk::Box::new(gtk::Orientation::Horizontal, 2);
        link_inner.append(&gtk::Label::new(None));
        let chev = gtk::Image::from_icon_name("go-next-symbolic");
        chev.set_pixel_size(12);
        link_inner.append(&chev);
        all_link.set_child(Some(&link_inner));
        head.append(&all_link);
        let items = gtk::Box::new(gtk::Orientation::Vertical, 0);
        items.set_margin_bottom(8);
        problem_card.append(&head);
        problem_card.append(&items);

        let top_card = gtk::Box::new(gtk::Orientation::Vertical, 0);
        top_card.add_css_class("card");
        top_card.add_css_class("hx-card-body");
        let th = gtk::Box::new(gtk::Orientation::Horizontal, 0);
        th.add_css_class("hx-metric-label");
        let tt = gtk::Label::new(Some("占用最多"));
        tt.set_xalign(0.0);
        tt.set_hexpand(true);
        th.append(&tt);
        th.append(&label("内存 + 交换", "hx-metric-right"));
        let top_rows = gtk::Box::new(gtk::Orientation::Vertical, 0);
        top_rows.set_margin_top(6);
        top_card.append(&th);
        top_card.append(&top_rows);

        let lists = Rc::new(Self {
            hero,
            hero_count,
            hero_pre,
            hero_post,
            hero_text,
            end_button: end_button.clone(),
            problem_card,
            items,
            all_link: all_link.clone(),
            top_card,
            top_rows,
            layout: RefCell::default(),
            item_refs: RefCell::default(),
            top_names: RefCell::default(),
            top_refs: RefCell::default(),
            safe: RefCell::default(),
            page: RefCell::default(),
            more: RefCell::default(),
        });
        for b in [&all_button, &all_link] {
            let weak = Rc::downgrade(&lists);
            b.connect_clicked(move |_| {
                if let Some(f) = weak.upgrade().and_then(|l| l.more.borrow().clone()) {
                    f();
                }
            });
        }
        let weak = Rc::downgrade(&lists);
        end_button.connect_clicked(move |_| {
            let Some(l) = weak.upgrade() else { return };
            let Some(page) = l.page.borrow().upgrade() else {
                return;
            };
            let (targets, body) = l.safe.borrow().clone();
            if targets.is_empty() {
                return;
            }
            page.confirm_end(
                &format!("结束可以关的 {} 个进程?", targets.len()),
                &format!("{body}\n\n先发 SIGTERM, 5 秒后还在的发 SIGKILL"),
                targets,
            );
        });
        lists
    }

    pub fn set_hero(&self, text: &str, n: usize) {
        self.hero_pre.set_visible(n > 0);
        self.hero_post.set_visible(n > 0);
        set_if_changed(
            &self.hero_count,
            &if n > 0 {
                n.to_string()
            } else {
                "一切正常".into()
            },
        );
        if n == 0 {
            self.hero_count.remove_css_class("hx-accent-text");
        } else {
            self.hero_count.add_css_class("hx-accent-text");
        }
        set_if_changed(&self.hero_text, text);
    }

    pub fn apply(&self, page: &ResHxPage, data: &Rc<HxData>) {
        *self.page.borrow_mut() = page.downgrade();
        let a = &data.analysis;
        let safe_pids: Vec<i32> = data
            .problems
            .iter()
            .filter(|p| is_safe(p))
            .flat_map(|p| p.end_pids.iter().copied())
            .collect();
        let n_safe = data.problems.iter().filter(|p| is_safe(p)).count();
        *self.safe.borrow_mut() = target_lines(a, &safe_pids);
        self.end_button.set_visible(n_safe > 0);
        if let Some(l) = self
            .end_button
            .child()
            .and_then(|c| c.last_child())
            .and_downcast::<gtk::Label>()
        {
            set_if_changed(&l, &format!("结束可以关的 {n_safe} 项"));
        }
        if let Some(l) = self
            .all_link
            .child()
            .and_then(|c| c.first_child())
            .and_downcast::<gtk::Label>()
        {
            set_if_changed(&l, &format!("全部 {} 项", data.problems.len()));
        }
        self.apply_problems(page, a, &data.problems);
        self.apply_top(a);
    }

    fn apply_problems(&self, page: &ResHxPage, a: &Analysis, problems: &[Problem]) {
        let top: Vec<&Problem> = problems.iter().take(TOP_PROBLEMS).collect();
        let layout: String = top
            .iter()
            .map(|p| format!("{:?}|{}|{}|{:?}\n", p.kind, p.name, p.workspace, p.end_pids))
            .collect();
        if *self.layout.borrow() == layout {
            for ((sub, value), p) in self.item_refs.borrow().iter().zip(&top) {
                let (s, v) = item_text(p);
                set_markup_if_changed(sub, &s);
                set_if_changed(value, &v);
            }
            return;
        }
        while let Some(c) = self.items.first_child() {
            self.items.remove(&c);
        }
        let mut refs = Vec::new();
        for p in &top {
            let (row, sub, value) = self.item(page, a, p);
            self.items.append(&row);
            refs.push((sub, value));
        }
        if top.is_empty() {
            let empty = label("没有需要处理的", "hx-item-sub");
            empty.add_css_class("hx-item");
            self.items.append(&empty);
        }
        *self.item_refs.borrow_mut() = refs;
        *self.layout.borrow_mut() = layout;
    }

    fn item(
        &self,
        page: &ResHxPage,
        a: &Analysis,
        p: &Problem,
    ) -> (gtk::Box, gtk::Label, gtk::Label) {
        let row = gtk::Box::new(gtk::Orientation::Horizontal, 14);
        row.add_css_class("hx-item");
        row.set_tooltip_text(Some(&format!("{}\n\n{}", p.recommendation, p.summary)));
        let mono = if p.kind == ProblemKind::Crashes {
            "!".to_string()
        } else {
            monogram(&p.name, 2)
        };
        let exe = p
            .end_pids
            .first()
            .and_then(|pid| a.snap.procs.get(pid))
            .map(|proc| proc.info.exe_name().to_string())
            .unwrap_or_default();
        row.append(&tile(&[&exe, &p.name], &mono, 38));
        let text = gtk::Box::new(gtk::Orientation::Vertical, 1);
        text.set_hexpand(true);
        text.set_valign(gtk::Align::Center);
        let title = match p.kind {
            ProblemKind::Duplicate => format!("{} × {}", p.name, p.count),
            _ => p.name.clone(),
        };
        let t = label(&title, "hx-item-title");
        t.set_ellipsize(gtk::pango::EllipsizeMode::End);
        let (s, v) = item_text(p);
        let sub = label("", "hx-item-sub");
        sub.set_markup(&s);
        sub.set_ellipsize(gtk::pango::EllipsizeMode::End);
        text.append(&t);
        text.append(&sub);
        let value = label(&v, "hx-item-value");
        value.set_xalign(1.0);
        value.set_width_chars(7);
        row.append(&text);
        row.append(&value);

        let b = if !p.end_pids.is_empty() && p.kind != ProblemKind::Crashes {
            let text = match p.end_pids.len() {
                1 => "结束".to_string(),
                n => format!("结束 {n} 个"),
            };
            let b = button(&text, "hx-round");
            let (targets, body) = target_lines(a, &p.end_pids);
            let heading = format!("结束 {}?", p.name);
            let body = format!(
                "{}\n\n{body}\n\n先发 SIGTERM, 5 秒后还在的发 SIGKILL",
                p.recommendation
            );
            let page = page.downgrade();
            b.connect_clicked(move |_| {
                if let Some(page) = page.upgrade() {
                    page.confirm_end(&heading, &body, targets.clone());
                }
            });
            b
        } else {
            let b = button(
                if p.kind == ProblemKind::Crashes {
                    "查看"
                } else {
                    "说明"
                },
                "hx-round",
            );
            let more = self.more.borrow().clone();
            b.connect_clicked(move |_| {
                if let Some(f) = &more {
                    f();
                }
            });
            b
        };
        row.append(&b);
        (row, sub, value)
    }

    fn apply_top(&self, a: &Analysis) {
        let shares: Vec<(String, u64)> = group_shares(a)
            .into_iter()
            .filter(|(n, _)| n != "其他")
            .take(TOP_GROUPS)
            .collect();
        let names: Vec<String> = shares.iter().map(|(n, _)| n.clone()).collect();
        if *self.top_names.borrow() != names {
            while let Some(c) = self.top_rows.first_child() {
                self.top_rows.remove(&c);
            }
            let mut refs = Vec::new();
            for (i, name) in names.iter().enumerate() {
                let bare = name.rsplit_once(" x").map_or(name.as_str(), |(n, _)| n);
                let grid = gtk::Grid::new();
                grid.set_column_spacing(12);
                grid.set_margin_top(6);
                grid.set_margin_bottom(4);
                grid.attach(&tile(&[bare], &monogram(bare, 1), 26), 0, 0, 1, 2);
                let n = label(name, "hx-top-name");
                n.set_hexpand(true);
                n.set_ellipsize(gtk::pango::EllipsizeMode::End);
                let v = label("", "hx-top-name");
                v.add_css_class("hx-num");
                let bar = gtk::ProgressBar::new();
                bar.add_css_class("hx-topbar");
                if i == 0 {
                    bar.add_css_class("hx-first");
                }
                bar.set_margin_top(4);
                grid.attach(&n, 1, 0, 1, 1);
                grid.attach(&v, 2, 0, 1, 1);
                grid.attach(&bar, 1, 1, 2, 1);
                self.top_rows.append(&grid);
                refs.push((v, bar));
            }
            *self.top_refs.borrow_mut() = refs;
            *self.top_names.borrow_mut() = names;
        }
        let first = shares.first().map_or(1, |s| s.1.max(1)) as f64;
        for ((v, bar), (_, b)) in self.top_refs.borrow().iter().zip(&shares) {
            set_if_changed(v, &size(*b));
            bar.set_fraction(*b as f64 / first);
        }
    }
}

/// The item's second line (markup) and its value
fn item_text(p: &Problem) -> (String, String) {
    let value = match p.kind {
        ProblemKind::SustainedCpu => format!("{:.0}%", p.cpu_percent),
        ProblemKind::Crashes => format!("{} 次", p.count),
        _ => size(p.rss_bytes + p.swap_bytes),
    };
    let mut parts: Vec<String> = Vec::new();
    match p.kind {
        ProblemKind::Crashes => parts.push("最近 24 小时崩溃".into()),
        _ => {
            match p.safety {
                Some(Safety::Safe) => parts.push(format!(
                    "<span foreground=\"{}\">{}</span>",
                    if adw::StyleManager::default().is_dark() {
                        "#ff88ff"
                    } else {
                        "#b81fb9"
                    },
                    Safety::Safe.label()
                )),
                Some(s) => parts.push(s.label().into()),
                None => {}
            }
            let src = p
                .source
                .find(" (pid ")
                .map_or(p.source.as_str(), |i| &p.source[..i]);
            parts.push(markup_escape_text(src).to_string());
            if p.workspace != "-" {
                parts.push(markup_escape_text(&p.workspace).to_string());
            }
            parts.push(format!("已运行 {}", duration(p.runtime_secs)));
        }
    }
    (parts.join(" · "), value)
}
