//! Real mounted filesystems and their usage, read from /proc/self/mounts and statvfs

use std::ffi::CString;
use std::path::Path;

use serde::Serialize;

/// Disk-backed filesystem types; pseudo filesystems (proc, tmpfs, overlay, squashfs...) are left out
const REAL: [&str; 16] = [
    "ext2", "ext3", "ext4", "btrfs", "xfs", "vfat", "exfat", "ntfs", "ntfs3", "fuseblk", "f2fs",
    "zfs", "bcachefs", "jfs", "reiserfs", "hfsplus",
];

#[derive(Debug, Clone, Serialize, PartialEq)]
pub struct Filesystem {
    pub device: String,
    pub mount: String,
    pub fs_type: String,
    pub total: u64,
    pub used: u64,
    pub avail: u64,
}

impl Filesystem {
    pub fn used_fraction(&self) -> f64 {
        if self.total == 0 {
            0.0
        } else {
            self.used as f64 / self.total as f64
        }
    }

    /// Above 90 % the page shows the bar in red
    pub fn is_full(&self) -> bool {
        self.used_fraction() > 0.9
    }
}

/// /proc/mounts writes space, tab, newline and backslash as octal escapes
fn unescape(s: &str) -> String {
    let b = s.as_bytes();
    let mut out = Vec::with_capacity(b.len());
    let mut i = 0;
    while i < b.len() {
        if b[i] == b'\\' && i + 3 < b.len() && b[i + 1..i + 4].iter().all(u8::is_ascii_digit) {
            let v = (b[i + 1] - b'0') * 64 + (b[i + 2] - b'0') * 8 + (b[i + 3] - b'0');
            out.push(v);
            i += 4;
        } else {
            out.push(b[i]);
            i += 1;
        }
    }
    String::from_utf8_lossy(&out).into_owned()
}

pub fn statvfs(path: &Path) -> Option<(u64, u64, u64)> {
    let c = CString::new(path.as_os_str().as_encoded_bytes()).ok()?;
    let mut st: libc::statvfs = unsafe { std::mem::zeroed() };
    // SAFETY: c is a valid NUL-terminated path and st is a properly sized out parameter
    if unsafe { libc::statvfs(c.as_ptr(), &mut st) } != 0 {
        return None;
    }
    let frsize = st.f_frsize as u64;
    let total = st.f_blocks as u64 * frsize;
    let used = (st.f_blocks as u64).saturating_sub(st.f_bfree as u64) * frsize;
    let avail = st.f_bavail as u64 * frsize;
    Some((total, used, avail))
}

/// One entry per device; a btrfs volume mounted several times keeps its shortest mount point
pub fn parse(mounts: &str) -> Vec<(String, String, String)> {
    let mut out: Vec<(String, String, String)> = Vec::new();
    for line in mounts.lines() {
        let mut f = line.split_whitespace();
        let (Some(dev), Some(mnt), Some(fs)) = (f.next(), f.next(), f.next()) else {
            continue;
        };
        if !REAL.contains(&fs) {
            continue;
        }
        let (dev, mnt) = (unescape(dev), unescape(mnt));
        match out.iter_mut().find(|(d, _, _)| *d == dev) {
            Some(e) if mnt.len() < e.1.len() => e.1 = mnt,
            Some(_) => {}
            None => out.push((dev, mnt, fs.to_string())),
        }
    }
    out
}

pub fn list() -> Vec<Filesystem> {
    let text = std::fs::read_to_string("/proc/self/mounts").unwrap_or_default();
    let mut out: Vec<Filesystem> = parse(&text)
        .into_iter()
        .filter_map(|(device, mount, fs_type)| {
            let (total, used, avail) = statvfs(Path::new(&mount))?;
            (total > 0).then_some(Filesystem {
                device,
                mount,
                fs_type,
                total,
                used,
                avail,
            })
        })
        .collect();
    out.sort_by(|a, b| a.mount.cmp(&b.mount));
    out
}

/// Used fraction over the partitions of one block device (nvme0n1 -> /dev/nvme0n1p2 ...)
pub fn device_used_fraction(fs: &[Filesystem], block_device: &str) -> Option<f64> {
    let (total, used) = fs
        .iter()
        .filter(|f| {
            f.device
                .strip_prefix("/dev/")
                .is_some_and(|d| d.starts_with(block_device))
        })
        .fold((0u64, 0u64), |(t, u), f| (t + f.total, u + f.used));
    (total > 0).then(|| used as f64 / total as f64)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn keeps_real_filesystems_once_per_device() {
        let text = "proc /proc proc rw 0 0\n\
            /dev/nvme1n1p3 /home ext4 rw 0 0\n\
            /dev/nvme0n1p2 / btrfs rw 0 0\n\
            /dev/nvme0n1p2 /var/lib/x btrfs rw 0 0\n\
            tmpfs /tmp tmpfs rw 0 0\n\
            /dev/sda1 /media/My\\040Disk vfat rw 0 0\n";
        let got = parse(text);
        assert_eq!(got.len(), 3);
        assert_eq!(got[1].1, "/");
        assert_eq!(got[2].1, "/media/My Disk");
    }

    #[test]
    fn device_fraction_sums_partitions() {
        let f = |dev: &str, total, used| Filesystem {
            device: dev.into(),
            mount: "/".into(),
            fs_type: "ext4".into(),
            total,
            used,
            avail: 0,
        };
        let fs = [
            f("/dev/nvme1n1p3", 100, 90),
            f("/dev/nvme1n1p1", 100, 10),
            f("/dev/sda1", 1, 1),
        ];
        assert_eq!(device_used_fraction(&fs, "nvme1n1"), Some(0.5));
        assert_eq!(device_used_fraction(&fs, "nvme0n1"), None);
    }
}
