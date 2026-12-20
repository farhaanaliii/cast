<div align="center">

# Cast

**The Cargo experience for C and C++.**

[![CI](https://github.com/farhaanaliii/cast/actions/workflows/ci.yml/badge.svg)](https://github.com/farhaanaliii/cast/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)
[![Release](https://img.shields.io/github/v/release/farhaanaliii/cast?include_prereleases&label=release)](https://github.com/farhaanaliii/cast/releases)
[![Platforms](https://img.shields.io/badge/platforms-Linux%20%7C%20Windows-lightgrey.svg)](#installation)
[![C17](https://img.shields.io/badge/built%20with-C17-blue.svg)](https://en.cppreference.com/w/c)

One manifest. One lockfile. Parallel incremental builds, dependencies with
recipes, and no build scripts - in a single binary.

</div>

## Why Cast

- **Cargo-style workflow** - `cast new`, `cast build`, `cast run`, `cast test`.
  A declarative `Cast.toml` manifest, a `Cast.lock` lockfile, and a strict CLI
  where unknown flags and arguments fail with a plain error instead of being
  ignored.
- **Dependencies that just work** - path, git, and registry dependencies.
  Upstream C and C++ trees that do not follow the Cast layout build as-is
  through a recipe. Everything a dependency needs at compile or link time
  propagates to your app automatically, so adding the dependency is the whole
  job.
- **No build scripts, ever** - a dependency only compiles the sources its
  recipe or native manifest names. Cast never runs arbitrary code from a
  dependency, never guesses a layout, and never stores credentials.
- **Fast rebuilds** - compiler depfiles track exact header dependencies, a
  build fingerprint covers manifest, flags, compiler, and profile, and sources
  compile in parallel by default.

> [!NOTE]
> Cast is currently beta (`0.1.0-beta.2`), not stable yet. The public
> package index is built in as the default `cast` registry; private
> registries can be declared by name, as described under
> [Registries](#registries).

## Contents

- [Quick start](#quick-start)
- [Installation](#installation)
- [Commands](#commands)
- [The manifest](#the-manifest)
- [Dependencies](#dependencies)
- [Platform sections](#platform-sections)
- [Source selection](#source-selection)
- [How it works](#how-it-works)
- [Advanced recipes](#advanced-recipes)
- [Current limits](#current-limits)
- [Contributing](#contributing)
- [License](#license)

## Quick start

```bash
cast new my_app --cpp
cd my_app
cast run
```

That scaffolds a C++ application with a `Cast.toml`, a `src/` directory, and
sensible warning flags, then builds and runs it. Variants:

```bash
cast new my_c_app --c        # C application (default is C++)
cast new my_lib --lib        # static library (.a / .lib)
cast new my_shared --dylib   # dynamic library (.so / .dll), --shared works too
cast init --cpp              # scaffold in the current directory instead
cast info                    # project and toolchain summary
cast info --json             # the same, machine-readable
```

Add a registry dependency with `cast add`, or edit `Cast.toml` directly -
for example a path dependency, or a git dependency with a recipe for an
upstream tree:

```bash
cast search json       # find packages in the public index
cast add cjson         # newest version, written to Cast.toml and Cast.lock
cast add cjson@1.7.19  # exact version
cast tree              # show the resolved dependency tree
cast remove cjson      # remove it from Cast.toml and Cast.lock
```

The shorthand form is a version only, resolved through the default
registry with nothing else to configure:

```toml
[dependencies]
cjson = "1.7.19"
```

```toml
[dependencies]
mylib = "../mylib"

[dependencies.cjson]
git = "https://github.com/DaveGamble/cJSON"
tag = "v1.7.19"
lang = "c"
edition = "c99"
target_type = "staticlib"
sources = ["cJSON.c", "cJSON_Utils.c"]
include_dirs = ["."]
```

Then `cast build` fetches, builds, and links it, and pins the exact commit in
`Cast.lock`. `cast update` moves it when a newer tag appears.

## Installation

| Platform | Command |
| --- | --- |
| Linux (x86_64) | `curl -LsSf https://raw.githubusercontent.com/farhaanaliii/cast/main/install.sh \| sh` |
| Windows (x86_64, PowerShell) | `irm https://raw.githubusercontent.com/farhaanaliii/cast/main/install.ps1 \| iex` |

The installers download that pinned GitHub prerelease build for your platform,
verify its SHA-256 checksum against `SHA256SUMS.txt`, and install `cast` to
`~/.local/bin` (Linux) or `%USERPROFILE%\.local\bin` (Windows). Pin a
version with `CAST_VERSION=v0.1.0-beta.2`, or change the install directory with
`CAST_INSTALL_DIR`. Release archives can also be downloaded manually from
[GitHub Releases](https://github.com/farhaanaliii/cast/releases), with checksums
in `SHA256SUMS.txt`. Prebuilt builds are available once the first release is
published. There is no prebuilt macOS build; on macOS, compile from
source as below.

### Build from source

With CMake 3.16+ and a C17 toolchain (`gcc` or `clang`):

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

Once you have a `cast` binary, Cast builds itself:

```bash
cast build --release   # output at target/release/cast
```

Both routes use the same strict warnings, defines, profile flags, and
LTO settings from `scripts/build-flags.txt`. CMake reads that file
directly; `scripts/check-build-flags.py` checks the copy in
`Cast.toml`, which cannot include another file. Warnings are errors in CI
(`-DCAST_WERROR=ON` for CMake) and always in Cast self-host builds. GCC-only warning spellings are added only where the
compiler is known to be GCC.

## Commands

Every command has help: `cast help <command>` or `cast <command> --help`.
Global options are `-v` / `--verbose`, `-h` / `--help`, and `-V` / `--version`.
`cast --version` prints the version, the commit the binary was built from,
the host target, and the build profile:

```text
cast 0.1.0-beta.2
commit: 94dbaa7fbb205061933e3abf117693ba8710ee88
host: x86_64-pc-windows-gnu
profile: release
```

The commit comes from the `CAST_BUILD_COMMIT` environment variable when
the build sets it (release and CI workflows set it from the workflow
commit). CMake builds fall back to the git HEAD of the source tree. A Cast self-host build sets it explicitly:

```sh
CAST_BUILD_COMMIT=$(git rev-parse HEAD) cast build --release
```

```powershell
$env:CAST_BUILD_COMMIT = git rev-parse HEAD
cast build --release
```

Every build, run, test, and check also writes
`compile_commands.json` at the project root with the exact compiler
arguments for each project source, dependency include directories
and defines included, so clangd and other editors get real flags
with no `.clangd` file or manual step. Scaffolded projects
gitignore it.

Without it the commit prints `unknown`. The same variable becomes a
`CAST_BUILD_COMMIT` define in any Cast build, so a project can embed
its commit the same way.

| Command | What it does | Key options |
| --- | --- | --- |
| `cast new <path>` | Create a new project directory | `--c`, `--cpp` / `--cxx` (default), `--lib`, `--dylib` / `--shared` |
| `cast init` | Create a project in the current directory | same as `new` |
| `cast build` | Compile the package | `-r` / `--release`, `-j <N>` / `--jobs <N>`, `--offline`, `-v` |
| `cast run` | Build and execute the binary target | build options, plus `-- <args>` passed to the program |
| `cast test` | Discover, build, and run tests under `tests/` | `-r`, `-j <N>`, `--offline`, `-v` |
| `cast check` | Syntax-check without linking | `-r`, `-j <N>`, `--offline`, `-v` |
| `cast update [name]` | Move git and registry dependencies in `Cast.lock` | `--offline`, `-v` |
| `cast add <name[@version]>` | Add a registry dependency to `Cast.toml` and `Cast.lock` | `--registry <name>`, `--offline`, `-v` |
| `cast remove <name>` | Remove a dependency from `Cast.toml` and `Cast.lock` | `-v` |
| `cast tree` | Display the resolved dependency tree | `--offline`, `-v` |
| `cast search <query>` | Search the registry index for packages | `--registry <name>`, `--offline`, `-v` |
| `cast clean` | Remove the target build directory | `--cache` global cache only, `--all` both, `-v` |
| `cast self update` | Update cast itself from GitHub releases | `--check` report only, `-v` |
| `cast fmt` | Format sources with `clang-format` | `--check` verifies without changing files |
| `cast info` | Project and toolchain summary | `--json` for machine-readable output |
| `cast help [command]` | Print help for Cast or one command | |

Parallel compilation uses the CPU count by default. `-j1` is an exact
sequential build. `--offline` builds from the dependency cache only, with no
fetching. `-v` shows the exact compiler and archiver commands.

Tests live under `tests/`; Cast links each test runner as an executable against
the package library and runs it.

`cast self update` downloads the newest release on the channel the
running binary belongs to: a beta build follows prereleases and the
stable release after them, a stable build follows stable releases
only. The archive is verified against the release `SHA256SUMS.txt`
before anything is replaced, and `--check` only reports. Release
tags are listed with `git ls-remote`, never the rate-limited GitHub
API, and downloads use the system `curl` and `tar`, like the
installers, with https-only redirects, a TLS 1.2 floor, timeouts,
and size caps. `cast clean --cache`
removes only the global dependency cache under `CAST_HOME` (default
`~/.cast/cache`) and works outside a project; `cast clean --all`
removes the project target directory and the cache.

## The manifest

Projects are configured by `Cast.toml` at the project root. Validation is
strict: malformed TOML, unknown sections or keys, wrong types, duplicate keys,
empty strings, and invalid values all fail with a plain error and a line
number. Nothing silently defaults.

A scaffolded manifest looks like this:

```toml
[package]
name = "my_app"
version = "0.1.0"
lang = "cpp"
edition = "c++20"
target_type = "bin"

[build]
compiler = "auto"
flags = ["-Wall", "-Wextra", "-Wpedantic", "-Wshadow", "-Wconversion", "-Wdouble-promotion", "-Wformat=2", "-Wundef", "-Wuninitialized"]
cflags = []
cxxflags = ["-Wold-style-cast"]
ldflags = []
include_dirs = ["include"]
src_dir = "src"
target_dir = "target"
libs = []
pkg_config = []

[profile.debug]
opt_level = 0
debug_info = true
flags = ["-g", "-Og", "-D_GLIBCXX_DEBUG", "-fno-omit-frame-pointer", "-fstack-protector-strong"]

[profile.release]
opt_level = 3
debug_info = false
flags = ["-O3", "-DNDEBUG", "-fstack-protector-strong"]
```

### `[package]` - all keys required

| Key | Type | Meaning |
| --- | --- | --- |
| `name` | string | Package name. Dependency keys must match it. |
| `version` | string | Package version. |
| `lang` | string | `"c"` or `"cpp"`. |
| `edition` | string | Language standard, must match `lang`. C: `c89` to `c23` and `gnu*` variants. C++: `c++98` to `c++26` and `gnu++*` variants. |
| `target_type` | string | `"bin"`, `"staticlib"`, or `"dylib"` (`"sharedlib"`, `"cdylib"`, and `"dll"` are accepted aliases for `"dylib"`). |

### `[build]` - all keys optional

| Key | Type | Default when omitted | Meaning |
| --- | --- | --- | --- |
| `compiler` | string | `"auto"` | Compiler to use. `"auto"` falls back to the `CC` / `CXX` environment variable, then detects `g++` / `clang++` / `c++` or `gcc` / `clang` / `cc`. Prefix commands such as `ccache gcc` work. MSVC `cl.exe` is not supported: Cast needs a GCC or Clang style compiler, such as MinGW gcc or clang on Windows. `AR` selects the archiver for static libraries. |
| `flags` | array of strings | empty | Compile flags for every source. The scaffold writes a strict warning set. |
| `cflags` | array of strings | empty | Extra flags for C sources only. |
| `cxxflags` | array of strings | empty | Extra flags for C++ sources only. The scaffold writes `-Wold-style-cast`. |
| `ldflags` | array of strings | empty | Link flags. Propagates to consumers. |
| `include_dirs` | array of strings | `["include"]` | Include directories, project-relative. |
| `src_dir` | string | `"src"` | Directory scanned recursively for sources. |
| `target_dir` | string | `"target"` | Build output directory. |
| `libs` | array of strings | empty | System libraries, linked as `-l<name>` unless the entry starts with `-`. Propagates to consumers. |
| `pkg_config` | array of strings | empty | pkg-config packages for compile and link flags. An entry can carry an install hint after a pipe, shown when the package is missing. Propagates to consumers. |
| `sources` | array of strings | empty | Exact project-relative source list; turns discovery off. See [Source selection](#source-selection). |
| `exclude` | array of strings | empty | Files or directory prefixes dropped from discovery. Cannot combine with `sources`. |
| `defines` | array of strings | empty | Preprocessor defines for this package, written without `-D`. |
| `public_defines` | array of strings | empty | Defines that also apply to every consumer compile. |
| `subsystem` | string | unset | `"gui"` for a Windows GUI executable with no console window, `"console"` for the explicit opposite. Propagates to the final app. |
| `resources` | array of strings | empty | Windows `.rc` files compiled with `windres` into the final executable. Propagates to the final app. |

### `[profile.debug]` and `[profile.release]`

| Key | Type | Debug default | Release default | Meaning |
| --- | --- | --- | --- | --- |
| `opt_level` | integer 0-3 | `0` | `3` | Optimization level. |
| `debug_info` | boolean | `true` | `false` | Emit debug information. |
| `flags` | array of strings | empty | empty | Extra flags for the profile, applied to compile and link. The scaffold writes `-g -Og` style debug flags and `-O3 -DNDEBUG` release flags. |
| `ldflags` | array of strings | empty | empty | Extra link flags for the profile only. |

### `[dependencies]`, `[registries]`, `[platforms.<os>]`

| Section | Shape | Meaning |
| --- | --- | --- |
| `[dependencies]` | `name = "1.7.19"` or `name = "../path"` | Registry dependency at an exact version from the default registry, or a path dependency on another Cast project. A value that looks like a version (digits and dots) is a registry version; anything else is a path. |
| `[dependencies.<name>]` | table | Git or registry dependency, with an optional recipe. See [Dependencies](#dependencies). |
| `[registries]` | `name = "https://..."` | Named registry index repositories. See [Registries](#registries). |
| `[platforms.windows]` / `[platforms.linux]` / `[platforms.macos]` | table | Append-only per-OS build settings. See [Platform sections](#platform-sections). |
| `[platforms.<os>.profile.debug]` / `[platforms.<os>.profile.release]` | table | Append-only per-OS, per-profile `flags` and `ldflags`. |

## Dependencies

Three kinds, one rule: the consumer manifest stays simple, and everything a
dependency needs propagates automatically - `libs`, pkg-config compile and link
flags, `ldflags`, `public_defines`, the Windows `subsystem`, and Windows
`resources`, transitively, in link order after the dependency artifact.

### Path dependencies

Another Cast project on disk. The key must match the dependency package name,
and the dependency must be a library target:

```toml
[dependencies]
mylib = "../mylib"
```

Cast builds dependencies recursively in the same profile and adds their include
directories to your compile. Cycles, missing paths, name mismatches, and binary
targets fail with a plain error.

### Git dependencies and recipes

A git dependency names a repository and exactly one of `tag` or `rev`. A `rev`
is a commit hash and stays pinned forever; a version `tag` can move with
`cast update`. Upstream repositories rarely follow the Cast layout, so a recipe
describes how to build the tree as-is:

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

| Recipe key | Type | Meaning |
| --- | --- | --- |
| `git` | string | Repository URL. Credential-bearing URLs are rejected. |
| `tag` / `rev` | string | Exactly one: a tag, or a pinned commit hash. |
| `version` / `registry` | string | Registry form instead of `git`: exact version, from the named registry or the default `cast` registry when `registry` is omitted. |
| `lang`, `edition`, `target_type` | string | Required together whenever any recipe field is present. A partial recipe fails plain instead of defaulting. |
| `sources`, `exclude` | array of strings | Source selection inside the checkout, same rules as [Source selection](#source-selection). Paths cannot escape the checkout. |
| `include_dirs` | array of strings | Include directories. When omitted, the checkout root is exposed. |
| `defines`, `public_defines` | array of strings | Defines for the package, and defines consumers also need. Written without `-D`. |
| `flags`, `ldflags` | array of strings | Raw compile and link flags. |
| `libs`, `pkg_config` | array of strings | System libraries and pkg-config packages. |
| `depends` | array of strings | Other packages from the same registry this recipe needs. Registry dependencies only. |
| `subsystem`, `resources` | string, array of strings | Windows GUI subsystem and `.rc` resources, propagated to the final app. |

Recipe priority when building a dependency:

1. The recipe in your manifest. An explicit override wins.
2. The recipe from the registry index entry.
3. A native `Cast.toml` inside the dependency tree, with a matching package name.
4. None of these: a plain error naming the dependency and what is missing.

### Registries

A registry is a git repository holding an index. The public index at
`https://github.com/farhaanaliii/cast-index` is built in as the default
registry, named `cast`, so a version-only dependency needs no registry
configuration at all, like crates.io for Cargo:

```toml
[dependencies]
cjson = "1.7.19"
```

`cast add cjson` writes that shorthand for you at the newest index
version, `cast add cjson@1.7.19` pins an exact version, `cast search`
finds packages, `cast tree` shows the resolved graph, and
`cast remove cjson` deletes the dependency and its lock entry. Add and
remove preserve the rest of `Cast.toml` exactly, comments included, and
a failed add or remove leaves the manifest unchanged.

Private registries are declared by name and selected per dependency.
Declaring a registry named `cast` overrides the builtin index URL,
which is how a private mirror of the public index is used. A registry
dependency asks for an exact version - there are no version ranges and
no solver:

```toml
[registries]
example = "https://example.com/cast-index"

[dependencies.cjson]
version = "1.7.19"
registry = "example"
```

The index holds one file per package at `index/<name>.toml`: `name`, `upstream`,
and `git` at the top, then one `[[versions]]` entry per version, newest last.
Cast clones from `git`, which normally points straight at the upstream
repository, because recipes never need a mirror clone. `upstream` is where
update checks watch for new tags. Each entry sets `version` plus `tag`, `rev`,
or both. A rev-only entry pins a full commit hash and needs no tag upstream,
which is how a package with no tags is published. A tag-only entry resolves
its tag upstream and the lockfile pins the resolved rev. With both, the tag
must resolve to exactly the pinned `rev`; a tag alone is never trusted over a
pinned rev. An entry with neither, a short or non-hex `rev`, and a `tag` or
`rev` that does not resolve upstream all fail plain, with line numbers where
the entry itself is wrong. Index entries are validated strictly when read. A
native Cast package omits the recipe fields and Cast uses its `Cast.toml`.

<details>
<summary>Index entry example</summary>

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

The same entry with no tag upstream drops `tag` and keeps the full hash:

```toml
[[versions]]
version = "1.7.19"
rev = "<full commit hash>"
```

</details>

Cast stores no credentials and reads none. Clones use system `git`, so
authentication is whatever git already has: credential store, SSH keys, or CI
tokens. Git runs non-interactive, so a missing credential fails plain and fast
instead of prompting and hanging. URLs containing credentials are rejected, so
tokens never land in manifests, lockfiles, index entries, or logs.

### Lockfile, update, and offline builds

`Cast.lock` sits beside `Cast.toml`, is written by Cast, and is committed by
you. A first build with git or registry dependencies writes it; path-only
projects get no lockfile. It pins the exact rev and a hash of the canonical
recipe fields for every dependency, plus the tag when the entry has one; a
rev-only entry locks with no tag line. Adding a dependency to `Cast.toml` by
hand needs no extra step: the next build, run, test, or check resolves and
pins it, printing `Updating` and `Locking` status lines, and removing one
prunes its entry. Existing pins never move during that sync. A build verifies
the source, version, tag, and rev of every existing pin; a recipe-hash-only
change at the same pin syncs the lock and prints `Locking`, while a source,
version, tag, or rev mismatch fails plain. The same
dependency name resolving to two different sources or revs in one graph fails
plain, naming both. No silent pick.

```bash
cast update            # update every dependency the manifest allows to move
cast update cjson      # update one dependency
cast update --offline  # cache only; fails plain when the cache lacks an entry
```

Registry dependencies move to the newest version in the index. Git dependencies
with a version tag move to a newer tag with the same prefix shape. Rev and path
dependencies never move, and neither do non-version tags. Update rewrites
`Cast.lock` only and never edits `Cast.toml`. It prints one line per changed
package and exits 0 when everything is up to date.

Fetched dependencies live in a cache under `~/.cast`, or under `CAST_HOME` when
that environment variable is set: shallow bare caches holding only the fetched
tag or rev at depth 1, checkouts at the pinned rev, and depth-1 index clones. With `--offline` on `build`, `run`, `test`, `check`, or `update`,
Cast uses the cache only - no clone, no fetch, no index pull - and a missing
cache entry fails plain, naming the dependency and the cache path.

## Platform sections

A native package with per-OS backends declares them in its own `Cast.toml`.
Sections are append-only: they add to `[build]`, never override it. The only
platform names are `windows`, `linux`, and `macos`; anything else, and any
unknown key, fails with a line number. Allowed keys are `sources`, `defines`,
`public_defines`, `libs`, `pkg_config`, `flags`, `ldflags`, `include_dirs`,
`resources`, and `subsystem`. A platform can also append profile-only flags
through `[platforms.<os>.profile.debug]` and
`[platforms.<os>.profile.release]`, each allowing only `flags` and
`ldflags`. Recipes use the same sections under
`[dependencies.<name>.platforms.<os>]` and index entries under
`[versions.platforms.<os>]`.

A GUI library is the shape this exists for - Win32 on Windows, GTK on Linux,
and a consumer that lists nothing but the dependency:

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
pkg_config = ["gtk4|install with: sudo apt install libgtk-4-dev (Debian/Ubuntu), sudo dnf install gtk4-devel (Fedora), or sudo pacman -S gtk4 (Arch)"]
```

`subsystem = "gui"` gives a Windows GUI executable with no console window
(`-mwindows`); it is declared by the crate and propagates to the final app, so
consumers never set it. `resources` lists `.rc` files compiled with `windres`
into the final Windows executable, for the application manifest and icon; a
missing `windres` fails plainly, and on other platforms resources are skipped
with a plain note. Cast never installs system packages itself; a missing
pkg-config package fails with its install hint.

## Source selection

By default Cast discovers C/C++ sources recursively under `src_dir`. Two
`[build]` keys control that selection, so existing trees build without moving
files. An exact list turns discovery off - a library that keeps its sources at
the repository root, like cJSON, builds as-is:

```toml
[build]
sources = ["cJSON.c", "cJSON_Utils.c"]
include_dirs = ["."]
```

Or keep discovery and drop files or directory prefixes - a project with one
file that must not compile, like the fmt C++ module interface, excludes just
that file:

```toml
[build]
src_dir = "src"
exclude = ["src/fmt.cc"]
```

Rules are strict, and violations fail with a plain error naming the entry:
`sources` and `exclude` cannot combine, lists must not be empty, entries must
be relative paths inside the project without `..`, listed sources must exist
and be C/C++ source files, duplicates are rejected, and an `exclude` entry that
matches nothing is an error so typos cannot silently do nothing. There are no
glob patterns. Backslashes and forward slashes are both accepted and
normalized. Build, check, info, and fmt all use the same resolved source list.

## How it works

```mermaid
flowchart LR
    A[Cast.toml] --> B[Strict manifest<br/>validation]
    B --> C[Dependency resolver<br/>path / git / registry]
    C --> D[Fetch into cache<br/>system git, pinned rev]
    D --> E[Recipe or native<br/>manifest per package]
    E --> F[Parallel compile<br/>depfiles + fingerprint]
    F --> G[Link with propagated<br/>libs and flags]
    C --> H[Cast.lock<br/>rev + recipe hash]
    H --> C
```

Incremental builds are exact, not timestamp guesses: compiler depfiles
(`-MMD -MP`) record the real header dependencies of every object, so touching a
header recompiles only its dependents. A build fingerprint covers the manifest,
effective flags, compiler, profile, dependency data, and the resolved source
list, so configuration changes recompile and relink instead of going stale.
Object names are collision-free, and parallel jobs capture per-job output and
report failures in source order. Ctrl+C stops launching new jobs, terminates
running compilers, removes partial objects, and exits with code 130.

Concurrent Cast runs are safe: an OS lock serializes dependency cache
mutation and builds of the same output directory, so two builds sharing one
cache or one dependency checkout wait instead of corrupting each other.
`Cast.lock`, the build fingerprint, generated files, and manifests are
written atomically (temp file, flush, rename), so a crash never leaves a
torn file.

Shared libraries carry a soname on Linux and an install name on macOS, a
Windows import library (`lib<name>.dll.a`) is generated next to the DLL, and
a consumer executable gets an rpath to dependency artifact directories plus
a copy of each shared library next to itself, so it runs without loader
path setup. The Windows binary embeds a UTF-8 code page and long-path
manifest, and compiler arguments are passed relative to the project
root, so unicode project paths and paths past `MAX_PATH` work where the
system allows long paths.

## Advanced recipes

Three generic primitives cover projects a flat recipe cannot, without Cast
knowing anything about a specific project. They work the same in a consumer
recipe and in an index entry, and the index still holds exactly one file per
package.

<details>
<summary>Platform appends in recipes</summary>

Per-OS sources, defines, public defines, libs, pkg-config packages, flags,
ldflags, include dirs, resources, subsystem, and generated lines. Append-only,
never override. The same keys work in native `[platforms.<os>]` sections,
except `generate_lines`, which is recipe-only:

```toml
[dependencies.example.platforms.windows]
sources = ["src/win.c"]
libs = ["ws2_32"]

[dependencies.example.platforms.linux]
sources = ["src/unix.c"]
libs = ["dl", "pthread"]
```

In an index entry the same sections are `[versions.platforms.windows]` and so
on, after the `[[versions]]` entry they belong to.

</details>

<details>
<summary>Generated files</summary>

Config headers and similar files that upstream build systems normally produce
by probing. The recipe lists opaque lines; Cast writes them, in order, to the
named file under `target/<profile>/generated/` before compiling, puts that
directory first on the include path, and exposes it to consumers. Nothing is
stored anywhere else, and the lines are part of the recipe hash and build
fingerprint, so editing them rebuilds:

```toml
[dependencies.example.generate]
file = "config.h"
lines = ["#define HAVE_SOCKET 1", "#define SIZEOF_OFF_T 8"]

[dependencies.example.platforms.windows]
generate_lines = ["#define HAVE_WINSOCK2_H 1"]
```

The file name must be a safe relative path. Platform `generate_lines` append
after the base lines and need a generate section.

A generated file that is itself a C or C++ source compiles when `sources`
names it. That is the single-header shape: the recipe generates the one
implementation translation unit, and consumers only include the header.

```toml
[dependencies.stb]
git = "https://github.com/nothings/stb"
rev = "<full commit hash>"
lang = "c"
edition = "c99"
target_type = "staticlib"
sources = ["stb.c"]
include_dirs = ["."]
libs = ["m"]

[dependencies.stb.generate]
file = "stb.c"
lines = ["#define STB_IMAGE_IMPLEMENTATION", "#include \"stb_image.h\""]
```

The generated source resolves under `target/<profile>/generated/`, never in
the checkout. If the checkout also contains a file at that path, the build
fails plain instead of shadowing it.

</details>

<details>
<summary>Recipe dependencies and public defines</summary>

One registry package can depend on others from the same registry:

```toml
depends = ["mbedtls"]
```

Recipe dependencies resolve transitively, pin in `Cast.lock` like any other
package, and link after the package that needs them. A cycle, or a name
resolving two ways, fails plain naming both sides. `depends` is only for
registry dependencies; a git dependency recipe cannot set it. There is no
version solver: a recipe dependency uses the locked version when present,
otherwise the newest index version, and `cast update` moves it like any other
registry dependency.

`public_defines` are defines the package also needs in consumer compiles, for
example a static-library marker macro. Cast passes them to every consumer.

</details>

## Current limits

> [!WARNING]
> Cast is beta software. The manifest and index formats can still change
> before the first stable release.

- **One target per package** - a library plus its CLI tool needs two packages
  connected by a path dependency.
- **Test discovery is fixed** - tests are discovered recursively under `tests/`
  with no directory configuration or exclusion yet.
- **Young public index** - the default `cast` registry is new and its
  recipe set is still growing; per-recipe build proof across platforms
  is not complete yet.
- **No version solver** - exact versions, tags, and pinned revs only.
  Conflicts fail plain instead of being resolved.
- **No build scripts and no probing** - projects that need a parser generator
  or machine probing at build time do not fit recipes. Everything else is
  data: sources, defines, generated lines, platform appends.

## Contributing

Issues and pull requests are welcome on
[GitHub](https://github.com/farhaanaliii/cast). See
[CONTRIBUTING.md](CONTRIBUTING.md) for building, testing, and commit style, and
[CHANGELOG.md](CHANGELOG.md) for what changed between versions.

Cast's own test suite is black-box shell and uses no network; the exact
commands are in [CONTRIBUTING.md](CONTRIBUTING.md#testing).

## License

Cast is licensed under the MIT License - see the [LICENSE](LICENSE) file for
details.
