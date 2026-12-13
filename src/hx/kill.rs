//! End processes: SIGTERM, wait, then SIGKILL whatever is left

use std::thread::sleep;
use std::time::{Duration, Instant};

use serde::Serialize;

use super::procfs;

#[derive(Debug, Clone, Copy)]
pub struct Target {
    pub pid: i32,
    /// Start time from /proc/pid/stat, so a reused pid is never signalled
    pub start_ticks: u64,
}

#[derive(Debug, Default, Clone, Serialize)]
pub struct EndReport {
    /// Exited after SIGTERM
    pub ended: Vec<i32>,
    /// Needed SIGKILL
    pub killed: Vec<i32>,
    /// Already gone before we signalled it
    pub gone: Vec<i32>,
    pub failed: Vec<(i32, String)>,
}

impl EndReport {
    pub fn ok(&self) -> bool {
        self.failed.is_empty()
    }
}

fn signal(pid: i32, sig: libc::c_int) -> Result<(), String> {
    // SAFETY: kill has no memory-safety preconditions
    if unsafe { libc::kill(pid, sig) } == 0 {
        Ok(())
    } else {
        Err(std::io::Error::last_os_error().to_string())
    }
}

pub fn end(targets: &[Target], grace: Duration) -> EndReport {
    let mut report = EndReport::default();
    let mut pending = Vec::new();
    for t in targets {
        if !procfs::is_same_process(t.pid, t.start_ticks) {
            report.gone.push(t.pid);
            continue;
        }
        match signal(t.pid, libc::SIGTERM) {
            Ok(()) => pending.push(*t),
            Err(e) => report.failed.push((t.pid, e)),
        }
    }

    let deadline = Instant::now() + grace;
    while !pending.is_empty() && Instant::now() < deadline {
        sleep(Duration::from_millis(100));
        pending.retain(|t| {
            let alive = procfs::is_same_process(t.pid, t.start_ticks);
            if !alive {
                report.ended.push(t.pid);
            }
            alive
        });
    }

    for t in pending {
        if !procfs::is_same_process(t.pid, t.start_ticks) {
            report.ended.push(t.pid);
            continue;
        }
        match signal(t.pid, libc::SIGKILL) {
            Ok(()) => report.killed.push(t.pid),
            Err(e) => report.failed.push((t.pid, e)),
        }
    }
    report
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn ends_a_process_we_started() {
        let child = std::process::Command::new("sleep")
            .arg("30")
            .spawn()
            .unwrap();
        let pid = child.id() as i32;
        let start_ticks = procfs::read_stat(pid).unwrap().start_ticks;
        // reap in the background so the zombie disappears
        let waiter = std::thread::spawn(move || {
            let mut child = child;
            child.wait().unwrap()
        });
        let report = end(&[Target { pid, start_ticks }], Duration::from_secs(3));
        assert_eq!(report.ended, vec![pid]);
        assert!(report.ok());
        assert!(!waiter.join().unwrap().success());
    }
}
