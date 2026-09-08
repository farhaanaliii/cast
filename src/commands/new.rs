use crate::manifest::Manifest;
use anyhow::{bail, Context, Result};
use colored::*;
use std::fs;
use std::path::Path;

pub fn execute(name: &str, is_cpp: bool, target_type: &str) -> Result<()> {
    let path = Path::new(name);
    if path.exists() {
        bail!("destination `{}` already exists", name);
    }

    let pkg_name = path
        .file_name()
        .and_then(|s| s.to_str())
        .unwrap_or(name);

    fs::create_dir_all(path)
        .with_context(|| format!("failed to create directory `{}`", name))?;

    create_project_files(path, pkg_name, is_cpp, target_type)?;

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

pub fn create_project_files(
    dir: &Path,
    name: &str,
    is_cpp: bool,
    target_type: &str,
) -> Result<()> {
    let manifest = Manifest::create_default(name, is_cpp, target_type);
    let manifest_toml = toml::to_string_pretty(&manifest)?;
    fs::write(dir.join("Cast.toml"), manifest_toml)?;

    let src_dir = dir.join("src");
    let inc_dir = dir.join("include");
    fs::create_dir_all(&src_dir)?;
    fs::create_dir_all(&inc_dir)?;

    let gitignore_content = "target/\n*.o\n*.a\n*.so\n*.dylib\n*.dll\n*.out\n.DS_Store\n";
    fs::write(dir.join(".gitignore"), gitignore_content)?;

    let is_dylib = target_type == "dylib" || target_type == "sharedlib";
    let is_lib = is_dylib || target_type == "staticlib";
    let name_upper = name.to_uppercase();

    if is_lib {
        if is_cpp {
            let header = if is_dylib {
                format!(
                    "#pragma once\n\n#if defined(_WIN32) || defined(__CYGWIN__)\n  #define EXPORT __declspec(dllexport)\n#else\n  #define EXPORT __attribute__((visibility(\"default\")))\n#endif\n\nnamespace {} {{\n    EXPORT void hello();\n}}\n",
                    name
                )
            } else {
                format!("#pragma once\n\nnamespace {} {{\n    void hello();\n}}\n", name)
            };
            fs::write(inc_dir.join(format!("{}.hpp", name)), header)?;

            let src = format!(
                "#include <iostream>\n#include \"{}.hpp\"\n\nnamespace {} {{\n    void hello() {{\n        std::cout << \"Hello from {} library!\" << std::endl;\n    }}\n}}\n",
                name, name, name
            );
            fs::write(src_dir.join("lib.cpp"), src)?;
        } else {
            let header = if is_dylib {
                format!(
                    "#ifndef {}_H\n#define {}_H\n\n#if defined(_WIN32) || defined(__CYGWIN__)\n  #define EXPORT __declspec(dllexport)\n#else\n  #define EXPORT __attribute__((visibility(\"default\")))\n#endif\n\nEXPORT void hello(void);\n\n#endif\n",
                    name_upper, name_upper
                )
            } else {
                format!("#ifndef {}_H\n#define {}_H\n\nvoid hello(void);\n\n#endif\n", name_upper, name_upper)
            };
            fs::write(inc_dir.join(format!("{}.h", name)), header)?;

            let src = format!(
                "#include <stdio.h>\n#include \"{}.h\"\n\nvoid hello(void) {{\n    printf(\"Hello from {} library!\\n\");\n}}\n",
                name, name
            );
            fs::write(src_dir.join("lib.c"), src)?;
        }
    } else {
        if is_cpp {
            let header = format!("#pragma once\n\n// Header file for {}\n", name);
            fs::write(inc_dir.join(format!("{}.hpp", name)), header)?;

            let src = format!(
                "#include <iostream>\n#include \"{}.hpp\"\n\nint main(int argc, char* argv[]) {{\n    std::cout << \"Hello, World!\" << std::endl;\n    return 0;\n}}\n",
                name
            );
            fs::write(src_dir.join("main.cpp"), src)?;
        } else {
            let header = format!(
                "#ifndef {}_H\n#define {}_H\n\n// Header file for {}\n\n#endif\n",
                name.to_uppercase(),
                name.to_uppercase(),
                name
            );
            fs::write(inc_dir.join(format!("{}.h", name)), header)?;

            let src = format!(
                "#include <stdio.h>\n#include \"{}.h\"\n\nint main(int argc, char* argv[]) {{\n    printf(\"Hello, World!\\n\");\n    return 0;\n}}\n",
                name
            );
            fs::write(src_dir.join("main.c"), src)?;
        }
    }

    Ok(())
}
