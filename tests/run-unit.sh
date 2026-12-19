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
mapfile -t warn_flags < <(cast_build_flags warn)
if cast_compiler_is_gnu "$CC_BIN"; then
    mapfile -t gnu_warn_flags < <(cast_build_flags warn.gnu)
    warn_flags+=("${gnu_warn_flags[@]}")
fi
if [ "${CAST_WERROR:-}" = "1" ]; then
    warn_flags+=(-Werror)
fi
mapfile -t defines < <(cast_build_flags defines)
mapfile -t platform_defines < <(cast_build_flags "defines.$PLATFORM")
mapfile -t debug_flags < <(cast_build_flags debug)
mapfile -t platform_debug_flags < <(cast_build_flags "debug.$PLATFORM")
mapfile -t debug_link_flags < <(cast_build_flags debug.link)
mapfile -t platform_debug_link_flags < <(cast_build_flags "debug.link.$PLATFORM")

flags=(-std=c17 -Isrc "${warn_flags[@]}" "${defines[@]}" "${platform_defines[@]}"
       "${debug_flags[@]}" "${platform_debug_flags[@]}"
       "${debug_link_flags[@]}" "${platform_debug_link_flags[@]}")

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
