//! AppImage self-update: the latest GitHub release (from the releases/latest redirect, which has no
//! API rate limit), its .zsync for length and SHA-1, a verified download next to $APPIMAGE and an
//! atomic rename over it; curl does the HTTP, only when asked

use std::io::Read;
use std::os::unix::fs::PermissionsExt;
use std::path::{Path, PathBuf};
use std::process::{Command, Stdio};
use std::time::{Duration, SystemTime, UNIX_EPOCH};

use serde::Serialize;

pub const RELEASES: &str = "https://github.com/HengXin666/HX-Top/releases";
const DAY_SECS: u64 = 24 * 60 * 60;

/// How this copy was installed, which decides who updates it
#[derive(Debug, Clone, PartialEq, Eq, Serialize)]
#[serde(tag = "kind", content = "path", rename_all = "lowercase")]
pub enum Install {
    AppImage(PathBuf),
    Flatpak,
    Package,
}

impl Install {
    pub fn detect() -> Self {
        if let Some(p) = std::env::var_os("APPIMAGE").map(PathBuf::from) {
            if p.is_file() {
                return Self::AppImage(p);
            }
        }
        if std::env::var_os("FLATPAK_ID").is_some() || Path::new("/.flatpak-info").exists() {
            return Self::Flatpak;
        }
        Self::Package
    }

    /// Why this copy does not update itself, for every install that is not an AppImage
    pub fn managed_by(&self) -> Option<&'static str> {
        match self {
            Self::AppImage(_) => None,
            Self::Flatpak => Some("Flatpak 版由 Flatpak 更新: flatpak update"),
            Self::Package => {
                Some("这份 HX-Top 不是 AppImage, 更新请用安装它的软件包管理器或重新编译")
            }
        }
    }
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize)]
pub struct Release {
    pub tag: String,
    pub version: String,
    pub asset: String,
    pub url: String,
    pub size: u64,
    /// Hex SHA-1 of the whole AppImage, from its .zsync
    pub sha1: String,
    pub page: String,
}

/// "v1.2.3-rc1" -> [1, 2, 3]; anything after '-' or '+' is ignored
fn parts(v: &str) -> Vec<u64> {
    v.trim()
        .trim_start_matches('v')
        .split(['-', '+'])
        .next()
        .unwrap_or("")
        .split('.')
        .map(|p| p.parse().unwrap_or(0))
        .collect()
}

pub fn is_newer(latest: &str, current: &str) -> bool {
    let (mut a, mut b) = (parts(latest), parts(current));
    let n = a.len().max(b.len());
    a.resize(n, 0);
    b.resize(n, 0);
    a > b
}

/// "https://github.com/o/r/releases/tag/v0.2.0" -> "v0.2.0"; None when there is no release yet
pub fn tag_from_redirect(url: &str) -> Option<String> {
    let tag = url
        .trim()
        .split_once("/releases/tag/")?
        .1
        .trim_end_matches('/');
    (!tag.is_empty()).then(|| tag.to_string())
}

/// Length and SHA-1 from the header lines of a .zsync file
pub fn parse_zsync(head: &str) -> Result<(u64, String), String> {
    let mut len = None;
    let mut sha1 = None;
    for line in head.lines().take_while(|l| !l.is_empty()) {
        match line.split_once(": ") {
            Some(("Length", v)) => len = v.trim().parse().ok(),
            Some(("SHA-1", v)) => sha1 = Some(v.trim().to_lowercase()),
            _ => {}
        }
    }
    match (len, sha1) {
        (Some(l), Some(h)) if h.len() == 40 => Ok((l, h)),
        _ => Err(".zsync 里没有 Length 和 SHA-1".into()),
    }
}

/// A host program run without the AppImage's bundled library path
fn host(program: &str) -> Command {
    let mut c = Command::new(program);
    if let (Ok(dir), Ok(paths)) = (std::env::var("APPDIR"), std::env::var("LD_LIBRARY_PATH")) {
        let kept: Vec<&str> = paths.split(':').filter(|p| !p.starts_with(&dir)).collect();
        c.env("LD_LIBRARY_PATH", kept.join(":"));
    }
    c
}

fn curl(args: &[&str]) -> Result<Vec<u8>, String> {
    let out = host("curl")
        .args(["-sSfL", "--max-time", "20"])
        .args(args)
        .output()
        .map_err(|e| format!("运行 curl 失败: {e}"))?;
    if !out.status.success() {
        return Err(String::from_utf8_lossy(&out.stderr).trim().to_string());
    }
    Ok(out.stdout)
}

/// The latest release tag; `HX_TOP_RELEASES=file:///dir` reads it from dir/latest instead (tests)
fn latest_tag(base: &str) -> Result<String, String> {
    if let Some(dir) = base.strip_prefix("file://") {
        return std::fs::read_to_string(Path::new(dir).join("latest"))
            .map(|t| t.trim().to_string())
            .map_err(|e| e.to_string());
    }
    let url = curl(&[
        "-o",
        "/dev/null",
        "-w",
        "%{url_effective}",
        &format!("{base}/latest"),
    ])?;
    tag_from_redirect(&String::from_utf8_lossy(&url)).ok_or_else(|| "还没有发布版本".to_string())
}

