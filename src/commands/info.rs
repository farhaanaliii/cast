use crate::compiler::Compiler;
use crate::manifest::Manifest;
use anyhow::Result;
use serde::Serialize;
use std::env;
use std::path::PathBuf;
use walkdir::WalkDir;

#[derive(Serialize)]
pub struct ProjectInfo {
    pub package_name: String,
    pub version: String,
    pub language: String,
    pub edition: String,
    pub target_type: String,
    pub compiler_path: PathBuf,
    pub compiler_type: String,
    pub src_dir: PathBuf,
    pub include_dirs: Vec<PathBuf>,
    pub source_files: Vec<PathBuf>,
    pub header_files: Vec<PathBuf>,
}

pub fn execute(json: bool) -> Result<()> {
    let cwd = env::current_dir()?;
    let (manifest, _) = Manifest::load_from_dir(&cwd)?;
    let compiler = Compiler::discover(&manifest)?;

    let src_dir = cwd.join(&manifest.build.src_dir);
    let mut source_files = Vec::new();
    let mut header_files = Vec::new();

    if src_dir.exists() {
        for entry in WalkDir::new(&src_dir).into_iter().filter_map(|e| e.ok()) {
            if entry.file_type().is_file() {
                if let Some(ext) = entry.path().extension().and_then(|s| s.to_str()) {
                    let ext_lower = ext.to_lowercase();
                    if ["cpp", "cxx", "cc", "c"].contains(&ext_lower.as_str()) {
                        source_files.push(entry.path().to_path_buf());
                    } else if ["hpp", "hxx", "h"].contains(&ext_lower.as_str()) {
                        header_files.push(entry.path().to_path_buf());
                    }
                }
            }
        }
    }

    let include_dirs: Vec<PathBuf> = manifest
        .build
        .include_dirs
        .iter()
        .map(|d| cwd.join(d))
        .collect();

    for inc_dir in &include_dirs {
        if inc_dir.exists() {
            for entry in WalkDir::new(inc_dir).into_iter().filter_map(|e| e.ok()) {
                if entry.file_type().is_file() {
                    if let Some(ext) = entry.path().extension().and_then(|s| s.to_str()) {
                        let ext_lower = ext.to_lowercase();
                        if ["hpp", "hxx", "h"].contains(&ext_lower.as_str()) {
                            header_files.push(entry.path().to_path_buf());
                        }
                    }
                }
            }
        }
    }

    source_files.sort();
    header_files.sort();
    header_files.dedup();

    let compiler_type = if compiler.is_cpp { "C++" } else { "C" }.to_string();

    let info = ProjectInfo {
        package_name: manifest.package.name.clone(),
        version: manifest.package.version.clone(),
        language: manifest.package.lang.clone(),
        edition: manifest.package.edition.clone(),
        target_type: manifest.package.target_type.clone(),
        compiler_path: compiler.path.clone(),
        compiler_type,
        src_dir,
        include_dirs,
        source_files,
        header_files,
    };

    if json {
        println!("{}", serde_json::to_string_pretty(&info)?);
    } else {
        println!("Package:      {} v{}", info.package_name, info.version);
        println!("Language:     {} ({})", info.language, info.edition);
        println!("Target Type:  {}", info.target_type);
        println!("Compiler:     {} ({})", info.compiler_path.display(), info.compiler_type);
        println!("Source Dir:   {}", info.src_dir.display());
        println!("Sources ({}):", info.source_files.len());
        for src in &info.source_files {
            println!("  - {}", src.display());
        }
        println!("Headers ({}):", info.header_files.len());
        for h in &info.header_files {
            println!("  - {}", h.display());
        }
    }

    Ok(())
}
