//! App icons by .desktop entry: which Icon= belongs to a program, theme names worth trying, monograms

use std::collections::HashMap;
use std::path::{Path, PathBuf};
use std::sync::OnceLock;

static DESKTOP: OnceLock<HashMap<String, String>> = OnceLock::new();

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
pub fn desktop_icon(hint: &str) -> Option<String> {
    let key = hint.trim().to_lowercase();
    DESKTOP.get_or_init(scan_desktop_entries).get(&key).cloned()
}

/// Theme names worth trying for a program or app name, most specific first
pub fn candidates(hint: &str) -> Vec<String> {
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
