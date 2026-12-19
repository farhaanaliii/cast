#!/usr/bin/env bash
# Unit tests plus deterministic fuzz replay for the parsers.
# Usage: bash tests/run-unit.sh [fuzz-iterations]
set -euo pipefail
cd "$(dirname "$0")/.."
# shellcheck source=scripts/read-build-flags.sh
source scripts/read-build-flags.sh

CC_BIN="${CC:-gcc}"
if ! command -v "${CC_BIN%% *}" >/dev/null 2>&1; then
    CC_BIN=clang
fi

case "${CAST_WERROR:-}" in
    ''|0|1) ;;
    *) echo "error: CAST_WERROR must be 0 or 1, got '$CAST_WERROR'" >&2; exit 1 ;;
esac

sources=()
for f in src/*.c; do
    if [ "$f" != "src/main.c" ]; then
        sources+=("$f")
    fi
done

PLATFORM="$(cast_platform_name)"
cast_warn_flags_into warn_flags "$CC_BIN"
cast_flags_into defines defines "defines.$PLATFORM"
cast_flags_into debug_flags debug "debug.$PLATFORM"
cast_flags_into debug_link_flags debug.link "debug.link.$PLATFORM"

flags=(-std=c17 -Isrc "${warn_flags[@]}" "${defines[@]}"
       "${debug_flags[@]}" "${debug_link_flags[@]}")

out_dir="$(mktemp -d)"
trap 'rm -rf "$out_dir"' EXIT
exe_suffix=""
case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*) exe_suffix=".exe" ;;
esac

read -r -a CC_CMD <<< "$CC_BIN"
"${CC_CMD[@]}" "${flags[@]}" "${sources[@]}" tests/unit.c -o "$out_dir/cast-unit$exe_suffix"
"$out_dir/cast-unit$exe_suffix"

"${CC_CMD[@]}" "${flags[@]}" "${sources[@]}" tests/fuzz.c -o "$out_dir/cast-fuzz$exe_suffix"
"$out_dir/cast-fuzz$exe_suffix" "${1:-200000}"
