<div align="center">

# Cast

[![C17](https://img.shields.io/badge/c-17-blue.svg)](https://en.cppreference.com/w/c)
[![Rust](https://img.shields.io/badge/rust-2021-orange.svg)](https://www.rust-lang.org)
[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)
[![GitHub](https://img.shields.io/badge/github-farhaanaliii%2Fcast-181717.svg)](https://github.com/farhaanaliii/cast)

A modern, fast, Cargo-inspired build tool and package manager for C and C++.

</div>

Cast simplifies C and C++ development by bringing Cargo-style project initialization, manifest management, incremental compilation, test runner integration, syntax checking, code formatting, verbose compiler command logging, and machine-readable metadata inspection into a single tool.

Cast features both a native modern C implementation in `src-c` and a reference Rust implementation in `src`.

## Features

- **Cargo-Style Workflow**: Subcommands including `new`, `init`, `build`, `run`, `test`, `check`, `clean`, `fmt`, and `info`.
- **Language & Target Flexibility**: Full support for C (`--c`) and C++ (`--cpp` / `--cxx`) across binary applications (`--bin`), static libraries (`--lib`), and dynamic/shared libraries (`--dylib` / `--shared`).
- **Custom Modern C Abstractions**: Built with custom `String`, `Buffer`, `Array`, `TomlDoc`, `Manifest`, `Compiler`, and `Builder` C modules.
- **Verbose Toolchain Logging**: View exact compiler (`g++`, `clang++`, `gcc`, `clang`) and archiver (`ar`) commands using `-v` / `--verbose`.
- **Test Runner Integration**: Automated test discovery in `tests/`, automatically linking test runners as executables against package static libraries or shared libraries.
- **AI Agent Friendly**: Detailed subcommand help text and `cast info --json` for machine-readable project metadata.
- **Strict Bug-Catching Flags**: Comprehensive warning and diagnostic flags (`-Wall`, `-Wextra`, `-Wpedantic`, `-Wshadow`, `-Wconversion`, `-Wold-style-cast`, `-Wdouble-promotion`, `-Wformat=2`, `-Wundef`, `-Wuninitialized`, `-D_GLIBCXX_DEBUG`, `-fstack-protector-strong`) enabled by default without causing compilation failures.
- **Manifest Configuration**: Projects are configured declaratively using `Cast.toml`.
- **Incremental Compilation**: Compiles only modified source files and header dependencies to minimize build times.
- **Compiler Auto-Detection**: Automatically detects and uses installed toolchains (`g++`, `clang++`, `gcc`, `clang`).
- **Code Formatting**: Integrated code formatting using `clang-format`.

## Installation

Ensure you have a C/C++ toolchain installed on your system.

### Building C Version with Cast

```bash
./target/release/cast build
```

This compiles the native C source files in `src-c/` and places the output binary at `target/debug/cast`.

### Building Rust Version with Cargo

```bash
cargo build --release
```

Add `target/release/cast` or `target/debug/cast` to your system `PATH`.

## Quick Start

### Creating a New C++ Application

```bash
cast new my_app --cpp
cd my_app
cast run
```

### Creating a C Project

```bash
cast new my_c_app --c
cd my_c_app
cast run
```

### Creating a Dynamic / Shared Library (`.so` / `.dll`)

```bash
cast new my_shared_lib --dylib
cd my_shared_lib
cast build
```

### Creating a Static Library (`.a` / `.lib`)

```bash
cast new my_static_lib --lib
cd my_static_lib
cast build
```

### Inspecting Project & Toolchain (Human & AI Agent Mode)

```bash
cast info        # Human-readable project summary
cast info --json # Machine-readable JSON output
```

## Configuration Manifest (`Cast.toml`)

Projects created with Cast contain a `Cast.toml` file at the root:

```toml
[package]
name = "my_shared_lib"
version = "0.1.0"
edition = "c++20"
lang = "cpp"
target_type = "dylib" # "bin", "staticlib", or "dylib"

[build]
compiler = "auto"
flags = [
    "-Wall", "-Wextra", "-Wpedantic", "-Wshadow",
    "-Wconversion", "-Wdouble-promotion", "-Wformat=2",
    "-Wundef", "-Wuninitialized"
]
cxxflags = ["-Wold-style-cast"]
include_dirs = ["include"]
src_dir = "src"
target_dir = "target"
libs = []

[profile.debug]
opt_level = 0
debug_info = true
flags = [
    "-g", "-Og", "-D_GLIBCXX_DEBUG",
    "-fno-omit-frame-pointer", "-fstack-protector-strong"
]

[profile.release]
opt_level = 3
debug_info = false
flags = ["-O3", "-DNDEBUG", "-fstack-protector-strong"]
```

## Usage Reference

### Build and Run

```bash
cast build            # Build debug binary / library
cast build --release  # Build release binary / library
cast build --verbose  # Show exact compiler invocation commands (-v)
cast run              # Build and execute target (binary mode)
cast run -- arg1 arg2 # Pass arguments to target binary
```

### Testing

Place test source files under `tests/`. Cast automatically links test runners as executable binaries against package libraries.

```bash
cast test             # Discover and run unit tests
cast test --verbose   # View exact test compilation and linkage commands
```

### Syntax Checking and Formatting

```bash
cast check            # Fast syntax verification without linking
cast fmt              # Format C/C++ files using clang-format
cast fmt --check      # Verify formatting compliance
```

### Cleaning Artifacts

```bash
cast clean
```

## License

This project is licensed under the MIT License - see the [LICENSE](LICENSE) file for details.
