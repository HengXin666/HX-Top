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

/// CPU time in cores: `pct` is percent of one core (120 → "1.2 核")
pub fn cores(pct: f64) -> String {
    let c = pct / 100.0;
    if c >= 9.95 {
        format!("{c:.0} 核")
    } else if c >= 0.095 {
        format!("{c:.1} 核")
    } else if c >= 0.005 {
        format!("{c:.2} 核")
    } else {
        "0 核".to_string()
    }
}

/// Hours and minutes, for battery time left ("2 时 05 分", "38 分")
pub fn hours_min(h: f64) -> String {
    let m = (h * 60.0).round() as i64;
    if m >= 60 {
        format!("{} 时 {:02} 分", m / 60, m % 60)
    } else {
        format!("{m} 分")
    }
}

#[cfg(test)]
mod value_tests {
    use super::*;

    #[test]
    fn cores_and_hours() {
        assert_eq!(cores(120.0), "1.2 核");
        assert_eq!(cores(4.0), "0.04 核");
        assert_eq!(cores(0.1), "0 核");
        assert_eq!(cores(1800.0), "18 核");
        assert_eq!(hours_min(2.09), "2 时 05 分");
        assert_eq!(hours_min(0.5), "30 分");
    }
}
