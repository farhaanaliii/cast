use crate::manifest::Manifest;
use anyhow::{bail, Result};
use colored::*;
use std::path::{Path, PathBuf};
use which::which;

#[derive(Debug, Clone)]
pub struct Compiler {
    pub path: PathBuf,
    pub is_cpp: bool,
}

fn format_cmd(cmd: &std::process::Command) -> String {
    let mut parts = Vec::new();
    let prog = cmd.get_program().to_string_lossy();
    if prog.contains(' ') {
        parts.push(format!("\"{}\"", prog));
    } else {
        parts.push(prog.to_string());
    }
    for arg in cmd.get_args() {
        let s = arg.to_string_lossy();
        if s.contains(' ') {
            parts.push(format!("\"{}\"", s));
        } else {
            parts.push(s.to_string());
        }
    }
    parts.join(" ")
}

impl Compiler {
    pub fn discover(manifest: &Manifest) -> Result<Self> {
        let is_cpp = manifest.package.lang.to_lowercase() != "c";
        let configured = manifest.build.compiler.as_str();

        if configured != "auto" {
            if let Ok(p) = which(configured) {
                return Ok(Self { path: p, is_cpp });
            } else {
                bail!("configured compiler `{}` was not found on PATH", configured);
            }
        }

        let candidates = if is_cpp {
            vec!["g++", "clang++", "c++"]
        } else {
            vec!["gcc", "clang", "cc"]
        };

        for candidate in candidates {
            if let Ok(p) = which(candidate) {
                return Ok(Self { path: p, is_cpp });
            }
        }

        bail!("no suitable C/C++ compiler found on PATH (tried g++, clang++, gcc, clang)")
    }

    pub fn compile_object(
        &self,
        manifest: &Manifest,
        project_dir: &Path,
        src: &Path,
        out_obj: &Path,
        release: bool,
        verbose: bool,
    ) -> Result<std::process::Output> {
        let mut cmd = std::process::Command::new(&self.path);
        cmd.arg("-c");
        cmd.arg(src);
        cmd.arg("-o");
        cmd.arg(out_obj);

        self.apply_flags(&mut cmd, manifest, project_dir, release);

        if verbose {
            println!("{:>12} {}", "Running".cyan().bold(), format_cmd(&cmd));
        }

        let output = cmd.output()?;
        Ok(output)
    }

    pub fn check_syntax(
        &self,
        manifest: &Manifest,
        project_dir: &Path,
        src: &Path,
        release: bool,
        verbose: bool,
    ) -> Result<std::process::Output> {
        let mut cmd = std::process::Command::new(&self.path);
        cmd.arg("-fsyntax-only");
        cmd.arg(src);

        self.apply_flags(&mut cmd, manifest, project_dir, release);

        if verbose {
            println!("{:>12} {}", "Running".cyan().bold(), format_cmd(&cmd));
        }

        let output = cmd.output()?;
        Ok(output)
    }

    pub fn link_executable(
        &self,
        manifest: &Manifest,
        _project_dir: &Path,
        objects: &[PathBuf],
        out_bin: &Path,
        release: bool,
        verbose: bool,
    ) -> Result<std::process::Output> {
        let mut cmd = std::process::Command::new(&self.path);
        cmd.arg("-o");
        cmd.arg(out_bin);
        for obj in objects {
            cmd.arg(obj);
        }

        for flag in &manifest.build.ldflags {
            cmd.arg(flag);
        }

        for lib in &manifest.build.libs {
            if lib.starts_with('-') {
                cmd.arg(lib);
            } else {
                cmd.arg(format!("-l{}", lib));
            }
        }

        if release {
            for flag in &manifest.profile.release.flags {
                cmd.arg(flag);
            }
        } else {
            for flag in &manifest.profile.debug.flags {
                cmd.arg(flag);
            }
        }

        if verbose {
            println!("{:>12} {}", "Running".cyan().bold(), format_cmd(&cmd));
        }

        Ok(cmd.output()?)
    }

    pub fn link_binary(
        &self,
        manifest: &Manifest,
        _project_dir: &Path,
        objects: &[PathBuf],
        out_bin: &Path,
        release: bool,
        verbose: bool,
    ) -> Result<std::process::Output> {
        let target_type = manifest.package.target_type.as_str();
        if target_type == "staticlib" {
            let ar_path = which("ar").unwrap_or_else(|_| PathBuf::from("ar"));
            let mut cmd = std::process::Command::new(ar_path);
            cmd.arg("rcs");
            cmd.arg(out_bin);
            for obj in objects {
                cmd.arg(obj);
            }
            if verbose {
                println!("{:>12} {}", "Running".cyan().bold(), format_cmd(&cmd));
            }
            return Ok(cmd.output()?);
        }

        let mut cmd = std::process::Command::new(&self.path);
        if target_type == "dylib" || target_type == "sharedlib" || target_type == "dll" || target_type == "cdylib" {
            cmd.arg("-shared");
        }
        cmd.arg("-o");
        cmd.arg(out_bin);
        for obj in objects {
            cmd.arg(obj);
        }

        for flag in &manifest.build.ldflags {
            cmd.arg(flag);
        }

        for lib in &manifest.build.libs {
            if lib.starts_with('-') {
                cmd.arg(lib);
            } else {
                cmd.arg(format!("-l{}", lib));
            }
        }

        if release {
            for flag in &manifest.profile.release.flags {
                cmd.arg(flag);
            }
        } else {
            for flag in &manifest.profile.debug.flags {
                cmd.arg(flag);
            }
        }

        if verbose {
            println!("{:>12} {}", "Running".cyan().bold(), format_cmd(&cmd));
        }

        Ok(cmd.output()?)
    }

    fn apply_flags(&self, cmd: &mut std::process::Command, manifest: &Manifest, project_dir: &Path, release: bool) {
        let target_type = manifest.package.target_type.as_str();
        if target_type == "dylib" || target_type == "sharedlib" || target_type == "dll" || target_type == "cdylib" {
            cmd.arg("-fPIC");
        }

        let edition = &manifest.package.edition;
        if !edition.is_empty() {
            cmd.arg(format!("-std={}", edition));
        }

        for inc in &manifest.build.include_dirs {
            let inc_path = Path::new(inc);
            let full_inc = if inc_path.is_relative() {
                project_dir.join(inc_path)
            } else {
                inc_path.to_path_buf()
            };
            cmd.arg(format!("-I{}", full_inc.display()));
        }

        for flag in &manifest.build.flags {
            cmd.arg(flag);
        }

        if self.is_cpp {
            for flag in &manifest.build.cxxflags {
                cmd.arg(flag);
            }
        } else {
            for flag in &manifest.build.cflags {
                cmd.arg(flag);
            }
        }

        let profile = if release {
            &manifest.profile.release
        } else {
            &manifest.profile.debug
        };

        cmd.arg(format!("-O{}", profile.opt_level));

        for flag in &profile.flags {
            cmd.arg(flag);
        }
    }
}
