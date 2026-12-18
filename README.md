<div align="center">

# Cast

[![C17](https://img.shields.io/badge/c-17-blue.svg)](https://en.cppreference.com/w/c)
[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)
[![GitHub](https://img.shields.io/badge/github-farhaanaliii%2Fcast-181717.svg)](https://github.com/farhaanaliii/cast)

A Cargo-inspired build tool for C and C++.

</div>

Cast brings Cargo-style project initialization, a manifest, incremental and parallel compilation, local path dependencies, system library and pkg-config linking, test running, syntax checking, code formatting, verbose compiler command logging, and machine-readable metadata inspection into a single tool. There is no package registry, no crates system, and no dependency fetching: dependencies are local projects on disk, system libraries, and pkg-config packages only.


## Features

- **Cargo-Style Workflow**: Subcommands including `new`, `init`, `build`, `run`, `test`, `check`, `clean`, `fmt`, and `info`.
- **Language & Target Flexibility**: Full support for C (`--c`) and C++ (`--cpp` / `--cxx`) across binary applications (`--bin`), static libraries (`--lib`), and dynamic/shared libraries (`--dylib` / `--shared`).
- **Custom Modern C Abstractions**: Built with custom `String`, `Buffer`, `Array`, `TomlDoc`, `Manifest`, `Compiler`, and `Builder` C modules.
- **Verbose Toolchain Logging**: View exact compiler (`g++`, `clang++`, `gcc`, `clang`) and archiver (`ar`) commands using `-v` / `--verbose`.
- **Test Runner Integration**: Automated test discovery in `tests/`, automatically linking test runners as executables against package static libraries or shared libraries.
- **AI Agent Friendly**: Detailed subcommand help text and `cast info --json` for machine-readable project metadata.
- **Strict Bug-Catching Flags**: Comprehensive warning and diagnostic flags (`-Wall`, `-Wextra`, `-Wpedantic`, `-Wshadow`, `-Wconversion`, `-Wold-style-cast`, `-Wdouble-promotion`, `-Wformat=2`, `-Wundef`, `-Wuninitialized`, `-D_GLIBCXX_DEBUG`, `-fstack-protector-strong`) enabled by default without causing compilation failures.
- **Manifest Configuration**: Projects are configured declaratively using `Cast.toml`.
- **Incremental Compilation**: Compiler depfiles track exact header dependencies, so a header change recompiles only its dependents. A build fingerprint covers the manifest, flags, compiler, and profile, so configuration changes recompile and relink instead of going stale.
- **Parallel Compilation**: Sources compile in parallel by default, using the CPU count. Pass `-j N` or `--jobs N` to control it, and `-j1` for exact sequential builds.
- **Local Path Dependencies**: Depend on other Cast library projects by path, including transitive dependencies. System libraries link through `libs`, and pkg-config packages through `pkg_config`.
- **Source Selection**: Declare an exact `sources` list, or keep discovery under `src_dir` and drop files or directories with `exclude`. Existing project layouts build without restructuring.
- **Strict CLI**: Unknown flags, unknown subcommands, and extra arguments fail with a plain error. Every subcommand has help through `cast help <command>` and `cast <command> --help`.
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
libs = ["m"]
pkg_config = ["zlib"]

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

[dependencies]
mylib = "../mylib"
```

## Dependencies

Local path dependencies are other Cast projects on disk. The dependency key must match the dependency package name, and the dependency must be a library target (`staticlib` or `dylib`):

```toml
[dependencies]
mylib = "../mylib"
```

Cast builds dependencies recursively in the same profile, adds their include directories to your compile, and links their artifacts before transitive dependencies. Cycles, missing paths, name mismatches, and binary targets fail with a plain error. Public headers belong in the dependency include directories declared in its `Cast.toml`.

System libraries and pkg-config packages are declared in `[build]`:

```toml
[build]
libs = ["m", "pthread"]
pkg_config = ["zlib", "openssl"]
```

`libs` entries link as `-l<name>` unless they already start with `-`. `pkg_config` packages resolve through the `pkg-config` tool for both compile and link flags, and fail plainly when pkg-config or a package is missing.

There is no registry and no fetching. If a dependency is not on disk, Cast does not download it.

## Source Selection

By default Cast discovers C/C++ sources recursively under `src_dir`. Two `[build]` keys control that selection for projects whose layout does not match, so existing trees build without moving files.

`sources` is an exact list of project-relative files and turns discovery off. A library that keeps its sources at the repository root, like cJSON, builds as-is:

```toml
[build]
sources = ["cJSON.c", "cJSON_Utils.c"]
include_dirs = ["."]
```

`exclude` keeps discovery under `src_dir` and drops project-relative files or directory prefixes from it. A project with one file that must not compile, like the fmt C++ module interface, excludes just that file:

```toml
[build]
src_dir = "src"
exclude = ["src/fmt.cc"]
```

Rules are strict, and violations fail with a plain error naming the entry: `sources` and `exclude` cannot be used together, lists must not be empty, entries must be relative paths inside the project without `..`, listed sources must exist and be C/C++ source files, duplicates are rejected, and an `exclude` entry that matches nothing is an error so typos cannot silently do nothing. There are no glob patterns. Backslashes and forward slashes are both accepted and normalized. Build, check, info, and fmt all use the same resolved source list.

## Usage Reference

### Build and Run

```bash
cast build            # Build debug binary / library
cast build --release  # Build release binary / library
cast build --verbose  # Show exact compiler invocation commands (-v)
cast build -j4        # Compile with 4 parallel jobs (default: CPU count)
cast build -j1        # Compile sequentially
cast run              # Build and execute target (binary mode)
cast run -- arg1 arg2 # Pass arguments to target binary
cast help build       # Help for one subcommand
cast build --help     # Same help
```

### Testing

Tests for Cast itself:

```bash
bash tests/smoke.sh ./build/cast
bash tests/matrix.sh ./build/cast
```

The matrix covers every command and feature, including incremental rebuilds, parallel jobs, path dependencies, and error paths. Tools that are absent, such as `clang-format`, report explicit skips with a count.

Place test source files under `tests/`. Cast automatically links test runners as executable binaries against package libraries.

```bash
cast test             # Discover and run unit tests
cast test --verbose   # View exact test compilation and linkage commands
cast test -j4         # Compile tests with 4 parallel jobs
```

### Syntax Checking and Formatting

```bash
cast check            # Syntax verification without linking
cast check -j4        # Check with 4 parallel jobs
cast fmt              # Format C/C++ files using clang-format
cast fmt --check      # Verify formatting compliance
```

### Cleaning Artifacts

```bash
cast clean
```

## License

This project is licensed under the MIT License - see the [LICENSE](LICENSE) file for details.
