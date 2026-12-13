//! What the machine is: host name, system, processor model and uptime, read from procfs

use std::path::Path;

#[derive(Debug, Clone, Default)]
pub struct Machine {
    pub host: String,
    pub os: String,
    pub cpu: String,
}

fn read(path: &str) -> String {
    std::fs::read_to_string(path).unwrap_or_default()
}

/// PRETTY_NAME from an os-release file
pub fn os_name(text: &str) -> Option<String> {
    text.lines()
        .find_map(|l| l.strip_prefix("PRETTY_NAME="))
        .map(|v| v.trim().trim_matches('"').to_string())
        .filter(|v| !v.is_empty())
}

/// The first "model name" of /proc/cpuinfo, without the vendor's filler words
pub fn cpu_model(cpuinfo: &str) -> Option<String> {
    let raw = cpuinfo
        .lines()
        .find_map(|l| l.strip_prefix("model name"))?
        .split_once(':')?
        .1
        .trim();
    let cleaned: Vec<&str> = raw
        .split_whitespace()
        .filter(|w| !matches!(*w, "(R)" | "(TM)" | "CPU" | "Processor") && !w.ends_with("-Core"))
        .map(|w| w.trim_end_matches("(R)").trim_end_matches("(TM)"))
        .filter(|w| !w.is_empty() && *w != "@")
        .take_while(|w| !w.ends_with("GHz"))
        .collect();
    (!cleaned.is_empty()).then(|| cleaned.join(" "))
}

impl Machine {
    pub fn read() -> Self {
        let os_release = if Path::new("/etc/os-release").exists() {
            read("/etc/os-release")
        } else {
            read("/usr/lib/os-release")
        };
        Machine {
            host: read("/proc/sys/kernel/hostname").trim().to_string(),
            os: os_name(&os_release).unwrap_or_default(),
            cpu: cpu_model(&read("/proc/cpuinfo")).unwrap_or_default(),
        }
    }
}

pub fn uptime_secs() -> Option<f64> {
    read("/proc/uptime").split_whitespace().next()?.parse().ok()
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn names_read_cleanly() {
        assert_eq!(
            os_name("NAME=\"Arch Linux\"\nPRETTY_NAME=\"Arch Linux\"\n").as_deref(),
            Some("Arch Linux")
        );
        assert_eq!(
            cpu_model("processor\t: 0\nmodel name\t: 13th Gen Intel(R) Core(TM) i9-13980HX\n")
                .as_deref(),
            Some("13th Gen Intel Core i9-13980HX")
        );
        assert_eq!(
            cpu_model("model name\t: AMD Ryzen 9 7950X 16-Core Processor\n").as_deref(),
            Some("AMD Ryzen 9 7950X")
        );
        assert_eq!(
            cpu_model("model name\t: Intel(R) Core(TM) i7-8700 CPU @ 3.20GHz\n").as_deref(),
            Some("Intel Core i7-8700")
        );
    }
}
