//! Removing what the user picked: safety checks, XDG trash, explicit permanent delete, a log of every removal

use std::fs::{self, OpenOptions};
use std::io::Write;
use std::os::unix::fs::MetadataExt;
use std::path::{Component, Path, PathBuf};

use serde::Serialize;

use super::suggest::Suggestion;

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize)]
#[serde(rename_all = "lowercase")]
pub enum Mode {
    Trash,
    Permanent,
}

/// Where removal may happen and where its traces go
pub struct Env {
    pub home: PathBuf,
    pub uid: u32,
    /// $XDG_DATA_HOME/Trash
    pub trash: PathBuf,
    /// Append-only record of removals
    pub log: PathBuf,
}

impl Env {
    pub fn from_system() -> Option<Env> {
        let home = PathBuf::from(std::env::var_os("HOME")?);
        let home = fs::canonicalize(&home).ok()?;
        let xdg = |var: &str, default: &str| {
            std::env::var_os(var)
                .map(PathBuf::from)
                .filter(|p| p.is_absolute())
                .unwrap_or_else(|| home.join(default))
        };
        Some(Env {
            trash: xdg("XDG_DATA_HOME", ".local/share").join("Trash"),
            log: xdg("XDG_STATE_HOME", ".local/state").join("hx-top/clean.log"),
            // SAFETY: getuid has no preconditions
            uid: unsafe { libc::getuid() },
            home,
        })
    }
}

#[derive(Debug, Clone, Serialize)]
pub struct Removed {
    pub path: PathBuf,
    pub bytes: u64,
    pub mode: Mode,
    #[serde(skip_serializing_if = "Option::is_none")]
    pub trashed_as: Option<PathBuf>,
}

#[derive(Debug, Default, Serialize)]
pub struct Report {
    pub removed: Vec<Removed>,
    /// Refused by a safety rule, untouched
    pub refused: Vec<(PathBuf, String)>,
    /// Tried and failed, possibly partly removed
    pub failed: Vec<(PathBuf, String)>,
}

impl Report {
    pub fn freed(&self) -> u64 {
        self.removed.iter().map(|r| r.bytes).sum()
    }
}

/// Why this path must not be removed this way, or None when it may
pub fn refusal(path: &Path, mode: Mode, s: &Suggestion, env: &Env) -> Option<String> {
    if s.info_only {
        return Some("只是显示信息, 不在这里清理".into());
    }
    if !path.is_absolute()
        || path
            .components()
            .any(|c| matches!(c, Component::ParentDir | Component::CurDir))
    {
        return Some("路径不是规范的绝对路径".into());
    }
    if path.components().any(|c| c.as_os_str() == ".git") {
        return Some("在 .git 里, 不动".into());
    }
    let Ok(md) = fs::symlink_metadata(path) else {
        return Some("已经不存在".into());
    };
    if md.file_type().is_symlink() {
        return Some("是符号链接, 不跟随也不删".into());
    }
    let parent = path.parent()?;
    match fs::canonicalize(parent) {
        Ok(real) if real == parent => {}
        _ => return Some("上级目录经过符号链接, 不动".into()),
    }
    if path == env.home {
        return Some("是主目录本身".into());
    }
    let in_home = path.starts_with(&env.home);
    let in_tmp = path.starts_with("/tmp") && path != Path::new("/tmp");
    if !in_home && !in_tmp {
        return Some("不在主目录里 (只允许主目录和自己的 /tmp 文件)".into());
    }
    if md.uid() != env.uid {
        return Some("不属于当前用户".into());
    }
    match mode {
        Mode::Permanent if !s.permanent_ok => Some("这一项只能移到回收站, 不能永久删除".into()),
        Mode::Trash if !s.trash_ok => Some("回收站里的东西只能永久删除".into()),
        Mode::Trash if path.starts_with(&env.trash) => Some("已经在回收站里".into()),
        _ => None,
    }
}

/// Percent-encodes everything but unreserved characters and '/', as the trash spec asks
fn encode_path(p: &Path) -> String {
    let mut out = String::new();
    for b in p.as_os_str().as_encoded_bytes() {
        match b {
            b'A'..=b'Z' | b'a'..=b'z' | b'0'..=b'9' | b'-' | b'_' | b'.' | b'~' | b'/' => {
                out.push(*b as char)
            }
            _ => out.push_str(&format!("%{b:02X}")),
        }
    }
    out
}

