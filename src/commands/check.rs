use crate::builder::Builder;
use crate::manifest::Manifest;
use anyhow::Result;
use std::env;

pub fn execute(release: bool, verbose: bool) -> Result<()> {
    let cwd = env::current_dir()?;
    let (manifest, _) = Manifest::load_from_dir(&cwd)?;
    let builder = Builder::new(&manifest, &cwd, release, verbose)?;
    builder.check()?;
    Ok(())
}
