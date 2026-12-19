#!/usr/bin/env bash
# Unit tests plus deterministic fuzz replay for the parsers.
# Usage: bash tests/run-unit.sh [fuzz-iterations]
set -euo pipefail
cd "$(dirname "$0")/.."

CC_BIN="${CC:-gcc}"
if ! command -v "$CC_BIN" >/dev/null 2>&1; then
    CC_BIN=clang
fi

sources=()
for f in src/*.c; do
    if [ "$f" != "src/main.c" ]; then
        sources+=("$f")
    fi
done

flags=(-std=c17 -Wall -Wextra -Wpedantic -Isrc
       -D_POSIX_C_SOURCE=200809L -D_XOPEN_SOURCE=700)
case "$(uname -s)" in
    Linux)
        flags+=(-fsanitize=address,undefined,leak -fno-sanitize-recover=all -g)
        ;;
    Darwin)
        flags+=(-D_DARWIN_C_SOURCE -fsanitize=address,undefined -fno-sanitize-recover=all -g)
        ;;
    *)
        flags+=(-D__USE_MINGW_ANSI_STDIO=1 -g)
        ;;
esac

out_dir="$(mktemp -d)"
trap 'rm -rf "$out_dir"' EXIT
exe_suffix=""
case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*) exe_suffix=".exe" ;;
esac

"$CC_BIN" "${flags[@]}" "${sources[@]}" tests/unit.c -o "$out_dir/cast-unit$exe_suffix"
"$out_dir/cast-unit$exe_suffix"

"$CC_BIN" "${flags[@]}" "${sources[@]}" tests/fuzz.c -o "$out_dir/cast-fuzz$exe_suffix"
"$out_dir/cast-fuzz$exe_suffix" "${1:-200000}"
