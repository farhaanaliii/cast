# Contributing to Cast

Thanks for helping make Cast better. Issues and pull requests are welcome on
[GitHub](https://github.com/farhaanaliii/cast).

## Building

You need a C17 toolchain (`gcc` or `clang`). With CMake 3.16+:

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

Once you have a `cast` binary, Cast builds itself with `cast build --release`.

Enable the repo hooks once per clone, so staged C files are formatted
automatically at commit time:

```bash
git config core.hooksPath .githooks
```

Build flags have one source of truth: `scripts/build-flags.txt`. CMake and
the unit test runner read it directly. `Cast.toml`
carries a copy because a manifest cannot include another file; run
`python3 scripts/check-build-flags.py` after changing either one. CI builds
both routes with warnings as errors, and Cast self-host builds always use
`-Werror`.

## Testing

The test suite is black-box shell and uses no network. Run both scripts against
your built binary before opening a pull request:

```bash
python3 scripts/check-build-flags.py
CAST_WERROR=1 bash tests/run-unit.sh
bash tests/smoke.sh ./build/cast
bash tests/matrix.sh ./build/cast
```

The matrix covers every command and feature, including error paths. It is
split by area under `tests/matrix/` behind one runner, with shared check and
fixture helpers in `tests/matrix/harness.sh`; add new checks to the matching
area and reuse the helpers instead of copying fixture boilerplate. Tools that
are absent, such as `clang-format`, report explicit skips with a count. A change
that adds or alters behaviour needs a matrix check that proves it; a bug fix
needs a check that fails without the fix.

## Code style

- C17, four-space indentation, braces on the same line. The pinned
  `clang-format` 18.1.8 with the repo `.clang-format` is the style authority
  for `src/` and the C tests. Formatting is automatic: the pre-commit hook
  formats staged C files and restages them, CI checks pull requests, and a
  push to `main` that is unformatted gets a `style: auto-format C sources
  [skip ci]` commit pushed back. `uv run scripts/format.py` still formats
  the whole tree on demand. A staged C file with unstaged changes on top
  stops the hook plainly, so unstaged work is never swept into a commit.
- Self-documenting code, comments only where the logic is not obvious.
- Strict contracts: invalid input fails plainly with a useful error. No silent
  defaults, no fallback chains, no swallowing errors into empty values.
- No build scripts for dependencies, and no new runtime dependencies without
  discussion first.

## Commits and pull requests

- Small, focused commits. One change per commit.
- Subject line plus a body that explains why, for example
  `fix(build): parse Windows depfile paths`.
- Linear history: rebase on the latest `main`, no merge commits.
- Open the pull request against `main` and describe what changed, why, and how
  you tested it, with exact test counts.
- CI runs on Linux and Windows for code changes. Docs-only changes do
  not run the test matrix.
- Do not bump the version or add tags in a pull request. Releases are cut by
  the maintainer with `scripts/bump-version.py`.

## Reporting bugs

Use the bug report form and include your Cast version (`cast --version`), your
operating system, the exact command, the full error output, and a minimal
`Cast.toml` that reproduces the problem. For security issues, see
[SECURITY.md](SECURITY.md) instead of opening a public issue.

By contributing, you agree that your contributions are licensed under the
[MIT License](LICENSE).
