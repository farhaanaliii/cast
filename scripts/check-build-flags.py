#!/usr/bin/env python3
# /// script
# requires-python = ">=3.11"
# dependencies = []
# ///
"""Assert every Cast build route uses scripts/build-flags.txt.

CMake, bootstrap.sh, bootstrap.ps1, and tests/run-unit.sh read the
canonical file directly. The editor route, .clangd, carries a copy
of the warning and define flags, checked here. Cast.toml cannot include another file, so
this checks its copy flag for flag, with two documented exceptions:
GCC-only warning spellings are omitted (a manifest cannot condition
on the compiler) and -Werror is always on for self-hosting. Debug
link flags are omitted from Cast.toml because Cast profile flags
already reach the link step.
"""

import sys
import tomllib
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PLATFORMS = ("windows", "linux", "macos")


def read_canonical() -> dict[str, list[str]]:
    sections: dict[str, list[str]] = {}
    current = None
    for raw in (ROOT / "scripts/build-flags.txt").read_text().splitlines():
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        if line.startswith("[") and line.endswith("]"):
            current = line[1:-1]
            sections[current] = []
        elif current is not None:
            sections[current].append(line)
        else:
            raise SystemExit(f"build-flags.txt: flag outside a section: {line}")
    return sections


def main() -> int:
    canonical = read_canonical()
    errors: list[str] = []

    def expect(label: str, actual: list[str], expected: list[str]) -> None:
        if actual != expected:
            errors.append(f"{label}:\n  actual   {actual}\n  expected {expected}")

    manifest = tomllib.loads((ROOT / "Cast.toml").read_text())
    expect(
        "Cast.toml [build] flags",
        manifest["build"]["flags"],
        canonical["warn"] + canonical["defines"] + ["-Werror"],
    )
    for platform in PLATFORMS:
        section = manifest.get("platforms", {}).get(platform, {})
        expect(
            f"Cast.toml [platforms.{platform}] flags",
            section.get("flags", []),
            canonical[f"defines.{platform}"],
        )
        for profile in ("debug", "release"):
            profile_section = section.get("profile", {}).get(profile, {})
            expect(
                f"Cast.toml [platforms.{platform}.profile.{profile}] flags",
                profile_section.get("flags", []),
                canonical[f"{profile}.{platform}"],
            )
            expected_ldflags = (
                [] if profile == "debug" else canonical[f"{profile}.link.{platform}"]
            )
            expect(
                f"Cast.toml [platforms.{platform}.profile.{profile}] ldflags",
                profile_section.get("ldflags", []),
                expected_ldflags,
            )

    debug = manifest["profile"]["debug"]
    if debug["opt_level"] != 0:
        errors.append(f"Cast.toml debug opt_level {debug['opt_level']}, expected 0")
    expect("Cast.toml [profile.debug] flags", debug["flags"], canonical["debug"])
    expect("Cast.toml [profile.debug] ldflags", debug.get("ldflags", []), [])

    release = manifest["profile"]["release"]
    if release["opt_level"] != 2:
        errors.append(f"Cast.toml release opt_level {release['opt_level']}, expected 2")
    expect(
        "Cast.toml [profile.release] flags",
        release["flags"],
        [flag for flag in canonical["release"] if flag != "-O2"],
    )
    expect(
        "Cast.toml [profile.release] ldflags",
        release.get("ldflags", []),
        canonical["release.link"],
    )

    # Routes that read the canonical file must not carry a second
    # hard-coded warning or profile list that can drift.
    readers = {
        "CMakeLists.txt": "build-flags.txt",
        "scripts/bootstrap.sh": "read-build-flags.sh",
        "scripts/bootstrap.ps1": "build-flags.txt",
        "tests/run-unit.sh": "read-build-flags.sh",
    }
    hardcoded = [flag for flag in canonical["warn"] if flag not in ("-Wall",)]
    for relative, marker in readers.items():
        text = (ROOT / relative).read_text()
        if marker not in text:
            errors.append(f"{relative} does not read {marker}")
        for flag in hardcoded:
            if flag in text:
                errors.append(f"{relative} hard-codes {flag}, use build-flags.txt")

    for relative in (".github/workflows/ci.yml", ".github/workflows/release.yml"):
        text = (ROOT / relative).read_text()
        for marker in (
            "check-build-flags.py",
            "CAST_WERROR=1",
            "CAST_WERROR: \"1\"",
            "-DCAST_WERROR=ON",
            "bootstrap.sh --release",
            "bootstrap.ps1 --release",
            "build --release",
        ):
            if marker not in text:
                errors.append(f"{relative} is missing {marker!r}")

    clangd = (ROOT / ".clangd").read_text()
    clangd_flags = [
        line.strip()[2:]
        for line in clangd.splitlines()
        if line.strip().startswith("- -")
    ]
    expect(
        ".clangd CompileFlags",
        clangd_flags,
        ["-std=c17"] + canonical["defines"] + ["-Isrc"] + canonical["warn"],
    )

    if errors:
        print("build flag parity failed:", file=sys.stderr)
        for error in errors:
            print(f"- {error}", file=sys.stderr)
        return 1
    print("build flag parity ok")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
