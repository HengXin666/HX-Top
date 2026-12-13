//! App tiles: the app's icon from the icon theme when it has one, else a monogram; lookups are cached

use std::cell::RefCell;
use std::collections::HashMap;

use adw::prelude::*;

thread_local! {
    static ICONS: RefCell<HashMap<String, Option<String>>> = RefCell::new(HashMap::new());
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
    let found = theme.and_then(|t| {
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
        let img = gtk::Image::from_icon_name(&name);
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
    fn theme_names_include_known_aliases() {
        assert!(candidates("VS Code").contains(&"visual-studio-code".to_string()));
        assert!(candidates("Firefox").contains(&"firefox".to_string()));
    }
}
