//! Short device names for tight places such as the sidebar tiles

use lazy_regex::regex;

/// "13th Gen Intel(R) Core(TM) i9-14900HX" -> "i9-14900HX", "AMD Ryzen 9 7945HX with Radeon Graphics" -> "Ryzen 9 7945HX"
pub fn cpu(model: &str) -> String {
    let re = regex!(
        r"(?i)\b(i[3579]-\d{4,5}\w*|Ultra \d \d{3}\w*|Ryzen(?: AI)? (?:\d|Threadripper) \w+|Xeon\S* \S+|EPYC \w+|Apple M\d\w*(?: \w+)?)"
    );
    if let Some(m) = re.find(model) {
        return m.as_str().to_string();
    }
    let cleaned = regex!(r"(?i)\((r|tm)\)|\bcpu\b|\bprocessor\b|@.*$|\b(intel|amd|corporation)\b")
        .replace_all(model, " ");
    first_words(&cleaned, 3)
}

/// "NVIDIA GeForce RTX 4080 Laptop GPU" -> "RTX 4080 Laptop", "Raptor Lake-S UHD Graphics" -> "UHD Graphics"
pub fn gpu(name: &str) -> String {
    let name = regex!(r"\[.*?\]|\(.*?\)").replace_all(name, " ");
    if let Some(m) = regex!(r"\b(UHD|Iris|Arc|Radeon|HD Graphics)\b.*").find(&name) {
        return first_words(m.as_str(), 4);
    }
    let cleaned = regex!(r"(?i)\b(nvidia|geforce|corporation|advanced micro devices, inc\.|gpu)\b")
        .replace_all(&name, " ");
    first_words(&cleaned, 4)
}

/// "Predator SSD GM7 M.2 2TB" -> "Predator SSD GM7"; a trailing capacity is dropped
pub fn disk(model: &str) -> String {
    let words: Vec<&str> = model
        .split_whitespace()
        .filter(|w| !regex!(r"(?i)^\d+(\.\d+)?[GT]B?$").is_match(w))
        .collect();
    words.into_iter().take(3).collect::<Vec<_>>().join(" ")
}

fn first_words(s: &str, n: usize) -> String {
    s.split_whitespace().take(n).collect::<Vec<_>>().join(" ")
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn names_get_short() {
        assert_eq!(cpu("13th Gen Intel(R) Core(TM) i9-14900HX"), "i9-14900HX");
        assert_eq!(cpu("Intel(R) Core(TM) Ultra 7 155H"), "Ultra 7 155H");
        assert_eq!(
            cpu("AMD Ryzen 9 7945HX with Radeon Graphics"),
            "Ryzen 9 7945HX"
        );
        assert_eq!(
            cpu("Intel(R) Celeron(R) N4020 CPU @ 1.10GHz"),
            "Celeron N4020"
        );
        assert_eq!(gpu("NVIDIA GeForce RTX 4080 Laptop GPU"), "RTX 4080 Laptop");
        assert_eq!(gpu("Raptor Lake-S UHD Graphics"), "UHD Graphics");
        assert_eq!(gpu("AMD Radeon RX 7900 XTX"), "Radeon RX 7900 XTX");
        assert_eq!(disk("Predator SSD GM7 M.2 2TB"), "Predator SSD GM7");
        assert_eq!(disk("Samsung SSD 990 PRO 2TB"), "Samsung SSD 990");
        assert_eq!(disk("HFS001TEJ9X101N"), "HFS001TEJ9X101N");
    }
}
