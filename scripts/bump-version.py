#!/usr/bin/env python3
# /// script
# requires-python = ">=3.11"
# dependencies = []
# ///
"""Set the Cast version in every hardcoded spot.

Usage: uv run scripts/bump-version.py <version>
   or: python scripts/bump-version.py <version>
"""

import re
import sys
from pathlib import Path

VERSION_RE = re.compile(r"\d+\.\d+\.\d+(?:-(?:alpha|beta|rc)\.\d+)?")


def sub(texts: dict[Path, str], path: Path, pattern: str, repl: str) -> None:
    if r"\g<" in repl:
        new, count = re.subn(pattern, repl, texts[path])
    else:
        new, count = re.subn(pattern, lambda m: repl, texts[path], flags=re.M)
    if count == 0:
        raise SystemExit(f"error: no version match in {path.name}")
    texts[path] = new


def main(argv: list[str]) -> int:
    if len(argv) != 2:
        print(f"usage: {argv[0]} <version>  e.g. 0.1.0-beta.1 or 0.1.0", file=sys.stderr)
        return 1

    version = argv[1]
    if not VERSION_RE.fullmatch(version):
        print("error: version must look like 0.1.0 or 0.1.0-beta.1", file=sys.stderr)
        return 1

    base = version.split("-", 1)[0]
    stage: str | None = version.split("-", 1)[1].split(".")[0] if "-" in version else None
    root = Path(__file__).resolve().parent.parent

    cmake = root / "CMakeLists.txt"
    manifest = root / "Cast.toml"
    version_h = root / "src" / "version.h"
    install_sh = root / "install.sh"
    install_ps1 = root / "install.ps1"
    readme = root / "README.md"
    matrix_basic = root / "tests" / "matrix" / "basic.sh"
    bug_template = root / ".github" / "ISSUE_TEMPLATE" / "bug_report.yml"
    texts = {path: path.read_text() for path in (cmake, manifest, version_h, install_sh, install_ps1, readme, matrix_basic, bug_template)}

    # CMake project VERSION only accepts numeric components, so it keeps the base.
    sub(texts, cmake, r"project\(cast VERSION [0-9.]+", f"project(cast VERSION {base}")
    sub(texts, manifest, r'version = "[^"]+"', f'version = "{version}"')
    sub(texts, version_h, r'#define CAST_VERSION "[^"]+"', f'#define CAST_VERSION "{version}"')
    # src/manifest.c defaults are templates for new user projects, not cast itself.
    # Installers pin the exact tag for prereleases, because GitHub
    # releases/latest skips prereleases, and use latest from the first stable.
    installer_version = f"v{version}" if stage else "latest"
    sub(texts, install_sh, r'version="\$\{CAST_VERSION:-[^}]+\}"', f'version="${{CAST_VERSION:-{installer_version}}}"')
    sub(texts, install_ps1, r'(\$Version = if \(\$env:CAST_VERSION\) \{ \$env:CAST_VERSION \} else \{ )"[^"]+"( \})', r'\g<1>"' + installer_version + r'"\g<2>')
    sub(texts, readme, r"CAST_VERSION=v[0-9][^`,]*", f"CAST_VERSION=v{version}")
    sub(texts, readme, r"^cast \d+\.\d+\.\d+(?:-\w+\.\d+)?$", f"cast {version}")
    sub(texts, matrix_basic, r'check_out "version output" "cast [^"]+"', f'check_out "version output" "cast {version}"')
    sub(texts, matrix_basic, r"grep -qE '\^cast [^']+'", "grep -qE '^cast " + version.replace(".", r"\.") + "$'")
    sub(texts, bug_template, r'placeholder: "cast [^"]+"', f'placeholder: "cast {version}"')
    sentence = f"Cast is currently {stage} (`{version}`), not stable yet." if stage else f"Cast is currently stable (`{version}`)."
    sub(texts, readme, r"Cast is currently \w+ \(`[^`]+`\)(?:, not stable yet)?\.", sentence)
    download = "The installers download that pinned GitHub prerelease build" if stage else "The installers download the latest stable GitHub release build"
    sub(texts, readme, r"The installers download (?:that pinned GitHub prerelease|the latest stable GitHub release) build", download)

    for path, text in texts.items():
        path.write_text(text)

    print(f"cast version set to {version} (CMake base {base})")
    print(f"next: review diff, commit, tag v{version} when ready to release")
    print("note: the self-update matrix fixture fakes the next release; check tests/matrix/self.sh still fits")
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
