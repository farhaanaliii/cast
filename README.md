<div align="center">

# Cast

[![C17](https://img.shields.io/badge/c-17-blue.svg)](https://en.cppreference.com/w/c)
[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)
[![GitHub](https://img.shields.io/badge/github-farhaanaliii%2Fcast-181717.svg)](https://github.com/farhaanaliii/cast)

A Cargo-inspired build tool for C and C++.

</div>

Cast brings Cargo-style project initialization, a manifest, incremental compilation, test running, syntax checking, code formatting, verbose compiler command logging, and machine-readable metadata inspection into a single tool. It is a build tool only: there is no package registry, dependency fetching, or package manager yet.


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

### Prebuilt binary

Linux / macOS:

```bash
curl -LsSf https://raw.githubusercontent.com/farhaanaliii/cast/main/install.sh | sh
```

Windows (PowerShell):

```powershell
irm https://raw.githubusercontent.com/farhaanaliii/cast/main/install.ps1 | iex
```

Cast is currently beta (`0.1.0-beta.1`), not stable yet. The installers download that pinned GitHub prerelease build for your platform, verify its SHA-256 checksum against `SHA256SUMS.txt`, and install `cast` to `~/.local/bin` (Linux/macOS) or `%USERPROFILE%\.local\bin` (Windows). Prebuilt builds are available once the first release is published. Pin a version with `CAST_VERSION=v0.1.0-beta.1`, or change the install directory with `CAST_INSTALL_DIR`.

Release archives can also be downloaded manually from [GitHub Releases](https://github.com/farhaanaliii/cast/releases), with checksums in `SHA256SUMS.txt`.

### Build from source

Ensure you have a C17-compatible toolchain (`gcc` or `clang`) installed.

#### Bootstrap (first-time build)

Requires CMake 3.16+ and a C17-compatible toolchain (`gcc` or `clang`).

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

If CMake is not available, use the fallback scripts instead:

Linux / macOS:

```bash
bash scripts/bootstrap.sh
```

Windows (PowerShell):

```powershell
.\scripts\bootstrap.ps1
```

The scripts detect `gcc` or `clang` automatically and compile `src/` directly.


### Self-hosted build

Once you have a `cast` binary available:

```bash
cast build --release
```

This compiles `src/` and places the output binary at `target/release/cast`.

Add `target/release/cast` to your system `PATH`.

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

Smoke test for Cast itself:

```bash
bash tests/smoke.sh ./build/cast
```

Place test source files under `tests/`. Cast automatically links test runners as executable binaries against package libraries.

```bash
cast test             # Discover and run unit tests
cast test --verbose   # View exact test compilation and linkage commands
```

### Syntax Checking and Formatting

```bash
cast check            # Syntax verification without linking
cast fmt              # Format C/C++ files using clang-format
cast fmt --check      # Verify formatting compliance
```

### Cleaning Artifacts

```bash
cast clean
```

## License

This project is licensed under the MIT License - see the [LICENSE](LICENSE) file for details.
