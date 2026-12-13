//! Device pages of one kind share a sidebar line; a page of a kind with several devices carries a
//! segmented switch in its header that moves between them

use adw::prelude::*;
use gtk::glib;

use crate::ui::widgets::stack_sidebar::ResStackSidebar;

/// Sidebar names of the device kinds, keyed by the tab id prefix of their pages
const KINDS: [(&str, &str); 5] = [
    ("gpu", "显卡"),
    ("drive", "磁盘"),
    ("network", "网络"),
    ("battery", "电池"),
    ("npu", "NPU"),
];

/// The kind key and sidebar name for a page's tab id; None for pages that stand alone
pub fn kind(tab_id: &str) -> Option<(&'static str, &'static str)> {
    let (prefix, _) = tab_id.split_once('-')?;
    KINDS.iter().find(|(k, _)| *k == prefix).copied()
}

/// "NVIDIA GeForce RTX 4080 Laptop GPU" -> "RTX 4080 Laptop", "Intel(R) UHD Graphics" -> "Intel UHD"
pub fn short_gpu_name(name: &str) -> String {
    let mut s = name
        .replace("(R)", "")
        .replace("(TM)", "")
        .replace("(tm)", "");
    for w in ["NVIDIA ", "GeForce ", "Corporation ", " Graphics", " GPU"] {
        s = s.replace(w, " ");
    }
    s.split_whitespace().collect::<Vec<_>>().join(" ")
}

/// What a device is called on the switch: GPUs by short name, disks by size, NICs by interface
fn label(kind: &str, content: &gtk::Widget, title: &str) -> String {
    let tab_id = content.property::<String>("tab_id");
    match kind {
        "gpu" => short_gpu_name(title),
        "drive" => content.property::<String>("tab_name"),
        "network" => tab_id
            .split_once('-')
            .map_or(tab_id.clone(), |(_, n)| n.to_string()),
        _ => title.to_string(),
    }
}

fn ord(content: &gtk::Widget) -> (u32, u32) {
    (
        content.property::<u32>("primary_ord"),
        content.property::<u32>("secondary_ord"),
    )
}

fn find_class(root: &gtk::Widget, class: &str) -> Option<gtk::Widget> {
    if root.has_css_class(class) {
        return Some(root.clone());
    }
    let mut child = root.first_child();
    while let Some(c) = child {
        if let Some(found) = find_class(&c, class) {
            return Some(found);
        }
        child = c.next_sibling();
    }
    None
}

/// Keeps the switches current as device pages come and go; call after the chrome is installed, so
/// headers are set up before the switches go in
pub fn install(stack: &gtk::Stack, sidebar: &ResStackSidebar) {
    let pending = std::rc::Rc::new(std::cell::Cell::new(false));
    let schedule = {
        let stack = stack.downgrade();
        let sidebar = sidebar.downgrade();
        move || {
            if pending.replace(true) {
                return;
            }
            let (stack, sidebar, pending) = (stack.clone(), sidebar.clone(), pending.clone());
            glib::idle_add_local_once(move || {
                pending.set(false);
                if let (Some(st), Some(sb)) = (stack.upgrade(), sidebar.upgrade()) {
                    sync(&st, &sb);
                }
            });
        }
    };
    schedule();
    stack
        .pages()
        .connect_items_changed(move |_, _, _, _| schedule());
}

struct Member {
    page: adw::ToolbarView,
    title: adw::WindowTitle,
    head: gtk::Box,
    label: String,
}

