# Changelog

All notable changes to Cast are documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and Cast follows [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

## [0.1.0-beta.3] - 2026-12-21

### Added

- Automatic formatting: a `.githooks/pre-commit` hook formats
  staged C files with the pinned clang-format and restages them,
  and CI commits formatting back on push to `main` with a
  `[skip ci]` guard. Pull requests are format-checked.

### Changed

- Dependency and index fetching is shallow: depth-1 fetches of
  only the tag or rev being resolved, and a depth-1 index clone,
  instead of cloning whole upstream history.

### Fixed

- Adding a dependency to `Cast.toml` by hand no longer fails the
  next build with a missing lock entry. Build, run, test, and
  check resolve and pin new git and registry dependencies, print
  `Updating` and `Locking` status lines, prune entries for
  removed dependencies, and leave existing pins untouched.
  A same-version index rev or recipe-hash change also syncs the
  lock on build instead of failing. Source, version, or tag
  mismatches still fail plain. `cast update` prints only changed
  packages, never same-version lines.
- Warm builds and checks no longer spawn git per dependency or
  force-rewrite dependency checkouts on every run, and `cast check`
  is incremental with per-source stamps and depfiles. The
  `Checking` status line prints before dependency resolution, and
  `Compiling` prints before the depfile scan when compile work is
  certain, so status lines appear instantly instead of seconds
  late. Lock waits print `Blocking waiting for file lock`.
- A link failure from a known undefined Windows API symbol now
  prints a hint naming the system library to declare, for example
  `libs = ["version"]` under `[platforms.windows]` for
  `GetFileVersionInfoW`.

### Security

- Self update downloads go through one hardened system-curl helper:
  no curlrc, no URL globbing, https only with https-only redirects
  and a TLS 1.2 floor, connect and total timeouts, and per-file
  size caps. Embedded credentials and non-https URLs are rejected
  before curl runs.

### Removed

- The bootstrap build scripts. Build from source with CMake, then
  Cast can build itself with `cast build --release`.

## [0.1.0-beta.2] - 2026-12-20

### Added

- The public package index is built in as the default `cast`
  registry, like crates.io for Cargo. A version-only dependency
  (`cjson = "1.7.19"` under `[dependencies]`, or a
  `[dependencies.cjson]` section with `version` and no `registry`)
  resolves through it with no registry configuration. Declaring a
  registry named `cast` in `[registries]` overrides the builtin
  index URL; other named registries work as before.
- `cast add <name[@version]>`, `cast remove <name>`, `cast tree`,
  and `cast search <query>`: Cargo-style dependency commands. Add
  resolves the newest or exact index version, writes the shorthand
  to `Cast.toml` preserving the rest of the file, and pins the exact
  version in `Cast.lock` without moving other dependencies. Remove
  deletes the dependency and prunes the lock. Tree prints the
  resolved graph. Search lists matching packages with their newest
  version. `--registry <name>` selects a named registry for add and
  search, `--offline` uses only the cache.
- `compile_commands.json` is generated at the project root on every
  build, run, test, and check, with the exact compiler arguments
  for each project source, dependency include directories and
  defines included. clangd picks it up with no `.clangd` file.
  Scaffolded projects gitignore it.

- `cast self update [--check]` updates the cast binary from GitHub
  releases on its own channel (prerelease builds follow prereleases
  and the stable release after them, stable builds follow stable
  only), verifying the archive against `SHA256SUMS.txt` before
  replacing anything, with Cargo-style Checking, Downloading,
  Installing, and Finished status lines. On Windows the running
  executable is renamed aside and cleaned up on the next run.
- `cast clean --cache` removes only the global dependency cache under
  `CAST_HOME` and works outside a project; `cast clean --all`
  removes the project target directory and the cache. Cache removal
  holds the cache lock and reports files and size removed.

- `cast --version` and `cast -V` print detailed build information:
  version, build commit, host target, and profile. The commit is
  injected from the `CAST_BUILD_COMMIT` environment variable by
  CMake, both bootstrap scripts, and Cast self-hosting, with
  `unknown` when it is not set.

- Cargo-style output throughout: right-aligned status verbs on
  stderr (`Compiling`, `Finished`, `Running`, `Creating`, `Removed`,
  cyan `Updating`, `Locking`, `Downloading`, and `Downloaded`), bold red
  `error:`, yellow `warning:`, and cyan `note:` and `help:` labels
  on a terminal, plain when piped or when `NO_COLOR` is set or
  `TERM=dumb`. Fetch progress prints and flushes before the actual
  clone, fetch, or checkout work, so a build never sits silent
  during network work. One `Downloading packages ...` line opens the
  download phase, `Downloaded name vX` closes each package, registry
  and git dependencies compile as name and version only while the
  root and path dependencies keep their path, lock creation prints
  `Locking N packages`, and builds finish with the Cargo
  ``Finished `dev` profile`` wording. Cache hits and warm builds
  print none of the download lines, and a fresh build prints only
  `Finished`.
- Platform profile sections (`[platforms.<os>.profile.debug]` and
  `[platforms.<os>.profile.release]`) append `flags` and `ldflags` for one
  OS and profile in native manifests and recipes, and profiles gain their
  own `ldflags`.
- One canonical build flag set in `scripts/build-flags.txt` for CMake, both
  bootstrap scripts, unit tests, and Cast self-hosting, checked by
  `scripts/check-build-flags.py`. CI and release builds run bootstrap and
  self-host on Linux and Windows with warnings as errors.

- A recipe generated file that is a C or C++ source compiles when `sources`
  names it, which gives single-header libraries their implementation
  translation unit inside the recipe. The generated source lives under
  `target/<profile>/generated/` and a checkout file at the same path fails
  plain instead of being shadowed.

- Registry index entries set `tag`, `rev`, or both. A rev-only entry pins a
  full commit hash and resolves with no tag upstream, locking the rev with
  no tag line. A tag-only entry locks the rev its tag resolves to. Both
  together still require the tag to resolve to exactly the pinned rev, and
  an entry with neither, a short rev, or a tag or rev missing upstream
  fails plain.

### Fixed

- Directory creation on Windows no longer tries to create the drive,
  UNC share, or extended-length root of a path, so a mixed-separator
  cache path like `C:\Users\<user>/.cast` creates correctly. Create
  failures now name the component and the OS reason.
- The release workflow publishes a pre-created draft release with the
  correct title and prerelease state instead of leaving it as a draft
  with whatever title it already had.

## [0.1.0-beta.1] - 2026-12-19

The first public beta release of Cast, a Cargo-inspired build tool for C and
C++.

### Added

- Cast as a single cross-platform C17 binary: `new`, `init`, `build`, `run`,
  `test`, `check`, `clean`, `fmt`, and `info` commands, with a `Cast.toml`
  manifest, compiler auto-detection, and `cast info --json`.
- Strict CLI: unknown flags, unknown subcommands, and extra arguments fail
  with a plain error. Every subcommand has help through `cast help <command>`
  and `cast <command> --help`.
- Strict manifest validation: malformed TOML, wrong types, unknown sections
  and keys, and invalid values are rejected with line numbers instead of
  silently building with defaults.
- Exact incremental builds: compiler depfiles track real header dependencies,
  and a build fingerprint covers the manifest, flags, compiler, profile,
  dependency data, and the resolved source list.
- Parallel compilation by default, controlled with `-j <N>` / `--jobs <N>`.
- Local path dependencies, system libraries through `libs`, and pkg-config
  packages through `pkg_config`, including transitive dependencies.
- Source selection: an exact `sources` list, or `exclude` entries that drop
  files or directory prefixes from discovery, so existing project layouts
  build without restructuring.
- Git dependencies by tag or pinned rev, with recipes that describe how to
  build upstream trees that do not follow the Cast layout.
- Registries: named git index repositories, exact-version dependencies, one
  recipe file per package in the index, and a public index coming soon.
- `Cast.lock` lockfile pinning the exact rev and recipe hash of every git and
  registry dependency, `cast update` to move movable dependencies, and
  `--offline` builds from the dependency cache only.
- Generic recipe primitives: append-only platform sections, a generated file
  written from recipe lines, recipe dependencies on other registry packages,
  and `public_defines` that reach consumer compiles.
- Native platform sections in `Cast.toml` (`[platforms.windows]`,
  `[platforms.linux]`, `[platforms.macos]`), native `defines` and
  `public_defines`, and full propagation of libs, pkg-config flags, ldflags,
  public defines, subsystem, and resources from any dependency to the final
  app.
- Windows GUI app support declared by the crate: `subsystem = "gui"` for no
  console window, and `.rc` resources compiled with `windres` into the final
  executable.
- pkg-config install hints: a missing package error can carry the exact
  install command for the user.
- Prebuilt installers for Linux and Windows with SHA-256 checksum
  verification, plus bootstrap scripts that build from source without CMake.
- A cross-platform version bump script, `scripts/bump-version.py`, runnable
  with `uv run` or plain Python.
- CI on Linux and Windows running a smoke test and a full black-box
  test matrix covering every command and feature, plus a release workflow.
- Compiler selection through the manifest, `CC` / `CXX` (including prefix
  commands such as `ccache gcc`), then auto-detection; `AR` for static
  libraries. MSVC `cl.exe` is rejected with a plain message pointing at
  MinGW gcc or clang.
- Shared library linking: soname or install name, Windows import library,
  rpath to dependency artifacts, and shared libraries copied next to the
  consumer executable.
- Concurrency and crash safety: OS locks around the dependency cache and
  per-output-directory builds, atomic writes for `Cast.lock`, fingerprints,
  generated files, and manifests, and Ctrl+C handling that terminates
  parallel compilers and removes partial objects.
- Unicode and long paths on Windows through an embedded UTF-8 code page,
  long-path manifest, and compiler arguments relative to the project root.
- Unit tests for the TOML, depfile, and version parsers and Windows argument
  quoting, plus deterministic parser fuzzing in CI.

[Unreleased]: https://github.com/farhaanaliii/cast/compare/v0.1.0-beta.2...HEAD
[0.1.0-beta.2]: https://github.com/farhaanaliii/cast/releases/tag/v0.1.0-beta.2
[0.1.0-beta.1]: https://github.com/farhaanaliii/cast/releases/tag/v0.1.0-beta.1
