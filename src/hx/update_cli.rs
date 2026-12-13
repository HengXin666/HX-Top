//! `hx-top update [--check] [--json]`

use std::cell::Cell;

use serde::Serialize;

use super::cli::print;
use super::update::{self, Install};

pub const USAGE: &str = "  update [--check]               check GitHub for a newer AppImage (--check) or install it in place";

#[derive(Serialize)]
struct Updated<'a> {
    updated: bool,
    from: &'a str,
    to: &'a str,
    path: String,
}

fn fail(json: bool, msg: &str) -> i32 {
    if json {
        print(&serde_json::json!({ "error": msg }));
    } else {
        eprintln!("hx-top: {msg}");
    }
    1
}

pub fn run(args: &[&str], json: bool) -> i32 {
    let current = crate::config::VERSION;
    let check_only = args.contains(&"--check");
    if let (false, Some(msg)) = (check_only, Install::detect().managed_by()) {
        return fail(json, msg);
    }
    let c = match update::check(current) {
        Ok(c) => c,
        Err(e) => return fail(json, &e),
    };
    let latest = c.latest.clone().expect("check fills latest");
    if check_only {
        if json {
            return print(&c);
        }
        if c.update_available {
            println!("有新版本 {} (当前 {current})", latest.version);
            match c.managed_by {
                Some(m) => println!("{m}"),
                None => println!("运行 hx-top update 更新"),
            }
        } else {
            println!("已是最新版本 {current} (最新发布 {})", latest.version);
        }
        return 0;
    }
    let Install::AppImage(path) = &c.install else {
        return fail(json, c.managed_by.unwrap_or_default());
    };
    if !c.update_available {
        if json {
            return print(&Updated {
                updated: false,
                from: current,
                to: current,
                path: path.display().to_string(),
            });
        }
        println!("已是最新版本 {current}");
        return 0;
    }
    let shown = Cell::new(u64::MAX);
    let progress = |done: u64, total: u64| {
        let pct = (done * 100).checked_div(total).unwrap_or(0);
        if !json && pct / 10 != shown.get() {
            shown.set(pct / 10);
            eprintln!("下载 {} {pct}%", latest.asset);
        }
    };
    if let Err(e) = update::install(&latest, path, &progress) {
        return fail(json, &e);
    }
    if json {
        return print(&Updated {
            updated: true,
            from: current,
            to: &latest.version,
            path: path.display().to_string(),
        });
    }
    println!("已更新到 {}: {}", latest.version, path.display());
    0
}