/// Puts a switch into the header of every device page whose kind has more than one page and takes
/// it out where only one is left; run after pages are added or removed and their headers are set up
pub fn sync(stack: &gtk::Stack, sidebar: &ResStackSidebar) {
    let mut groups: Vec<(
        &'static str,
        &'static str,
        Vec<(gtk::Widget, adw::ToolbarView)>,
    )> = Vec::new();
    for page in stack.pages().iter::<gtk::StackPage>().flatten() {
        let Some(toolbar) = page.child().downcast::<adw::ToolbarView>().ok() else {
            continue;
        };
        let Some(content) = toolbar.content() else {
            continue;
        };
        let Some((key, name)) = kind(&content.property::<String>("tab_id")) else {
            continue;
        };
        match groups.iter_mut().find(|(k, _, _)| *k == key) {
            Some((_, _, list)) => list.push((content, toolbar)),
            None => groups.push((key, name, vec![(content, toolbar)])),
        }
    }
    for (key, name, mut list) in groups {
        list.sort_by_key(|(c, _)| ord(c));
        let members: Vec<Member> = list
            .into_iter()
            .filter_map(|(content, page)| {
                let head = find_class(page.upcast_ref(), "hx-head")?.downcast().ok()?;
                let header = find_class(page.upcast_ref(), "hx-page-head")?
                    .downcast::<adw::HeaderBar>()
                    .ok()?;
                let title = header.title_widget()?.downcast::<adw::WindowTitle>().ok()?;
                // the hidden title keeps the device name in its tooltip once it shows the kind
                let device = match title.tooltip_text() {
                    Some(t) => t.to_string(),
                    None => title.title().to_string(),
                };
                title.set_tooltip_text(Some(&device));
                let label = label(key, &content, &device);
                Some(Member {
                    page,
                    title,
                    head,
                    label,
                })
            })
            .collect();
        for m in &members {
            if let Some(old) = find_class(m.head.upcast_ref(), "hx-dev-seg") {
                m.head.remove(&old);
            }
            if members.len() < 2 {
                if let Some(device) = m.title.tooltip_text() {
                    m.title.set_title(&device);
                }
                continue;
            }
            m.title.set_title(name);
            m.head.append(&switch(&members, &m.page, sidebar));
        }
    }
}

fn switch(members: &[Member], own: &adw::ToolbarView, sidebar: &ResStackSidebar) -> gtk::Box {
    let seg = gtk::Box::new(gtk::Orientation::Horizontal, 0);
    seg.add_css_class("hx-seg");
    seg.add_css_class("hx-dev-seg");
    seg.set_valign(gtk::Align::Center);
    let buttons: Vec<gtk::ToggleButton> = members
        .iter()
        .map(|m| gtk::ToggleButton::with_label(&m.label))
        .collect();
    let own_button = members
        .iter()
        .position(|m| &m.page == own)
        .map(|i| buttons[i].clone());
    for (i, (m, b)) in members.iter().zip(&buttons).enumerate() {
        if i > 0 {
            b.set_group(buttons.first());
        }
        b.set_active(&m.page == own);
        seg.append(b);
    }
    for (m, b) in members.iter().zip(&buttons) {
        if &m.page == own {
            continue;
        }
        let target = m.page.clone();
        let sidebar = sidebar.downgrade();
        let own_button = own_button.clone();
        b.connect_toggled(move |b| {
            if !b.is_active() {
                return;
            }
            let target = target.clone();
            let sidebar = sidebar.clone();
            let own_button = own_button.clone();
            glib::idle_add_local_once(move || {
                if let Some(s) = sidebar.upgrade() {
                    s.show_device(target.upcast_ref());
                }
                // this page's switch shows this page again for when it comes back
                if let Some(o) = own_button {
                    o.set_active(true);
                }
            });
        });
    }
    seg
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn gpu_names_shorten() {
        assert_eq!(
            short_gpu_name("NVIDIA GeForce RTX 4080 Laptop GPU"),
            "RTX 4080 Laptop"
        );
        assert_eq!(short_gpu_name("Intel(R) UHD Graphics"), "Intel UHD");
        assert_eq!(short_gpu_name("AMD Radeon 780M"), "AMD Radeon 780M");
    }

    #[test]
    fn kinds_come_from_tab_id_prefixes() {
        assert_eq!(kind("gpu-0000:01:00.0").map(|k| k.1), Some("显卡"));
        assert_eq!(kind("network-wlan0").map(|k| k.1), Some("网络"));
        assert_eq!(kind("overview"), None);
        assert_eq!(kind("process-table"), None);
    }
}