pub fn latest() -> Result<Release, String> {
    let base = std::env::var("HX_TOP_RELEASES").unwrap_or_else(|_| RELEASES.to_string());
    let tag = latest_tag(&base).map_err(|e| format!("查询最新版本失败: {e}"))?;
    let version = tag.trim_start_matches('v').to_string();
    let asset = format!("HX-Top-{version}-x86_64.AppImage");
    let url = format!("{base}/download/{tag}/{asset}");
    let zsync = curl(&["-r", "0-1023", &format!("{url}.zsync")])
        .map_err(|e| format!("读取 {asset}.zsync 失败: {e}"))?;
    let (size, sha1) = parse_zsync(&String::from_utf8_lossy(&zsync))?;
    Ok(Release {
        page: format!("{base}/tag/{tag}"),
        tag,
        version,
        asset,
        url,
        size,
        sha1,
    })
}

#[derive(Debug, Clone, Serialize)]
pub struct Check {
    pub current: String,
    pub install: Install,
    pub latest: Option<Release>,
    pub update_available: bool,
    /// Set when this install is updated by something else
    pub managed_by: Option<&'static str>,
}

pub fn check(current: &str) -> Result<Check, String> {
    let install = Install::detect();
    let managed_by = install.managed_by();
    let latest = latest()?;
    Ok(Check {
        current: current.to_string(),
        update_available: is_newer(&latest.version, current),
        install,
        latest: Some(latest),
        managed_by,
    })
}

/// An AppImage is an ELF with "AI" 2 at byte 8
fn looks_like_appimage(path: &Path) -> bool {
    let mut head = [0u8; 11];
    std::fs::File::open(path)
        .and_then(|mut f| f.read_exact(&mut head))
        .is_ok()
        && head[..4] == *b"\x7fELF"
        && head[8..11] == *b"AI\x02"
}

fn sha1(path: &Path) -> Result<String, String> {
    let out = host("sha1sum")
        .arg(path)
        .output()
        .map_err(|e| format!("运行 sha1sum 失败: {e}"))?;
    String::from_utf8_lossy(&out.stdout)
        .split_whitespace()
        .next()
        .map(str::to_string)
        .ok_or_else(|| "sha1sum 没有输出".into())
}

/// Downloads the release next to `target`, checks size, digest and format, then renames it over
/// `target` keeping its mode; `progress(done, total)` is called about five times a second
pub fn install(
    release: &Release,
    target: &Path,
    progress: &dyn Fn(u64, u64),
) -> Result<(), String> {
    let name = target
        .file_name()
        .and_then(|n| n.to_str())
        .ok_or("AppImage 路径无效")?;
    let part = target.with_file_name(format!(".{name}.update"));
    let result = download(release, &part, progress)
        .and_then(|()| verify(release, &part))
        .and_then(|()| {
            let mode = std::fs::metadata(target)
                .map(|m| m.permissions().mode())
                .unwrap_or(0o755)
                | 0o100;
            std::fs::set_permissions(&part, std::fs::Permissions::from_mode(mode))
                .and_then(|()| std::fs::File::open(&part)?.sync_all())
                .and_then(|()| std::fs::rename(&part, target))
                .map_err(|e| format!("替换 {} 失败: {e}", target.display()))
        });
    if result.is_err() {
        let _ = std::fs::remove_file(&part);
    }
    result
}

fn download(release: &Release, part: &Path, progress: &dyn Fn(u64, u64)) -> Result<(), String> {
    let mut child = host("curl")
        .args(["-sSfL", "--max-time", "1800", "-o"])
        .arg(part)
        .arg(&release.url)
        .stdout(Stdio::null())
        .stderr(Stdio::piped())
        .spawn()
        .map_err(|e| format!("运行 curl 失败: {e}"))?;
    let status = loop {
        if let Some(s) = child.try_wait().map_err(|e| e.to_string())? {
            break s;
        }
        progress(std::fs::metadata(part).map_or(0, |m| m.len()), release.size);
        std::thread::sleep(Duration::from_millis(200));
    };
    if !status.success() {
        let mut err = String::new();
        if let Some(mut e) = child.stderr.take() {
            let _ = e.read_to_string(&mut err);
        }
        return Err(format!("下载失败: {}", err.trim()));
    }
    progress(release.size, release.size);
    Ok(())
}

fn verify(release: &Release, part: &Path) -> Result<(), String> {
    let len = std::fs::metadata(part).map_err(|e| e.to_string())?.len();
    if release.size > 0 && len != release.size {
        return Err(format!("下载不完整: {len} / {} 字节", release.size));
    }
    let got = sha1(part)?;
    if !got.eq_ignore_ascii_case(&release.sha1) {
        return Err(format!("SHA-1 不符: {got}, 应为 {}", release.sha1));
    }
    if !looks_like_appimage(part) {
        return Err("下载的文件不是 AppImage".into());
    }
    Ok(())
}

