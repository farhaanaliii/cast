#!/usr/bin/env python3
# /// script
# requires-python = ">=3.11"
# dependencies = ["clang-format==18.1.8"]
# ///
"""Format Cast C sources with the pinned clang-format.

Usage: uv run scripts/format.py [--check]
   or: python3 scripts/format.py [--check]

With uv, the inline dependency above provides the exact formatter.
Without uv, this script uses pipx, or a local clang-format only when
its version is exactly the pinned one.
"""

import shutil
import subprocess
import sys
from pathlib import Path

VERSION = "18.1.8"
ROOT = Path(__file__).resolve().parent.parent


def formatter_command() -> list[str]:
    uv = shutil.which("uv")
    if uv:
        return [uv, "run", "--with", f"clang-format=={VERSION}", "clang-format"]
    pipx = shutil.which("pipx")
    if pipx:
        return [pipx, "run", "--spec", f"clang-format=={VERSION}", "clang-format"]
    local = shutil.which("clang-format")
    if local:
        result = subprocess.run([local, "--version"], capture_output=True, text=True, check=False)
        if VERSION in result.stdout:
            return [local]
        print(f"error: clang-format {VERSION} required, found: {result.stdout.strip()}", file=sys.stderr)
        raise SystemExit(1)
    print("error: install uv or pipx, or clang-format 18.1.8", file=sys.stderr)
    raise SystemExit(1)


def main(argv: list[str]) -> int:
    if argv[1:] not in ([], ["--check"]):
        print(f"usage: {argv[0]} [--check]", file=sys.stderr)
        return 1
    files = sorted((ROOT / "src").glob("*.c")) + sorted((ROOT / "src").glob("*.h"))
    files += [ROOT / "tests" / "unit.c", ROOT / "tests" / "fuzz.c"]
    args = ["--dry-run", "--Werror"] if argv[1:] == ["--check"] else ["-i"]
    result = subprocess.run(formatter_command() + args + [str(path) for path in files], cwd=ROOT, check=False)
    return result.returncode


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
