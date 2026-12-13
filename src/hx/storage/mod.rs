//! Storage analysis: filesystem usage, a parallel scan, cleanup suggestions and safe removal

pub mod clean;
pub mod cli;
pub mod mounts;
pub mod rules;
pub mod scan;
pub mod suggest;
pub mod tree;

#[cfg(test)]
mod tests;

use std::path::PathBuf;

/// The scanned and cleaned home directory, resolved through symlinks
pub fn home() -> Option<PathBuf> {
    std::fs::canonicalize(std::env::var_os("HOME")?).ok()
}
