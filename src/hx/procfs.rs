//! Parse per-process facts out of /proc without spawning anything

use std::fs;
use std::path::PathBuf;

#[derive(Debug, Clone)]
pub struct ProcInfo {
    pub pid: i32,
    pub ppid: i32,
    pub uid: u32,
    pub comm: String,
    pub cmdline: Vec<String>,
    pub cwd: Option<PathBuf>,
    pub cgroup: String,
    pub state: char,
    pub rss_bytes: u64,
    pub swap_bytes: u64,
    pub cpu_ticks: u64,
    pub start_ticks: u64,
}

impl ProcInfo {
    /// Basename of argv[0], falling back to comm (which the kernel truncates to 15 bytes);
    /// Electron apps rewrite argv[0] into one long title with spaces, so those use comm too
    pub fn exe_name(&self) -> &str {
        self.cmdline
            .first()
            .filter(|a| !a.contains(' '))
            .and_then(|a| a.rsplit('/').next())
            .filter(|s| !s.is_empty())
            .unwrap_or(&self.comm)
    }

    pub fn command_line(&self) -> String {
        if self.cmdline.is_empty() {
            format!("[{}]", self.comm)
        } else {
            self.cmdline.join(" ")
        }
    }
}

pub struct StatFields {
    pub comm: String,
    pub state: char,
    pub ppid: i32,
    pub cpu_ticks: u64,
    pub start_ticks: u64,
}

pub fn read_stat(pid: i32) -> Option<StatFields> {
    parse_stat(&fs::read_to_string(format!("/proc/{pid}/stat")).ok()?)
}

pub fn parse_stat(s: &str) -> Option<StatFields> {
    let open = s.find('(')?;
    let close = s.rfind(')')?;
    let comm = s[open + 1..close].to_string();
    let rest: Vec<&str> = s.get(close + 2..)?.split(' ').collect();
    // rest[0] is field 3 of proc_pid_stat(5)
    let field = |n: usize| rest.get(n - 3).copied();
    Some(StatFields {
        comm,
        state: field(3)?.chars().next()?,
        ppid: field(4)?.parse().ok()?,
        cpu_ticks: field(14)?.parse::<u64>().ok()? + field(15)?.parse::<u64>().ok()?,
        start_ticks: field(22)?.parse().ok()?,
    })
}

/// (uid, VmRSS bytes, VmSwap bytes)
pub fn read_status(pid: i32) -> Option<(u32, u64, u64)> {
    let s = fs::read_to_string(format!("/proc/{pid}/status")).ok()?;
    let (mut uid, mut rss, mut swap) = (0u32, 0u64, 0u64);
    for line in s.lines() {
        if let Some(v) = line.strip_prefix("Uid:") {
            uid = v.split_whitespace().next()?.parse().ok()?;
        } else if let Some(v) = line.strip_prefix("VmRSS:") {
            rss = kib(v);
        } else if let Some(v) = line.strip_prefix("VmSwap:") {
            swap = kib(v);
        }
    }
    Some((uid, rss, swap))
}

fn kib(v: &str) -> u64 {
    v.split_whitespace()
        .next()
        .and_then(|n| n.parse::<u64>().ok())
        .unwrap_or(0)
        * 1024
}

pub fn read_cmdline(pid: i32) -> Vec<String> {
    fs::read(format!("/proc/{pid}/cmdline"))
        .map(|b| {
            b.split(|c| *c == 0)
                .filter(|a| !a.is_empty())
                .map(|a| String::from_utf8_lossy(a).into_owned())
                .collect()
        })
        .unwrap_or_default()
}

pub fn read_cwd(pid: i32) -> Option<PathBuf> {
    fs::read_link(format!("/proc/{pid}/cwd")).ok()
}

/// The cgroup v2 path, e.g. /user.slice/user-1000.slice/user@1000.service/app.slice/foo.service
pub fn read_cgroup(pid: i32) -> String {
    fs::read_to_string(format!("/proc/{pid}/cgroup"))
        .ok()
        .and_then(|s| {
            s.lines()
                .find_map(|l| l.strip_prefix("0::").map(str::to_string))
        })
        .unwrap_or_default()
}

pub fn list_pids() -> Vec<i32> {
    fs::read_dir("/proc")
        .map(|d| {
            d.flatten()
                .filter_map(|e| e.file_name().to_str()?.parse().ok())
                .collect()
        })
        .unwrap_or_default()
}

pub fn uptime_secs() -> f64 {
    fs::read_to_string("/proc/uptime")
        .ok()
        .and_then(|s| s.split_whitespace().next()?.parse().ok())
        .unwrap_or(0.0)
}

pub fn clock_ticks() -> f64 {
    // SAFETY: sysconf has no preconditions
    let hz = unsafe { libc::sysconf(libc::_SC_CLK_TCK) };
    if hz > 0 { hz as f64 } else { 100.0 }
}

pub fn own_uid() -> u32 {
    // SAFETY: getuid cannot fail
    unsafe { libc::getuid() }
}

/// True when pid still names the same process (guards against pid reuse)
pub fn is_same_process(pid: i32, start_ticks: u64) -> bool {
    read_stat(pid).is_some_and(|s| s.start_ticks == start_ticks && s.state != 'Z')
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn stat_with_spaces_and_parens_in_comm() {
        let s = "42 (a (b) c) S 7 42 42 0 -1 4194560 100 0 0 0 30 12 0 0 20 0 3 0 5000 0 0";
        let f = parse_stat(s).unwrap();
        assert_eq!(f.comm, "a (b) c");
        assert_eq!(f.state, 'S');
        assert_eq!(f.ppid, 7);
        assert_eq!(f.cpu_ticks, 42);
        assert_eq!(f.start_ticks, 5000);
    }
}
