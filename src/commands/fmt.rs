use crate::manifest::Manifest;
use anyhow::{bail, Result};
use colored::*;
use std::env;
use std::process::Command;
use walkdir::WalkDir;
use which::which;

pub fn execute(check_only: bool) -> Result<()> {
    let cwd = env::current_dir()?;
    let (manifest, _) = Manifest::load_from_dir(&cwd)?;

    let clang_fmt = which("clang-format")
        .map_err(|_| anyhow::anyhow!("`clang-format` not found on PATH"))?;

    let search_dirs = vec![
        cwd.join(&manifest.build.src_dir),
        cwd.join("include"),
        cwd.join("tests"),
    ];

    let mut files = Vec::new();
    for dir in search_dirs {
        if dir.exists() {
            for entry in WalkDir::new(dir).into_iter().filter_map(|e| e.ok()) {
                if entry.file_type().is_file() {
                    if let Some(ext) = entry.path().extension().and_then(|s| s.to_str()) {
                        let ext_lower = ext.to_lowercase();
                        if ["cpp", "hpp", "cxx", "hxx", "cc", "h", "c"].contains(&ext_lower.as_str()) {
                            files.push(entry.path().to_path_buf());
                        }
                    }
                }
            }
        }
    }

    if files.is_empty() {
        println!("{:>12} no C/C++ files found to format", "Formatting".green().bold());
        return Ok(());
    }

    if check_only {
        println!("{:>12} checking code format for {} files", "Formatting".green().bold(), files.len());
        let mut cmd = Command::new(clang_fmt);
        cmd.arg("--dry-run");
        cmd.arg("--Werror");
        cmd.args(&files);

        let status = cmd.status()?;
        if !status.success() {
            bail!("code formatting issues detected");
        }
    } else {
        println!("{:>12} formatting {} files", "Formatting".green().bold(), files.len());
        let mut cmd = Command::new(clang_fmt);
        cmd.arg("-i");
        cmd.args(&files);

        let status = cmd.status()?;
        if !status.success() {
            bail!("`clang-format` execution failed");
        }
    }

    Ok(())
}
