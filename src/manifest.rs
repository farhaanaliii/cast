use anyhow::{Context, Result};
use serde::{Deserialize, Serialize};
use std::fs;
use std::path::{Path, PathBuf};

#[derive(Debug, Serialize, Deserialize, Clone)]
pub struct Manifest {
    pub package: PackageConfig,
    #[serde(default)]
    pub build: BuildConfig,
    #[serde(default)]
    pub profile: ProfileMap,
}

#[derive(Debug, Serialize, Deserialize, Clone)]
pub struct PackageConfig {
    pub name: String,
    pub version: String,
    #[serde(default = "default_lang")]
    pub lang: String,
    #[serde(default = "default_edition")]
    pub edition: String,
    #[serde(default = "default_target_type")]
    pub target_type: String,
}

#[derive(Debug, Serialize, Deserialize, Clone)]
pub struct BuildConfig {
    #[serde(default = "default_compiler")]
    pub compiler: String,
    #[serde(default)]
    pub flags: Vec<String>,
    #[serde(default)]
    pub cflags: Vec<String>,
    #[serde(default)]
    pub cxxflags: Vec<String>,
    #[serde(default)]
    pub ldflags: Vec<String>,
    #[serde(default = "default_include_dirs")]
    pub include_dirs: Vec<String>,
    #[serde(default = "default_src_dir")]
    pub src_dir: String,
    #[serde(default = "default_target_dir")]
    pub target_dir: String,
    #[serde(default)]
    pub libs: Vec<String>,
}

#[derive(Debug, Serialize, Deserialize, Clone, Default)]
pub struct ProfileMap {
    #[serde(default)]
    pub debug: ProfileConfig,
    #[serde(default)]
    pub release: ProfileConfig,
}

#[derive(Debug, Serialize, Deserialize, Clone)]
pub struct ProfileConfig {
    #[serde(default)]
    pub opt_level: u8,
    #[serde(default = "default_true")]
    pub debug_info: bool,
    #[serde(default)]
    pub flags: Vec<String>,
}

fn default_lang() -> String {
    "cpp".to_string()
}

fn default_edition() -> String {
    "c++20".to_string()
}

fn default_target_type() -> String {
    "bin".to_string()
}

fn default_compiler() -> String {
    "auto".to_string()
}

fn default_include_dirs() -> Vec<String> {
    vec!["include".to_string()]
}

fn default_src_dir() -> String {
    "src".to_string()
}

fn default_target_dir() -> String {
    "target".to_string()
}

fn default_true() -> bool {
    true
}

impl Default for BuildConfig {
    fn default() -> Self {
        Self {
            compiler: default_compiler(),
            flags: Vec::new(),
            cflags: Vec::new(),
            cxxflags: Vec::new(),
            ldflags: Vec::new(),
            include_dirs: default_include_dirs(),
            src_dir: default_src_dir(),
            target_dir: default_target_dir(),
            libs: Vec::new(),
        }
    }
}

impl Default for ProfileConfig {
    fn default() -> Self {
        Self {
            opt_level: 0,
            debug_info: true,
            flags: Vec::new(),
        }
    }
}

impl Manifest {
    pub fn load_from_dir(dir: &Path) -> Result<(Manifest, PathBuf)> {
        let path = dir.join("Cast.toml");
        if !path.exists() {
            anyhow::bail!("could not find `Cast.toml` in `{}`", dir.display());
        }
        let content = fs::read_to_string(&path)
            .with_context(|| format!("failed to read `{}`", path.display()))?;
        let manifest: Manifest = toml::from_str(&content)
            .with_context(|| format!("failed to parse `{}`", path.display()))?;
        Ok((manifest, path))
    }

    pub fn create_default(name: &str, is_cpp: bool, target_type: &str) -> Self {
        let lang = if is_cpp { "cpp" } else { "c" };
        let edition = if is_cpp { "c++20" } else { "c17" };

        let flags = vec![
            "-Wall".to_string(),
            "-Wextra".to_string(),
            "-Wpedantic".to_string(),
            "-Wshadow".to_string(),
            "-Wconversion".to_string(),
            "-Wdouble-promotion".to_string(),
            "-Wformat=2".to_string(),
            "-Wundef".to_string(),
            "-Wuninitialized".to_string(),
        ];

        Self {
            package: PackageConfig {
                name: name.to_string(),
                version: "0.1.0".to_string(),
                lang: lang.to_string(),
                edition: edition.to_string(),
                target_type: target_type.to_string(),
            },
            build: BuildConfig {
                compiler: "auto".to_string(),
                flags,
                cflags: Vec::new(),
                cxxflags: vec!["-Wold-style-cast".to_string()],
                ldflags: Vec::new(),
                include_dirs: vec!["include".to_string()],
                src_dir: "src".to_string(),
                target_dir: "target".to_string(),
                libs: Vec::new(),
            },
            profile: ProfileMap {
                debug: ProfileConfig {
                    opt_level: 0,
                    debug_info: true,
                    flags: vec![
                        "-g".to_string(),
                        "-Og".to_string(),
                        "-D_GLIBCXX_DEBUG".to_string(),
                        "-fno-omit-frame-pointer".to_string(),
                        "-fstack-protector-strong".to_string(),
                    ],
                },
                release: ProfileConfig {
                    opt_level: 3,
                    debug_info: false,
                    flags: vec![
                        "-O3".to_string(),
                        "-DNDEBUG".to_string(),
                        "-fstack-protector-strong".to_string(),
                    ],
                },
            },
        }
    }
}
