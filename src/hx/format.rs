//! Short human strings for sizes and durations

pub fn bytes(b: u64) -> String {
    const UNITS: [&str; 5] = ["B", "KB", "MB", "GB", "TB"];
    let mut v = b as f64;
    let mut i = 0;
    while v >= 1024.0 && i + 1 < UNITS.len() {
        v /= 1024.0;
        i += 1;
    }
    // fewer digits for large values keeps the text steady between refreshes
    match (i, v < 10.0) {
        (0, _) => format!("{b} B"),
        (_, true) => format!("{v:.1} {}", UNITS[i]),
        (_, false) => format!("{v:.0} {}", UNITS[i]),
    }
}

pub fn duration(secs: f64) -> String {
    let s = secs as u64;
    match s {
        0..60 => format!("{s} 秒"),
        60..3600 => format!("{} 分钟", s / 60),
        3600..86400 => format!("{} 小时 {} 分", s / 3600, s % 3600 / 60),
        _ => format!("{} 天 {} 小时", s / 86400, s % 86400 / 3600),
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn sizes_and_durations_read_naturally() {
        assert_eq!(bytes(512), "512 B");
        assert_eq!(bytes(3 << 30), "3.0 GB");
        assert_eq!(bytes(585 << 20), "585 MB");
        assert_eq!(duration(42.0), "42 秒");
        assert_eq!(duration(3.0 * 3600.0 + 120.0), "3 小时 2 分");
    }
}