/// `$XDG_CONFIG_HOME/hx-top/update`: `auto=0|1` and `last=<unix seconds>` lines
fn state_path() -> PathBuf {
    std::env::var_os("XDG_CONFIG_HOME")
        .map(PathBuf::from)
        .or_else(|| std::env::var_os("HOME").map(|h| PathBuf::from(h).join(".config")))
        .unwrap_or_default()
        .join("hx-top/update")
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct State {
    pub auto: bool,
    pub last: u64,
}

impl State {
    pub fn parse(text: &str) -> Self {
        let mut s = Self {
            auto: true,
            last: 0,
        };
        for line in text.lines() {
            match line.split_once('=') {
                Some(("auto", v)) => s.auto = v.trim() != "0",
                Some(("last", v)) => s.last = v.trim().parse().unwrap_or(0),
                _ => {}
            }
        }
        s
    }

    pub fn load() -> Self {
        Self::parse(&std::fs::read_to_string(state_path()).unwrap_or_default())
    }

    pub fn save(self) {
        let p = state_path();
        if let Some(dir) = p.parent() {
            let _ = std::fs::create_dir_all(dir);
        }
        let _ = std::fs::write(
            p,
            format!("auto={}\nlast={}\n", u8::from(self.auto), self.last),
        );
    }

    /// Whether a launch check is due at `now`: on, and none in the last day
    pub fn due(self, now: u64) -> bool {
        self.auto && now.saturating_sub(self.last) >= DAY_SECS
    }
}

pub fn now() -> u64 {
    SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .map_or(0, |d| d.as_secs())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn versions_compare_by_number() {
        assert!(is_newer("v0.2.0", "0.1.0"));
        assert!(is_newer("0.10.0", "0.9.9"));
        assert!(!is_newer("v0.1.0", "0.1.0"));
        assert!(!is_newer("0.1", "0.1.0"));
        assert!(!is_newer("0.1.0", "0.1.1-devel"));
    }

    #[test]
    fn release_comes_from_redirect_and_zsync() {
        assert_eq!(
            tag_from_redirect("https://github.com/o/r/releases/tag/v0.2.0").as_deref(),
            Some("v0.2.0")
        );
        assert_eq!(tag_from_redirect("https://github.com/o/r/releases"), None);
        let head = "zsync: 0.6.2\nFilename: a\nLength: 41077240\nSHA-1: A46F2380BDBC734DBE62E6226CB71A7D5AB2A871\n\n\u{1}\u{2}";
        assert_eq!(
            parse_zsync(head).unwrap(),
            (
                41077240,
                "a46f2380bdbc734dbe62e6226cb71a7d5ab2a871".to_string()
            )
        );
        assert!(parse_zsync("zsync: 0.6.2\n\n").is_err());
    }

    #[test]
    fn launch_check_runs_at_most_daily() {
        let s = State::parse("auto=1\nlast=1000\n");
        assert!(!s.due(1000 + DAY_SECS - 1));
        assert!(s.due(1000 + DAY_SECS));
        assert!(!State::parse("auto=0").due(u64::MAX));
        assert!(State::parse("").due(DAY_SECS));
    }

    #[test]
    fn install_replaces_the_target_only_after_verifying() {
        let dir = std::env::temp_dir().join(format!("hx-top-update-test-{}", std::process::id()));
        std::fs::create_dir_all(&dir).unwrap();
        let src = dir.join("new.AppImage");
        let mut body = b"\x7fELF\x02\x01\x01\x00AI\x02".to_vec();
        body.extend_from_slice(&[0u8; 100]);
        std::fs::write(&src, &body).unwrap();
        let target = dir.join("HX-Top.AppImage");
        std::fs::write(&target, b"old").unwrap();
        std::fs::set_permissions(&target, std::fs::Permissions::from_mode(0o700)).unwrap();
        let mut rel = Release {
            tag: "v9".into(),
            version: "9".into(),
            asset: "HX-Top-9-x86_64.AppImage".into(),
            url: format!("file://{}", src.display()),
            size: body.len() as u64,
            sha1: "0".repeat(40),
            page: String::new(),
        };
        assert!(install(&rel, &target, &|_, _| {}).is_err());
        assert_eq!(std::fs::read(&target).unwrap(), b"old");
        rel.sha1 = sha1(&src).unwrap();
        install(&rel, &target, &|_, _| {}).unwrap();
        assert_eq!(std::fs::read(&target).unwrap(), body);
        let mode = std::fs::metadata(&target).unwrap().permissions().mode();
        assert_eq!(mode & 0o777, 0o700);
        std::fs::remove_dir_all(&dir).unwrap();
    }
}
