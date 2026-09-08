use crate::compiler::Compiler;
use crate::manifest::Manifest;
use anyhow::{bail, Context, Result};
use colored::*;
use std::fs;
use std::path::{Path, PathBuf};
use std::time::Instant;
use walkdir::WalkDir;

#[allow(dead_code)]
pub struct BuildResult {
    pub target_path: PathBuf,
    pub compiled_count: usize,
    pub total_count: usize,
}

pub struct Builder<'a> {
    pub manifest: &'a Manifest,
    pub project_dir: &'a Path,
    pub compiler: Compiler,
    pub release: bool,
    pub verbose: bool,
}

impl<'a> Builder<'a> {
    pub fn new(
        manifest: &'a Manifest,
        project_dir: &'a Path,
        release: bool,
        verbose: bool,
    ) -> Result<Self> {
        let compiler = Compiler::discover(manifest)?;
        Ok(Self {
            manifest,
            project_dir,
            compiler,
            release,
            verbose,
        })
    }

    pub fn build(&self) -> Result<BuildResult> {
        let start_time = Instant::now();
        let mode_str = if self.release { "release" } else { "debug" };
        let profile_info = if self.release {
            "release [optimized]"
        } else {
            "dev [unoptimized + debuginfo]"
        };

        println!(
            "{:>12} {} v{} ({})",
            "Compiling".green().bold(),
            self.manifest.package.name,
            self.manifest.package.version,
            self.project_dir.display()
        );

        let src_dir = self.project_dir.join(&self.manifest.build.src_dir);
        if !src_dir.exists() {
            bail!("source directory `{}` does not exist", src_dir.display());
        }

        let sources = self.collect_sources(&src_dir)?;
        if sources.is_empty() {
            bail!("no C/C++ source files found in `{}`", src_dir.display());
        }

        let out_dir = self
            .project_dir
            .join(&self.manifest.build.target_dir)
            .join(mode_str);
        let deps_dir = out_dir.join("deps");
        fs::create_dir_all(&deps_dir)
            .with_context(|| format!("failed to create build dir `{}`", deps_dir.display()))?;

        let mut objects = Vec::new();
        let mut compiled_count = 0;

        for src in &sources {
            let rel = src.strip_prefix(&src_dir).unwrap_or(src);
            let obj_name = format!("{}.o", rel.display().to_string().replace('/', "_"));
            let obj_path = deps_dir.join(obj_name);

            let needs_recompile = self.is_recompile_needed(src, &obj_path)?;
            if needs_recompile {
                let output = self.compiler.compile_object(
                    self.manifest,
                    self.project_dir,
                    src,
                    &obj_path,
                    self.release,
                    self.verbose,
                )?;
                if !output.status.success() {
                    let err_msg = String::from_utf8_lossy(&output.stderr);
                    eprintln!("{}", err_msg);
                    bail!("could not compile `{}`", src.display());
                }
                compiled_count += 1;
            }
            objects.push(obj_path);
        }

        let bin_name = self.get_output_name();
        let bin_path = out_dir.join(bin_name);

        let bin_relink = compiled_count > 0 || !bin_path.exists();
        if bin_relink {
            let output = self.compiler.link_binary(
                self.manifest,
                self.project_dir,
                &objects,
                &bin_path,
                self.release,
                self.verbose,
            )?;
            if !output.status.success() {
                let err_msg = String::from_utf8_lossy(&output.stderr);
                eprintln!("{}", err_msg);
                bail!("linking target `{}` failed", bin_path.display());
            }
        }

        let elapsed = start_time.elapsed().as_secs_f64();
        println!(
            "{:>12} {} target(s) in {:.2}s",
            "Finished".green().bold(),
            profile_info,
            elapsed
        );

        Ok(BuildResult {
            target_path: bin_path,
            compiled_count,
            total_count: sources.len(),
        })
    }

    pub fn check(&self) -> Result<()> {
        let start_time = Instant::now();
        println!(
            "{:>12} {} v{} ({})",
            "Checking".green().bold(),
            self.manifest.package.name,
            self.manifest.package.version,
            self.project_dir.display()
        );

        let src_dir = self.project_dir.join(&self.manifest.build.src_dir);
        let sources = self.collect_sources(&src_dir)?;

        for src in sources {
            let output = self.compiler.check_syntax(
                self.manifest,
                self.project_dir,
                &src,
                self.release,
                self.verbose,
            )?;
            if !output.status.success() {
                let err_msg = String::from_utf8_lossy(&output.stderr);
                eprintln!("{}", err_msg);
                bail!("checking `{}` failed", src.display());
            }
        }

        let elapsed = start_time.elapsed().as_secs_f64();
        println!(
            "{:>12} target(s) checked in {:.2}s",
            "Finished".green().bold(),
            elapsed
        );
        Ok(())
    }

    fn collect_sources(&self, dir: &Path) -> Result<Vec<PathBuf>> {
        let mut sources = Vec::new();
        for entry in WalkDir::new(dir).into_iter().filter_map(|e| e.ok()) {
            if entry.file_type().is_file() {
                if let Some(ext) = entry.path().extension().and_then(|s| s.to_str()) {
                    let ext_lower = ext.to_lowercase();
                    if ["cpp", "cxx", "cc", "c", "c++"].contains(&ext_lower.as_str()) {
                        sources.push(entry.path().to_path_buf());
                    }
                }
            }
        }
        sources.sort();
        Ok(sources)
    }

    fn is_recompile_needed(&self, src: &Path, obj: &Path) -> Result<bool> {
        if !obj.exists() {
            return Ok(true);
        }

        let src_meta = fs::metadata(src)?;
        let obj_meta = fs::metadata(obj)?;

        let src_mtime = src_meta.modified()?;
        let obj_mtime = obj_meta.modified()?;

        if src_mtime > obj_mtime {
            return Ok(true);
        }

        for inc_dir_str in &self.manifest.build.include_dirs {
            let inc_dir = self.project_dir.join(inc_dir_str);
            if inc_dir.exists() {
                for entry in WalkDir::new(&inc_dir).into_iter().filter_map(|e| e.ok()) {
                    if entry.file_type().is_file() {
                        if let Ok(meta) = entry.metadata() {
                            if let Ok(mtime) = meta.modified() {
                                if mtime > obj_mtime {
                                    return Ok(true);
                                }
                            }
                        }
                    }
                }
            }
        }

        Ok(false)
    }

    fn get_output_name(&self) -> String {
        let name = &self.manifest.package.name;
        match self.manifest.package.target_type.as_str() {
            "staticlib" => {
                if cfg!(windows) {
                    format!("{}.lib", name)
                } else {
                    format!("lib{}.a", name)
                }
            }
            "dylib" | "sharedlib" | "cdylib" => {
                if cfg!(windows) {
                    format!("{}.dll", name)
                } else if cfg!(target_os = "macos") {
                    format!("lib{}.dylib", name)
                } else {
                    format!("lib{}.so", name)
                }
            }
            "dll" => format!("{}.dll", name),
            _ => {
                if cfg!(windows) {
                    format!("{}.exe", name)
                } else {
                    name.to_string()
                }
            }
        }
    }
}
