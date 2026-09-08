use crate::builder::Builder;
use crate::compiler::Compiler;
use crate::manifest::Manifest;
use anyhow::{bail, Context, Result};
use colored::*;
use std::env;
use std::fs;
use std::process::Command;
use walkdir::WalkDir;

pub fn execute(release: bool, verbose: bool) -> Result<()> {
    let cwd = env::current_dir()?;
    let (manifest, _) = Manifest::load_from_dir(&cwd)?;
    let tests_dir = cwd.join("tests");

    if !tests_dir.exists() {
        println!("{:>12} no tests found in `tests/`", "Warning".yellow().bold());
        return Ok(());
    }

    let builder = Builder::new(&manifest, &cwd, release, verbose)?;
    let build_res = builder.build()?;

    let mut test_sources = Vec::new();
    for entry in WalkDir::new(&tests_dir).into_iter().filter_map(|e| e.ok()) {
        if entry.file_type().is_file() {
            if let Some(ext) = entry.path().extension().and_then(|s| s.to_str()) {
                let ext_lower = ext.to_lowercase();
                if ["cpp", "cxx", "cc", "c"].contains(&ext_lower.as_str()) {
                    test_sources.push(entry.path().to_path_buf());
                }
            }
        }
    }

    if test_sources.is_empty() {
        println!("{:>12} no test files found under `tests/`", "Warning".yellow().bold());
        return Ok(());
    }

    let mode_str = if release { "release" } else { "debug" };
    let test_bin_dir = cwd
        .join(&manifest.build.target_dir)
        .join(mode_str)
        .join("tests");
    fs::create_dir_all(&test_bin_dir)?;

    let compiler = Compiler::discover(&manifest)?;
    let mut passed = 0;
    let mut failed = 0;

    for test_src in test_sources {
        let test_name = test_src
            .file_stem()
            .and_then(|s| s.to_str())
            .unwrap_or("test");
        let test_bin = test_bin_dir.join(test_name);

        println!("{:>12} test `{}`", "Compiling".green().bold(), test_name);

        let test_obj = test_bin_dir.join(format!("{}.o", test_name));
        let compile_output = compiler.compile_object(&manifest, &cwd, &test_src, &test_obj, release, verbose)?;
        if !compile_output.status.success() {
            eprintln!("{}", String::from_utf8_lossy(&compile_output.stderr));
            bail!("failed to compile test `{}`", test_name);
        }

        let link_objects = if manifest.package.target_type == "bin" {
            vec![test_obj]
        } else {
            vec![test_obj, build_res.target_path.clone()]
        };

        let link_output = compiler.link_executable(
            &manifest,
            &cwd,
            &link_objects,
            &test_bin,
            release,
            verbose,
        )?;
        if !link_output.status.success() {
            eprintln!("{}", String::from_utf8_lossy(&link_output.stderr));
            bail!("failed to link test `{}`", test_name);
        }

        println!("{:>12} {}", "Running".green().bold(), test_name);
        let status = Command::new(&test_bin).status().context("failed to execute test")?;

        if status.success() {
            println!("test {} ... {}", test_name, "ok".green().bold());
            passed += 1;
        } else {
            println!("test {} ... {}", test_name, "FAILED".red().bold());
            failed += 1;
        }
    }

    println!();
    if failed == 0 {
        println!(
            "test result: {}. {} passed; {} failed",
            "ok".green().bold(),
            passed,
            failed
        );
        Ok(())
    } else {
        println!(
            "test result: {}. {} passed; {} failed",
            "FAILED".red().bold(),
            passed,
            failed
        );
        bail!("some tests failed");
    }
}
