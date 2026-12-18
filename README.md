<div align="center">

# Cast

[![C17](https://img.shields.io/badge/c-17-blue.svg)](https://en.cppreference.com/w/c)
[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)
[![GitHub](https://img.shields.io/badge/github-farhaanaliii%2Fcast-181717.svg)](https://github.com/farhaanaliii/cast)

A Cargo-inspired build tool for C and C++.

</div>

Cast brings Cargo-style project initialization, a manifest, incremental and parallel compilation, path, git, and registry dependencies with recipes for upstream layouts, a lockfile, system library and pkg-config linking, test running, syntax checking, code formatting, verbose compiler command logging, and machine-readable metadata inspection into a single tool. Registries are git index repositories that you declare yourself; a public index is coming soon, and there is no custom server.


## Features

- **Cargo-Style Workflow**: Subcommands including `new`, `init`, `build`, `run`, `test`, `check`, `update`, `clean`, `fmt`, and `info`.
- **Language & Target Flexibility**: Full support for C (`--c`) and C++ (`--cpp` / `--cxx`) across binary applications (`--bin`), static libraries (`--lib`), and dynamic/shared libraries (`--dylib` / `--shared`).
- **Custom Modern C Abstractions**: Built with custom `String`, `Buffer`, `Array`, `TomlDoc`, `Manifest`, `Compiler`, and `Builder` C modules.
- **Verbose Toolchain Logging**: View exact compiler (`g++`, `clang++`, `gcc`, `clang`) and archiver (`ar`) commands using `-v` / `--verbose`.
- **Test Runner Integration**: Automated test discovery in `tests/`, automatically linking test runners as executables against package static libraries or shared libraries.
- **AI Agent Friendly**: Detailed subcommand help text and `cast info --json` for machine-readable project metadata.
- **Strict Bug-Catching Flags**: Comprehensive warning and diagnostic flags (`-Wall`, `-Wextra`, `-Wpedantic`, `-Wshadow`, `-Wconversion`, `-Wold-style-cast`, `-Wdouble-promotion`, `-Wformat=2`, `-Wundef`, `-Wuninitialized`, `-D_GLIBCXX_DEBUG`, `-fstack-protector-strong`) enabled by default without causing compilation failures.
- **Manifest Configuration**: Projects are configured declaratively using `Cast.toml`.
- **Incremental Compilation**: Compiler depfiles track exact header dependencies, so a header change recompiles only its dependents. A build fingerprint covers the manifest, flags, compiler, and profile, so configuration changes recompile and relink instead of going stale.
- **Parallel Compilation**: Sources compile in parallel by default, using the CPU count. Pass `-j N` or `--jobs N` to control it, and `-j1` for exact sequential builds.
- **Dependencies**: Depend on other Cast library projects by path, on git repositories by tag or pinned rev, or on exact versions from a registry index (a public index is coming soon), including transitive dependencies. System libraries link through `libs`, and pkg-config packages through `pkg_config`.
- **Recipes**: Upstream C and C++ trees that do not follow the Cast layout build as-is through a recipe: language, edition, target type, exact sources or exclude, include dirs, defines, flags, libs, and pkg-config. Generic primitives cover harder trees: append-only platform sections, a generated file written from recipe lines, and recipe dependencies on other registry packages.
- **Lockfile and Update**: `Cast.lock` pins the exact rev and recipe hash of every git and registry dependency. `cast update` moves movable dependencies to their newest allowed version or tag, and `--offline` builds from the cache only.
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

Everything a dependency needs at compile or link time propagates to the final app automatically, transitively, in link order after the dependency artifact: `libs`, pkg-config compile and link flags, `ldflags`, `public_defines`, the Windows `subsystem`, and Windows `resources`. The consumer manifest stays platform-free; adding the dependency is the whole job, like Cargo.

System libraries and pkg-config packages are declared in `[build]`:

```toml
[build]
libs = ["m", "pthread"]
pkg_config = ["zlib", "openssl"]
```

`libs` entries link as `-l<name>` unless they already start with `-`. `pkg_config` packages resolve through the `pkg-config` tool for both compile and link flags, and fail plainly when pkg-config or a package is missing. An entry can carry an install hint after a pipe, shown in that error:

```toml
[build]
defines = ["MY_PRIVATE=1"]
public_defines = ["MY_PUBLIC=1"]
pkg_config = ["gtk4|install with: sudo apt install libgtk-4-dev (Debian/Ubuntu), sudo dnf install gtk4-devel (Fedora), or sudo pacman -S gtk4 (Arch)"]
```

`defines` apply to this package's own compiles; `public_defines` also apply to every consumer compile. Write macros without `-D`.

### Native platform sections

A native package with per-OS backends declares them in its own `Cast.toml`. Sections are append-only: they add to `[build]`, never override it. The only platform names are `windows`, `linux`, and `macos`; anything else, and any unknown key, fails with a line number. Allowed keys are `sources`, `defines`, `public_defines`, `libs`, `pkg_config`, `flags`, `ldflags`, `include_dirs`, `resources`, and `subsystem`:

```toml
[build]
sources = ["src/gui.c"]
public_defines = ["GUI_PUBLIC=1"]

[platforms.windows]
sources = ["src/gui_win32.c"]
libs = ["user32", "comctl32"]
subsystem = "gui"
resources = ["app.rc"]

[platforms.linux]
sources = ["src/gui_gtk.c"]
pkg_config = ["gtk4|install with: sudo apt install libgtk-4-dev"]
```

`subsystem = "gui"` in `[build]` or a platform section gives a Windows GUI executable with no console window (`-mwindows`); `"console"` is the explicit opposite. It is declared by the crate and propagates to the final app, so consumers never set it. `resources` lists `.rc` files compiled with `windres` into the final Windows executable, for the application manifest and icon; a missing `windres` fails plainly. On other platforms resources are skipped with a plain note. Cast never installs system packages itself; a missing pkg-config package fails with its install hint.

### Git dependencies and recipes

A git dependency names a repository and exactly one of `tag` or `rev`. A `rev` is a commit hash and stays pinned forever; a version `tag` can move with `cast update`. Upstream repositories rarely follow the Cast layout, so a recipe describes how to build the tree as-is:

```toml
[dependencies.cjson]
git = "https://github.com/DaveGamble/cJSON"
tag = "v1.7.19"
lang = "c"
edition = "c99"
target_type = "staticlib"
sources = ["cJSON.c", "cJSON_Utils.c"]
include_dirs = ["."]
defines = []
libs = []
pkg_config = []
```

Recipe fields are `lang`, `edition`, `target_type`, `sources`, `exclude`, `include_dirs`, `defines`, `flags`, `libs`, `pkg_config`, `depends`, `public_defines`, `ldflags`, `subsystem`, and `resources`. They are optional as a group: if any recipe field is present, `lang`, `edition`, and `target_type` are all required, so a partial recipe fails plain instead of defaulting. `sources` and `exclude` follow the source selection rules below and cannot combine; paths are relative to the dependency checkout root and cannot escape it. `defines` entries become `-D<entry>` compile flags and `flags` are raw compile flags. When `include_dirs` is omitted from a recipe, the checkout root is exposed. Unknown keys, wrong types, and empty strings fail with line numbers.

Recipe priority when building a dependency:

1. The recipe in your manifest. An explicit override wins.
2. The recipe from the registry index entry.
3. A native `Cast.toml` inside the dependency tree. Its package name must match the dependency name.
4. None of these: a plain error naming the dependency and what is missing. Cast never guesses a layout and never runs build scripts; a dependency only compiles the sources its recipe or native manifest names.

### Generic recipe primitives

Three primitives cover projects that a flat recipe cannot, without Cast knowing anything about a specific project. They work the same in a consumer recipe and in an index entry, and the index still holds exactly one file per package.

Platform appends add per-OS sources, defines, public defines, libs, pkg-config packages, flags, ldflags, include dirs, resources, subsystem, and generated lines. The same keys work in native `[platforms.<os>]` sections, except `generate_lines`, which is recipe-only. They only append, never override. The only platform names are `windows`, `linux`, and `macos`; anything else, and any other key, fails with a line number:

```toml
[dependencies.example.platforms.windows]
sources = ["src/win.c"]
libs = ["ws2_32"]

[dependencies.example.platforms.linux]
sources = ["src/unix.c"]
libs = ["dl", "pthread"]
```

In an index entry the same sections are `[versions.platforms.windows]` and so on, after the `[[versions]]` entry they belong to.

A generated file covers config headers and similar files that upstream build systems normally produce by probing. The recipe lists opaque lines; Cast writes them, in order, to the named file under `target/<profile>/generated/` before compiling, puts that directory first on the include path, and exposes it to consumers. Nothing is stored anywhere else, and the lines are part of the recipe hash and build fingerprint, so editing them rebuilds:

```toml
[dependencies.example.generate]
file = "config.h"
lines = ["#define HAVE_SOCKET 1", "#define SIZEOF_OFF_T 8"]

[dependencies.example.platforms.windows]
generate_lines = ["#define HAVE_WINSOCK2_H 1"]
```

The file name must be a safe relative path. Platform `generate_lines` append after the base lines and need a generate section.

Recipe dependencies let one registry package depend on others from the same registry:

```toml
depends = ["mbedtls"]
```

`public_defines` are defines the package also needs in consumer compiles, for example a static-library marker macro; Cast passes them to every consumer. Recipe dependencies resolve transitively, pin in `Cast.lock` like any other package, link after the package that needs them, and a cycle or a name resolving two ways fails plain naming both sides. `depends` is only for registry dependencies; a git dependency recipe cannot set it. There is still no version solver: a recipe dependency uses the locked version when present, otherwise the newest index version, and `cast update` moves it like any other registry dependency.

### Registries

A registry is a git repository holding an index, declared by name in `[registries]`. A public index is coming soon; until then, declare your own index repository. There is no hardcoded default registry. A registry dependency asks for an exact version from a named registry; there are no version ranges and no solver:

```toml
[registries]
example = "https://example.com/cast-index"

[dependencies.cjson]
version = "1.7.19"
registry = "example"
```

A `version` without a `registry`, or a registry that is not declared, is a plain error. A recipe in your manifest still wins over the index recipe.

The index repository holds one file per package at `index/<name>.toml`. The format is `name`, `upstream`, and `git` at the top, then one `[[versions]]` array-of-tables entry per version, newest last:

```toml
name = "cjson"
upstream = "https://github.com/DaveGamble/cJSON"
git = "https://github.com/DaveGamble/cJSON"

[[versions]]
version = "1.7.19"
tag = "v1.7.19"
rev = "<full commit hash the tag points at>"
lang = "c"
edition = "c99"
target_type = "staticlib"
sources = ["cJSON.c", "cJSON_Utils.c"]
include_dirs = ["."]
defines = []
libs = []
pkg_config = []
```

Cast clones from `git`, which normally points straight at the upstream repository, because recipes never need a mirror clone. `upstream` is where update checks watch for new tags. `rev` pins the exact commit and the tag must resolve to it; a tag alone is never trusted. A native Cast package omits the recipe fields and Cast uses its `Cast.toml`. Index entries are validated strictly, with line numbers, when read.

Cast stores no credentials and reads none. Clones use system `git`, so authentication is whatever git already has: credential store, SSH keys, or CI tokens. Git runs non-interactive, so a missing credential fails plain and fast instead of prompting and hanging. URLs containing credentials are rejected, so tokens never land in manifests, lockfiles, index entries, or logs.

### Cache and offline builds

Fetched dependencies live in a cache under `~/.cast`, or under `CAST_HOME` when that environment variable is set:

```text
~/.cast/cache/git/<name>-<hash of git URL>/        bare clone
~/.cast/cache/checkouts/<name>-<rev>/              working tree at the pinned rev
~/.cast/cache/index/<registry name>-<hash>/        index repository clone
```

Without `--offline`, Cast fetches only what is missing or stale for the requested rev. With `--offline` on `build`, `run`, `test`, `check`, or `update`, Cast uses the cache only: no clone, no fetch, no index pull. A missing cache entry fails plain, naming the dependency and the cache path.

### Lockfile

`Cast.lock` sits beside `Cast.toml`, is written by Cast, and is committed by you. A first build with git or registry dependencies writes it; path-only projects get no lockfile. The format is one `[[package]]` array-of-tables entry per pinned dependency:

```toml
# Generated by Cast. Do not edit.

[[package]]
name = "cjson"
source = "registry+example"
version = "1.7.19"
git = "https://github.com/DaveGamble/cJSON"
tag = "v1.7.19"
rev = "<full commit hash>"
recipe_hash = "<hash of the canonical recipe fields>"
```

Git dependencies use `source = "git"` and omit `version`; rev dependencies omit `tag`. The recipe hash covers lang, edition, target type, sources, exclude, include dirs, defines, flags, libs, pkg_config, depends, the generated file and its lines, and every platform append in canonical order. `cast update` accepts a recipe-hash-only change and rewrites the lock. A build with a lock present verifies the exact rev and recipe hash; any mismatch, a moved tag, an edited recipe, or a lock entry that no longer matches the manifest fails plain and tells you to run `cast update`. The same dependency name resolving to two different sources or revs in one graph fails plain, naming both. No silent pick.

### Updating

```bash
cast update            # update every dependency the manifest allows to move
cast update cjson      # update one dependency
cast update --offline  # cache only; fails plain when the cache lacks an entry
```

Registry dependencies move to the newest version in the index; the manifest version is the floor you asked for and the lock records the newest. Git dependencies with a version tag move to a newer tag with the same prefix shape, for example `v1.7.18` to `v1.7.19`. Rev and path dependencies never move, and neither do non-version tags or unparseable versions. Version comparison is numeric dotted after stripping a leading `v`, with pre-release suffixes sorting before the release. Update rewrites `Cast.lock` only and never edits `Cast.toml`. It prints one line per changed package, `Updating cjson 1.7.18 -> 1.7.19`, and prints that everything is up to date and exits 0 when there is nothing to do. A build after update uses the new lock.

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
cast build --offline  # Build from the dependency cache only
cast update           # Move git and registry dependencies in Cast.lock
cast update cjson     # Update one dependency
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

The matrix covers every command and feature, including incremental rebuilds, parallel jobs, path, git, and registry dependencies from local fixtures, lockfile pinning, update, offline builds, and error paths. It uses no network. Tools that are absent, such as `clang-format`, report explicit skips with a count.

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
