#!/bin/sh
set -eu

if [ $# -ne 1 ]; then
    echo "usage: $0 <version>  e.g. 0.1.0-beta.1 or 0.1.0" >&2
    exit 1
fi

version="$1"

case "$version" in
    [0-9]*.[0-9]*.[0-9]*|[0-9]*.[0-9]*.[0-9]*-beta.[0-9]*|[0-9]*.[0-9]*.[0-9]*-alpha.[0-9]*|[0-9]*.[0-9]*.[0-9]*-rc.[0-9]*) ;;
    *)
        echo "error: version must look like 0.1.0 or 0.1.0-beta.1" >&2
        exit 1
        ;;
esac

base="${version%%-*}"
root="$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)"
cd "$root"

python3 - "$version" "$base" <<'PY'
import pathlib
import re
import sys

version, base = sys.argv[1], sys.argv[2]

def sub(path, pattern, repl):
    p = pathlib.Path(path)
    text = p.read_text()

    if r"\g<" in repl:
        new, count = re.subn(pattern, repl, text)
    else:
        new, count = re.subn(pattern, lambda m: repl, text)

    if count == 0:
        raise SystemExit(f"error: no version match in {path}")

    p.write_text(new)

# CMake project VERSION only accepts numeric components, so it keeps the base.
sub("CMakeLists.txt", r"project\(cast VERSION [0-9.]+", f"project(cast VERSION {base}")
sub("Cast.toml", r'version = "[^"]+"', f'version = "{version}"')
sub("src/main.c", r'printf\("cast [^"]+\\n"\)', 'printf("cast ' + version + r'\n")')
# src/manifest.c defaults are templates for new user projects, not cast itself.
# Installers pin the exact tag for prereleases, because GitHub
# releases/latest skips prereleases, and use latest from the first stable.
stage = version.split("-", 1)[1].split(".")[0] if "-" in version else None
installer_version = f"v{version}" if stage else "latest"
sub("install.sh", r'version="\$\{CAST_VERSION:-[^}]+\}"', f'version="${{CAST_VERSION:-{installer_version}}}"')
sub("install.ps1", r'(\$Version = if \(\$env:CAST_VERSION\) \{ \$env:CAST_VERSION \} else \{ )"[^"]+"( \})', r'\g<1>"' + installer_version + r'"\g<2>')
sub("README.md", r"CAST_VERSION=v[0-9][^`,]*", f"CAST_VERSION=v{version}")
sentence = f"Cast is currently {stage} (`{version}`), not stable yet." if stage else f"Cast is currently stable (`{version}`)."
sub("README.md", r"Cast is currently \w+ \(`[^`]+`\)(?:, not stable yet)?\.", sentence)
download = "The installers download that pinned GitHub prerelease build" if stage else "The installers download the latest stable GitHub release build"
sub("README.md", r"The installers download (?:that pinned GitHub prerelease|the latest stable GitHub release) build", download)
PY

echo "cast version set to $version (CMake base $base)"
echo "next: review diff, commit, tag v$version when ready to release"
