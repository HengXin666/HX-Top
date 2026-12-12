//! Listening TCP ports per process: /proc/net/tcp{,6} inodes matched against /proc/pid/fd

use std::collections::{BTreeMap, HashMap};
use std::fs;

const TCP_LISTEN: &str = "0A";

/// socket inode -> port
pub fn listening_inodes() -> HashMap<u64, u16> {
    let mut out = HashMap::new();
    for table in ["/proc/net/tcp", "/proc/net/tcp6"] {
        if let Ok(s) = fs::read_to_string(table) {
            out.extend(parse_tcp_table(&s));
        }
    }
    out
}

pub fn parse_tcp_table(s: &str) -> Vec<(u64, u16)> {
    s.lines()
        .skip(1)
        .filter_map(|line| {
            let f: Vec<&str> = line.split_whitespace().collect();
            if f.get(3) != Some(&TCP_LISTEN) {
                return None;
            }
            let port = u16::from_str_radix(f.get(1)?.rsplit(':').next()?, 16).ok()?;
            let inode = f.get(9)?.parse().ok()?;
            Some((inode, port))
        })
        .collect()
}

/// Scans the fds of the given processes; unreadable ones (other users) are skipped
pub fn ports_by_pid(pids: impl IntoIterator<Item = i32>) -> BTreeMap<i32, Vec<u16>> {
    let inodes = listening_inodes();
    let mut out = BTreeMap::new();
    if inodes.is_empty() {
        return out;
    }
    for pid in pids {
        let Ok(dir) = fs::read_dir(format!("/proc/{pid}/fd")) else {
            continue;
        };
        let mut ports: Vec<u16> = dir
            .flatten()
            .filter_map(|e| {
                let link = fs::read_link(e.path()).ok()?;
                let inode = link
                    .to_str()?
                    .strip_prefix("socket:[")?
                    .strip_suffix(']')?
                    .parse::<u64>()
                    .ok()?;
                inodes.get(&inode).copied()
            })
            .collect();
        if !ports.is_empty() {
            ports.sort_unstable();
            ports.dedup();
            out.insert(pid, ports);
        }
    }
    out
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn only_listening_rows_are_kept() {
        let table = "  sl  local_address rem_address   st tx_queue rx_queue tr tm->when retrnsmt   uid  timeout inode
   0: 0100007F:0C80 00000000:0000 0A 00000000:00000000 00:00000000 00000000  1000        0 55501 1 0
   1: 0100007F:D2A4 0100007F:0C80 01 00000000:00000000 00:00000000 00000000  1000        0 55502 1 0";
        assert_eq!(parse_tcp_table(table), vec![(55501, 3200)]);
    }
}
