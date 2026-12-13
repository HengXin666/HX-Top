//! The Storage page's cleanup list: suggestions, selection, the confirm dialog and removal

use std::collections::HashSet;
use std::path::PathBuf;
use std::rc::Rc;
use std::sync::Arc;

use adw::prelude::*;
use gtk::glib;

use crate::hx::storage;
use crate::hx::storage::clean::{self, Env, Mode};
use crate::hx::storage::scan::Tree;
use crate::hx::storage::suggest::{self, Suggestion};

use super::hx_overview_parts::size;
use super::hx_storage::StorageView;
use super::hx_storage_parts as parts;

/// Suggestions shown before "show the rest"; the largest come first
const SHOWN: usize = 12;

impl StorageView {
    pub(super) fn load_suggestions(self: &Rc<Self>, tree: Arc<Tree>) {
        self.clean_card.set_visible(true);
        self.clean_list.remove_all();
        self.clean_list
            .append(&parts::note_row("正在找可以清理的东西…"));
        let weak = Rc::downgrade(self);
        glib::spawn_future_local(async move {
            let list = gtk::gio::spawn_blocking(move || {
                storage::home()
                    .map(|home| suggest::suggest(Some(&tree), &home))
                    .unwrap_or_default()
            })
            .await
            .unwrap_or_default();
            if let Some(v) = weak.upgrade() {
                let mut st = v.state.borrow_mut();
                st.selected.clear();
                st.show_all = false;
                st.suggestions = list;
                drop(st);
                v.render_suggestions();
            }
        });
    }

    pub(super) fn render_suggestions(self: &Rc<Self>) {
        self.clean_list.remove_all();
        let list = self.state.borrow().suggestions.clone();
        if list.is_empty() {
            self.clean_list
                .append(&parts::note_row("没找到明显可以清理的东西"));
        }
        if self.demo.as_deref() == Some("confirm") && self.state.borrow().selected.is_empty() {
            let picks = list.iter().filter(|s| !s.info_only && s.trash_ok).take(3);
            let ids: Vec<String> = picks.map(|s| s.id.clone()).collect();
            self.state.borrow_mut().selected.extend(ids);
            let weak = Rc::downgrade(self);
            glib::idle_add_local_once(move || {
                if let Some(v) = weak.upgrade() {
                    v.confirm_clean();
                }
            });
        }
        let (selected, show_all) = {
            let st = self.state.borrow();
            (st.selected.clone(), st.show_all)
        };
        let shown = if show_all {
            list.len()
        } else {
            SHOWN.min(list.len())
        };
        for s in &list[..shown] {
            let (weak, id) = (Rc::downgrade(self), s.id.clone());
            let active = selected.contains(&s.id);
            self.clean_list
                .append(&parts::suggestion_row(s, active, move |on| {
                    if let Some(v) = weak.upgrade() {
                        let mut st = v.state.borrow_mut();
                        if on {
                            st.selected.insert(id.clone());
                        } else {
                            st.selected.remove(&id);
                        }
                        drop(st);
                        v.update_footer();
                    }
                }));
        }
        if shown < list.len() {
            let rest = &list[shown..];
            let more = gtk::Button::with_label(&format!(
                "显示其余 {} 项, 共 {}",
                rest.len(),
                size(rest.iter().map(|s| s.bytes).sum())
            ));
            more.add_css_class("flat");
            let weak = Rc::downgrade(self);
            more.connect_clicked(move |_| {
                if let Some(v) = weak.upgrade() {
                    v.state.borrow_mut().show_all = true;
                    v.render_suggestions();
                }
            });
            let row = gtk::ListBoxRow::new();
            row.set_child(Some(&more));
            row.set_activatable(false);
            self.clean_list.append(&row);
        }
        self.update_footer();
    }

    pub(super) fn picked(&self) -> Vec<Suggestion> {
        let st = self.state.borrow();
        st.suggestions
            .iter()
            .filter(|s| st.selected.contains(&s.id))
            .cloned()
            .collect()
    }

    pub(super) fn update_footer(&self) {
        let picked = self.picked();
        let total: u64 = picked.iter().map(|s| s.bytes).sum();
        self.selected_label.set_text(&if picked.is_empty() {
            "默认移到回收站; 永久删除只对标明安全的缓存开放".to_string()
        } else {
            format!("已选 {} 项, 共 {}", picked.len(), size(total))
        });
        self.clean_button.set_sensitive(!picked.is_empty());
    }

    pub(super) fn confirm_clean(self: &Rc<Self>) {
        let items = self.picked();
        if items.is_empty() {
            return;
        }
        let dialog = parts::confirm_dialog(&items);
        let weak = Rc::downgrade(self);
        dialog.connect_response(None, move |_, response| {
            let mode = match response {
                "trash" => Mode::Trash,
                "delete" => Mode::Permanent,
                _ => return,
            };
            if let Some(v) = weak.upgrade() {
                v.run_clean(items.clone(), mode);
            }
        });
        dialog.present(Some(&self.root));
    }

    pub(super) fn run_clean(self: &Rc<Self>, items: Vec<Suggestion>, mode: Mode) {
        let weak = Rc::downgrade(self);
        self.clean_button.set_sensitive(false);
        glib::spawn_future_local(async move {
            let report = gtk::gio::spawn_blocking(move || {
                Env::from_system().map(|env| clean::clean(&items, mode, &env))
            })
            .await
            .ok()
            .flatten();
            let Some(v) = weak.upgrade() else { return };
            let Some(report) = report else {
                v.toast("读不到主目录, 什么也没动");
                return;
            };
            let verb = match mode {
                Mode::Trash => "移到回收站",
                Mode::Permanent => "永久删除",
            };
            let mut text = format!(
                "{verb} {} 项, 共 {}",
                report.removed.len(),
                size(report.freed())
            );
            if let Some((p, why)) = report.refused.first().or(report.failed.first()) {
                text.push_str(&format!(
                    "; {} 项没动 ({}: {why})",
                    report.refused.len() + report.failed.len(),
                    p.display()
                ));
            }
            v.toast(&text);
            {
                let mut st = v.state.borrow_mut();
                let gone: HashSet<&PathBuf> = report.removed.iter().map(|r| &r.path).collect();
                st.suggestions.retain(|s| !gone.contains(&s.path));
                st.selected.clear();
            }
            v.render_suggestions();
            v.refresh_filesystems();
            v.status.set_text("清理过了; 重新扫描后上面的数字才会更新");
        });
    }
}
