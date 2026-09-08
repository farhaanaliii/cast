use crate::builder::Builder;
use crate::manifest::Manifest;
use anyhow::{bail, Result};
use colored::*;
use std::env;
use std::process::Command;

pub fn execute(release: bool, args: &[String], verbose: bool) -> Result<()> {
    let cwd = env::current_dir()?;
    let (manifest, _) = Manifest::load_from_dir(&cwd)?;

    if manifest.package.target_type == "staticlib" || manifest.package.target_type == "dylib" {
        bail!("cannot run library targets directly");
    }

    let builder = Builder::new(&manifest, &cwd, release, verbose)?;
    let result = builder.build()?;

    println!(
        "{:>12} `{}`",
        "Running".green().bold(),
        result.target_path.display()
    );

    let mut cmd = Command::new(&result.target_path);
    cmd.args(args);

    let status = cmd.status()?;
    if !status.success() {
        if let Some(code) = status.code() {
            bail!("process exited with code {}", code);
        } else {
            bail!("process terminated by signal");
        }
    }

    Ok(())
}
