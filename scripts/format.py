#!/usr/bin/env python3
# /// script
# requires-python = ">=3.11"
# dependencies = ["clang-format==18.1.8"]
# ///
"""Format Cast C sources with the pinned clang-format.

Usage: uv run scripts/format.py [--check] [--] [files...]
   or: python3 scripts/format.py [--check] [--] [files...]

With no files, formats every C source under src/ plus the C tests.
The pre-commit hook passes only the staged C files.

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


def default_files() -> list[Path]:
    files = sorted((ROOT / "src").glob("*.c")) + sorted((ROOT / "src").glob("*.h"))
    files += [ROOT / "tests" / "unit.c", ROOT / "tests" / "fuzz.c"]
    return files


def main(argv: list[str]) -> int:
    args = argv[1:]
    check = False
    if args[:1] == ["--check"]:
        check = True
        args = args[1:]
    if args[:1] == ["--"]:
        args = args[1:]
    if any(arg.startswith("-") for arg in args):
        print(f"usage: {argv[0]} [--check] [--] [files...]", file=sys.stderr)
        return 1
    if args:
        files = []
        for name in args:
            path = Path(name)
            if not path.is_absolute():
                path = Path.cwd() / path
            if path.suffix not in (".c", ".h") or not path.is_file():
                print(f"error: not a C source file: {name}", file=sys.stderr)
                return 1
            if path not in files:
                files.append(path)
    else:
        files = default_files()
    mode = ["--dry-run", "--Werror"] if check else ["-i"]
    result = subprocess.run(formatter_command() + mode + [str(path) for path in files], cwd=ROOT, check=False)
    return result.returncode


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
