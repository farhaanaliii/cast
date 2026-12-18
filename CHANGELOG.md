# Changelog

All notable changes to Cast are documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and Cast follows [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

Everything below landed after the version was set to `0.1.0-beta.1` and is not
in a published release yet. No release tag exists yet; the first tag will be
cut once CI passes on Linux, Windows, and macOS.

### Added

- Strict CLI: unknown flags, unknown subcommands, and extra arguments fail
  with a plain error. Every subcommand has help through `cast help <command>`
  and `cast <command> --help`.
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
- A full black-box test matrix covering every command and feature, run in CI
  on Linux, Windows, and macOS.

### Changed

- The index entry clone URL field is named `git`. The old name is rejected as
  an unknown key; there is no dual-key fallback.
- The version bump tool is now a cross-platform Python script,
  `scripts/bump-version.py`, runnable with `uv run` or plain Python.

### Fixed

- Windows depfile parsing: backslashes in dependency paths and drive-letter
  colons are handled correctly, so incremental rebuilds on Windows recompile
  exactly what changed.
- Invalid `Cast.toml` files are rejected with line numbers instead of silently
  building with defaults.
- `cast update` accepts a recipe-hash-only change and rewrites the lock,
  instead of erroring and telling the user to run `cast update`.
- An unchanged generated file keeps its modification time, so rebuilds do not
  recompile dependents for no reason.
- Dependency libraries propagate to the consumer link in the correct order.

## [0.1.0-beta.1]

The first beta version number. The version was set in the tree, but no tag or
published release exists for it yet; the installers pin this version and start
working once the first release is published.

### Added

- Cast rewritten in C17 as a single cross-platform binary: `new`, `init`,
  `build`, `run`, `test`, `check`, `clean`, `fmt`, and `info` commands, with a
  `Cast.toml` manifest, compiler auto-detection, and `cast info --json`.
- Prebuilt installers for Linux, Windows, and macOS with SHA-256 checksum
  verification, plus bootstrap scripts that build from source without CMake.
- CI on Linux, Windows, and macOS, a release workflow, and a smoke test.

[Unreleased]: https://github.com/farhaanaliii/cast/compare/main...dev
