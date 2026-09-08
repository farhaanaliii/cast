use std::fs;
use std::time::{SystemTime, UNIX_EPOCH};

#[test]
fn test_staticlib_unit_test_linking_and_verbose() {
    let nanos = SystemTime::now().duration_since(UNIX_EPOCH).unwrap().as_nanos();
    let dir = std::env::temp_dir().join(format!("cast_test_{}", nanos));
    fs::create_dir_all(&dir).unwrap();
    let project_path = &dir;

    let manifest_content = r#"
[package]
name = "math"
version = "0.1.0"
lang = "cpp"
edition = "c++20"
target_type = "staticlib"

[build]
compiler = "auto"
include_dirs = ["include"]
src_dir = "src"
target_dir = "target"
"#;

    fs::write(project_path.join("Cast.toml"), manifest_content).expect("failed to write manifest");

    let src_dir = project_path.join("src");
    let include_dir = project_path.join("include");
    let tests_dir = project_path.join("tests");

    fs::create_dir_all(&src_dir).unwrap();
    fs::create_dir_all(&include_dir).unwrap();
    fs::create_dir_all(&tests_dir).unwrap();

    fs::write(
        include_dir.join("math.hpp"),
        "int add(int a, int b);\n",
    )
    .unwrap();

    fs::write(
        src_dir.join("math.cpp"),
        "#include \"math.hpp\"\nint add(int a, int b) { return a + b; }\n",
    )
    .unwrap();

    fs::write(
        tests_dir.join("test_math.cpp"),
        "#include \"math.hpp\"\n#include <cassert>\nint main() { assert(add(2, 3) == 5); return 0; }\n",
    )
    .unwrap();

    let (manifest, _) = cast::manifest::Manifest::load_from_dir(project_path).unwrap();
    let builder = cast::builder::Builder::new(&manifest, project_path, false, true).unwrap();
    let build_res = builder.build().unwrap();

    assert!(build_res.target_path.exists());
    assert!(build_res.target_path.file_name().unwrap().to_str().unwrap().contains("libmath.a")
        || build_res.target_path.file_name().unwrap().to_str().unwrap().contains("math.lib"));

    let compiler = cast::compiler::Compiler::discover(&manifest).unwrap();
    let test_bin_dir = project_path.join("target/debug/tests");
    fs::create_dir_all(&test_bin_dir).unwrap();
    let test_obj = test_bin_dir.join("test_math.o");
    let test_bin = test_bin_dir.join("test_math");

    let compile_output = compiler.compile_object(&manifest, project_path, &tests_dir.join("test_math.cpp"), &test_obj, false, true).unwrap();
    assert!(compile_output.status.success());

    let link_objects = vec![test_obj, build_res.target_path.clone()];
    let link_output = compiler.link_executable(&manifest, project_path, &link_objects, &test_bin, false, true).unwrap();
    assert!(link_output.status.success());

    let run_status = std::process::Command::new(&test_bin).status().unwrap();
    assert!(run_status.success());

    let _ = fs::remove_dir_all(&dir);
}
