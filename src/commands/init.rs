use crate::commands::new::create_project_files;
use anyhow::{bail, Result};
use colored::*;
use std::env;

pub fn execute(is_cpp: bool, target_type: &str) -> Result<()> {
    let current_dir = env::current_dir()?;
    let cast_toml = current_dir.join("Cast.toml");

    if cast_toml.exists() {
        bail!("`cast init` cannot be run on existing Cast packages");
    }

    let name = current_dir
        .file_name()
        .and_then(|s| s.to_str())
        .unwrap_or("app");

    create_project_files(&current_dir, name, is_cpp, target_type)?;

    let target_kind = match target_type {
        "dylib" | "sharedlib" => "dynamic library (so/dll)",
        "staticlib" => "static library (a/lib)",
        _ => "binary (application)",
    };

    println!(
        "{:>12} {} `{}` package",
        "Created".green().bold(),
        target_kind,
        name
    );

    Ok(())
}
