#!/bin/sh
set -eu

repo="${CAST_REPO:-farhaanaliii/cast}"
version="${CAST_VERSION:-v0.1.0-beta.3}"
install_dir="${CAST_INSTALL_DIR:-$HOME/.local/bin}"

os="$(uname -s)"
arch="$(uname -m)"

case "$os/$arch" in
    Linux/x86_64|Linux/amd64) target="x86_64-unknown-linux-gnu" ;;
    Darwin/*)
        echo "error: no prebuilt cast for macOS, build from source instead: https://github.com/farhaanaliii/cast#build-from-source" >&2
        exit 1
        ;;
    *)
        echo "error: no prebuilt cast for $os/$arch yet, build from source instead" >&2
        exit 1
        ;;
esac

asset="cast-$target.tar.gz"

if [ -n "${CAST_DOWNLOAD_BASE:-}" ]; then
    base="$CAST_DOWNLOAD_BASE"
elif [ "$version" = "latest" ]; then
    base="https://github.com/$repo/releases/latest/download"
else
    base="https://github.com/$repo/releases/download/$version"
fi

tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT

echo "Downloading $asset from $base"
curl -LsSf "$base/$asset" -o "$tmp/$asset"
curl -LsSf "$base/SHA256SUMS.txt" -o "$tmp/SHA256SUMS.txt"

expected="$(grep " $asset\$" "$tmp/SHA256SUMS.txt" | awk '{print $1}')"
if [ -z "$expected" ]; then
    echo "error: $asset not found in SHA256SUMS.txt" >&2
    exit 1
fi

if command -v sha256sum >/dev/null 2>&1; then
    actual="$(sha256sum "$tmp/$asset" | awk '{print $1}')"
elif command -v shasum >/dev/null 2>&1; then
    actual="$(shasum -a 256 "$tmp/$asset" | awk '{print $1}')"
else
    echo "error: sha256sum or shasum is required to verify the download" >&2
    exit 1
fi

if [ "$actual" != "$expected" ]; then
    echo "error: checksum mismatch for $asset" >&2
    exit 1
fi

tar -xzf "$tmp/$asset" -C "$tmp"
mkdir -p "$install_dir"
install -m 755 "$tmp/cast" "$install_dir/cast"

echo "Installed cast to $install_dir/cast"
"$install_dir/cast" --version

case ":$PATH:" in
    *":$install_dir:"*) ;;
    *) echo "Add $install_dir to your PATH to run cast from anywhere." ;;
esac
