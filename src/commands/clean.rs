use crate::manifest::Manifest;
use anyhow::Result;
use colored::*;
use std::env;
use std::fs;

pub fn execute() -> Result<()> {
    let cwd = env::current_dir()?;
    let (manifest, _) = Manifest::load_from_dir(&cwd)?;
    let target_dir = cwd.join(&manifest.build.target_dir);

    if target_dir.exists() {
        fs::remove_dir_all(&target_dir)?;
        println!(
            "{:>12} removed `{}`",
            "Removed".green().bold(),
            target_dir.display()
        );
    } else {
        println!("{:>12} directory is already clean", "Clean".green().bold());
    }

    Ok(())
}
