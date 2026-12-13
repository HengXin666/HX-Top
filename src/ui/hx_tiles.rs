//! App tiles: the icon of the app's .desktop entry or the icon theme when it has one, else a
//! monogram; lookups are cached

use std::cell::{OnceCell, RefCell};
use std::collections::HashMap;
use std::path::{Path, PathBuf};

use adw::prelude::*;

thread_local! {
    static ICONS: RefCell<HashMap<String, Option<String>>> = RefCell::new(HashMap::new());
    static DESKTOP: OnceCell<HashMap<String, String>> = const { OnceCell::new() };
}

fn application_dirs() -> Vec<PathBuf> {
    let home = std::env::var_os("HOME")
        .map(PathBuf::from)
        .unwrap_or_default();
    let data_home = std::env::var_os("XDG_DATA_HOME")
        .map(PathBuf::from)
        .unwrap_or_else(|| home.join(".local/share"));
    let data_dirs = std::env::var("XDG_DATA_DIRS")
        .ok()
        .filter(|s| !s.is_empty())
        .unwrap_or_else(|| "/usr/local/share:/usr/share".into());
    std::iter::once(data_home)
        .chain(data_dirs.split(':').map(PathBuf::from))
        .map(|d| d.join("applications"))
        .collect()
}

/// The program an Exec= line runs: "env A=1 /opt/x/bin/foo %U" -> "foo"
fn exec_program(exec: &str) -> Option<String> {
    let prog = exec
        .split_whitespace()
        .map(|t| t.trim_matches('"'))
        .find(|t| *t != "env" && !t.contains('=') && !t.starts_with('-'))?;
    let name = Path::new(prog).file_name()?.to_str()?.to_lowercase();
    (name != "flatpak" && !name.is_empty()).then_some(name)
}

/// Program name and StartupWMClass -> Icon= of every .desktop entry; the first dir that has one wins
fn parse_desktop(text: &str, out: &mut HashMap<String, String>) {
    let (mut exec, mut icon, mut wm) = (None, None, None);
    let mut in_entry = false;
    for line in text.lines() {
        let line = line.trim();
        if line.starts_with('[') {
            in_entry = line == "[Desktop Entry]";
            continue;
        }
        if !in_entry {
            continue;
        }
        if let Some(v) = line.strip_prefix("Exec=") {
            exec = exec_program(v);
        } else if let Some(v) = line.strip_prefix("Icon=") {
            icon = Some(v.trim().to_string());
        } else if let Some(v) = line.strip_prefix("StartupWMClass=") {
            wm = Some(v.trim().to_lowercase());
        }
    }
    let Some(icon) = icon.filter(|i| !i.is_empty()) else {
        return;
    };
    for key in [exec, wm].into_iter().flatten() {
        out.entry(key).or_insert_with(|| icon.clone());
    }
}

fn scan_desktop_entries() -> HashMap<String, String> {
    let mut out = HashMap::new();
    for dir in application_dirs() {
        let Ok(entries) = std::fs::read_dir(&dir) else {
            continue;
        };
        for e in entries.flatten() {
            let path = e.path();
            if path.extension().is_some_and(|x| x == "desktop") {
                if let Ok(text) = std::fs::read_to_string(&path) {
                    parse_desktop(&text, &mut out);
                }
            }
        }
    }
    out
}

/// Icon= of the .desktop entry that runs this program, scanned once per process
fn desktop_icon(hint: &str) -> Option<String> {
    let key = hint.trim().to_lowercase();
    DESKTOP.with(|d| d.get_or_init(scan_desktop_entries).get(&key).cloned())
}

/// Theme names worth trying for a program or app name, most specific first
fn candidates(hint: &str) -> Vec<String> {
    let lower = hint.trim().to_lowercase();
    let first = lower
        .split([' ', '·', '/'])
        .next()
        .unwrap_or("")
        .to_string();
    let mut out = match lower.as_str() {
        "vs code" | "code" | "code-oss" => {
            vec!["visual-studio-code".into(), "vscode".into(), "code".into()]
        }
        "jetbrains" => vec!["jetbrains-toolbox".into()],
        "gnome terminal" => vec!["org.gnome.terminal".into()],
        "konsole" => vec!["utilities-terminal".into()],
        _ => Vec::new(),
    };
    out.push(lower.replace(' ', "-"));
    if !first.is_empty() {
        out.push(first.clone());
        out.push(format!("org.kde.{first}"));
    }
    out.dedup();
    out
}