pub fn local_time() -> String {
    let now = std::time::SystemTime::now()
        .duration_since(std::time::UNIX_EPOCH)
        .map_or(0, |d| d.as_secs()) as libc::time_t;
    // SAFETY: localtime_r writes into the zeroed tm we own
    let mut tm: libc::tm = unsafe { std::mem::zeroed() };
    unsafe { libc::localtime_r(&now, &mut tm) };
    format!(
        "{:04}-{:02}-{:02}T{:02}:{:02}:{:02}",
        tm.tm_year + 1900,
        tm.tm_mon + 1,
        tm.tm_mday,
        tm.tm_hour,
        tm.tm_min,
        tm.tm_sec
    )
}

/// Moves into the home trash with rename(2); another filesystem is refused rather than copied
fn trash(path: &Path, env: &Env) -> Result<PathBuf, String> {
    let files = env.trash.join("files");
    let info = env.trash.join("info");
    fs::create_dir_all(&files).map_err(|e| format!("建不了回收站目录: {e}"))?;
    fs::create_dir_all(&info).map_err(|e| format!("建不了回收站目录: {e}"))?;
    let dev = |p: &Path| fs::metadata(p).map(|m| m.dev()).ok();
    if dev(path) != dev(&files) {
        return Err("和回收站不在同一个文件系统, 没有移动".into());
    }
    let base = path
        .file_name()
        .map(|n| n.to_string_lossy().into_owned())
        .unwrap_or_else(|| "item".into());
    for n in 1..10_000 {
        let name = if n == 1 {
            base.clone()
        } else {
            format!("{base}.{n}")
        };
        let info_path = info.join(format!("{name}.trashinfo"));
        // the info file is created first and exclusively, which reserves the name
        let Ok(mut f) = OpenOptions::new()
            .write(true)
            .create_new(true)
            .open(&info_path)
        else {
            continue;
        };
        let body = format!(
            "[Trash Info]\nPath={}\nDeletionDate={}\n",
            encode_path(path),
            local_time()
        );
        let target = files.join(&name);
        if target.exists() || f.write_all(body.as_bytes()).is_err() {
            let _ = fs::remove_file(&info_path);
            continue;
        }
        return match fs::rename(path, &target) {
            Ok(()) => Ok(target),
            Err(e) => {
                let _ = fs::remove_file(&info_path);
                Err(format!("移动失败: {e}"))
            }
        };
    }
    Err("回收站里同名的太多".into())
}

/// remove_dir_all never follows symlinks inside the tree
fn delete(path: &Path, contents_only: bool) -> Result<(), String> {
    let rm = |p: &Path| -> std::io::Result<()> {
        if fs::symlink_metadata(p)?.is_dir() {
            fs::remove_dir_all(p)
        } else {
            fs::remove_file(p)
        }
    };
    if contents_only {
        for e in fs::read_dir(path).map_err(|e| e.to_string())? {
            let e = e.map_err(|e| e.to_string())?;
            rm(&e.path()).map_err(|err| format!("{}: {err}", e.path().display()))?;
        }
        Ok(())
    } else {
        rm(path).map_err(|e| e.to_string())
    }
}

fn log(env: &Env, r: &Removed) {
    let line = format!(
        "{} {} {} {}\n",
        local_time(),
        match r.mode {
            Mode::Trash => "trash",
            Mode::Permanent => "delete",
        },
        r.bytes,
        r.path.display()
    );
    if let Some(dir) = env.log.parent() {
        let _ = fs::create_dir_all(dir);
    }
    if let Ok(mut f) = OpenOptions::new().create(true).append(true).open(&env.log) {
        let _ = f.write_all(line.as_bytes());
    }
}

/// Removes the picked suggestions one by one; every check runs again right before each removal
pub fn clean(items: &[Suggestion], mode: Mode, env: &Env) -> Report {
    let mut report = Report::default();
    for s in items {
        if let Some(why) = refusal(&s.path, mode, s, env) {
            report.refused.push((s.path.clone(), why));
            continue;
        }
        // emptying the trash keeps its files/ and info/ folders
        let result = match mode {
            Mode::Trash => trash(&s.path, env).map(Some),
            Mode::Permanent if s.rule == "trash" => ["files", "info", "expunged"]
                .iter()
                .map(|d| s.path.join(d))
                .filter(|d| d.is_dir())
                .try_for_each(|d| delete(&d, true))
                .map(|()| None),
            Mode::Permanent => delete(&s.path, false).map(|()| None),
        };
        match result {
            Ok(trashed_as) => {
                let r = Removed {
                    path: s.path.clone(),
                    bytes: s.bytes,
                    mode,
                    trashed_as,
                };
                log(env, &r);
                report.removed.push(r);
            }
            Err(e) => report.failed.push((s.path.clone(), e)),
        }
    }
    report
}