/// The theme icon name for this hint, if the theme has one; cached per hint
fn icon_name(hint: &str) -> Option<String> {
    if let Some(found) = ICONS.with(|c| c.borrow().get(hint).cloned()) {
        return found;
    }
    let theme = gtk::gdk::Display::default().map(|d| gtk::IconTheme::for_display(&d));
    let from_desktop = desktop_icon(hint).filter(|icon| {
        if icon.starts_with('/') {
            Path::new(icon).is_file()
        } else {
            theme.as_ref().is_some_and(|t| t.has_icon(icon))
        }
    });
    let found = from_desktop.or_else(|| {
        let t = theme?;
        candidates(hint)
            .into_iter()
            .filter(|n| !n.is_empty() && n.chars().all(|c| c.is_ascii_graphic()))
            .find(|n| t.has_icon(n))
    });
    ICONS.with(|c| c.borrow_mut().insert(hint.to_string(), found.clone()));
    found
}

/// One or two letters for a name: "Python 脚本" -> "Py", "BotArk" -> "B"
pub fn monogram(name: &str, letters: usize) -> String {
    let word: String = name
        .trim()
        .chars()
        .take_while(|c| !c.is_whitespace())
        .collect();
    let mut chars = word
        .chars()
        .filter(|c| c.is_alphanumeric() || !c.is_ascii());
    let Some(first) = chars.next() else {
        return "?".into();
    };
    let mut out: String = first.to_uppercase().collect();
    if letters > 1 && first.is_ascii() {
        if let Some(second) = chars.next().filter(char::is_ascii_alphabetic) {
            out.extend(second.to_lowercase());
        }
    }
    out
}

/// A square tile of `size` px: the first hint the theme has an icon for, else `mono` as a monogram
pub fn tile(hints: &[&str], mono: &str, size: i32) -> gtk::Widget {
    let b = gtk::Box::new(gtk::Orientation::Horizontal, 0);
    b.set_size_request(size, size);
    b.set_valign(gtk::Align::Center);
    b.set_halign(gtk::Align::Center);
    // the centered child must not make the tile take spare width
    b.set_hexpand(false);
    b.set_vexpand(false);
    b.add_css_class("hx-tile");
    if let Some(name) = hints.iter().find_map(|h| icon_name(h)) {
        let img = if name.starts_with('/') {
            gtk::Image::from_file(&name)
        } else {
            gtk::Image::from_icon_name(&name)
        };
        img.set_pixel_size(size - size / 5);
        img.set_hexpand(true);
        img.set_halign(gtk::Align::Center);
        b.append(&img);
    } else {
        b.add_css_class("hx-mono");
        let l = gtk::Label::new(Some(mono));
        l.set_hexpand(true);
        l.set_halign(gtk::Align::Center);
        l.set_valign(gtk::Align::Center);
        let px = (size * 2 / 5).max(10);
        let attrs = gtk::pango::AttrList::new();
        attrs.insert(gtk::pango::AttrSize::new_size_absolute(
            px * gtk::pango::SCALE,
        ));
        l.set_attributes(Some(&attrs));
        b.append(&l);
    }
    b.upcast()
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn monograms_take_the_first_letters() {
        assert_eq!(monogram("Python 脚本", 2), "Py");
        assert_eq!(monogram("drkonqi-coredump-launcher × 16", 2), "Dr");
        assert_eq!(monogram("BotArk", 1), "B");
        assert_eq!(monogram("容器 9cfef700cc43", 2), "容");
        assert_eq!(monogram("", 2), "?");
    }

    #[test]
    fn desktop_entries_map_programs_to_icons() {
        let mut m = HashMap::new();
        parse_desktop(
            "[Desktop Entry]\nExec=env FOO=1 /opt/clash/bin/Clash-Verge %U\nIcon=clash-verge\nStartupWMClass=clash-verge\n[Desktop Action new]\nExec=other\nIcon=nope\n",
            &mut m,
        );
        assert_eq!(
            m.get("clash-verge").map(String::as_str),
            Some("clash-verge")
        );
        assert!(!m.contains_key("other"));
        assert_eq!(exec_program("flatpak run org.x.Y"), None);
        assert_eq!(
            exec_program("\"/usr/bin/code\" --new-window %F"),
            Some("code".into())
        );
    }

    #[test]
    fn theme_names_include_known_aliases() {
        assert!(candidates("VS Code").contains(&"visual-studio-code".to_string()));
        assert!(candidates("Firefox").contains(&"firefox".to_string()));
    }
}
