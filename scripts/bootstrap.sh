#!/usr/bin/env bash
set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(dirname "$SCRIPT_DIR")"
# shellcheck source=scripts/read-build-flags.sh
source "$SCRIPT_DIR/read-build-flags.sh"

if [ -n "${CC:-}" ]; then CC_WAS_SET=1; fi
CC="${CC:-gcc}"
RELEASE=0

for arg in "$@"; do
    case "$arg" in
        --release) RELEASE=1 ;;
        *) echo "error: unknown argument '$arg' (only --release is supported)" >&2; exit 1 ;;
    esac
done

case "${CAST_WERROR:-}" in
    ''|0) ;;
    1) ;;
    *) echo "error: CAST_WERROR must be 0 or 1, got '$CAST_WERROR'" >&2; exit 1 ;;
esac

if ! command -v "${CC%% *}" &>/dev/null; then
    if [ -n "${CC_WAS_SET:-}" ]; then
        echo "error: CC='$CC' was set but not found on PATH" >&2
        exit 1
    fi
    if command -v clang &>/dev/null; then
        CC=clang
    else
        echo "error: no C compiler found (tried gcc, clang)" >&2
        exit 1
    fi
fi

PLATFORM="$(cast_platform_name)"
cast_warn_flags_into WARN_FLAGS "$CC"
cast_flags_into DEFINES defines "defines.$PLATFORM"
if [ "$RELEASE" -eq 1 ]; then
    cast_flags_into PROFILE_FLAGS release "release.$PLATFORM"
    cast_flags_into LINK_FLAGS release.link "release.link.$PLATFORM"
else
    cast_flags_into PROFILE_FLAGS debug "debug.$PLATFORM"
    cast_flags_into LINK_FLAGS debug.link "debug.link.$PLATFORM"
fi
OUT=cast

# Embed the build commit for `cast --version`.
CAST_BUILD_COMMIT="${CAST_BUILD_COMMIT:-}"
case "$CAST_BUILD_COMMIT" in
    *[!0-9a-fA-F]*|'')
        CAST_BUILD_COMMIT="$(git -C "$ROOT_DIR" rev-parse HEAD 2>/dev/null || echo unknown)"
        ;;
esac
case "$CAST_BUILD_COMMIT" in
    *[!0-9a-fA-F]*|'') CAST_BUILD_COMMIT=unknown ;;
esac

# CC may carry a prefix such as "ccache gcc".
read -r -a CC_CMD <<< "$CC"
"${CC_CMD[@]}" "$ROOT_DIR"/src/*.c -o "$OUT" -std=c17 \
    "${WARN_FLAGS[@]}" \
    "${DEFINES[@]}" \
    "${PROFILE_FLAGS[@]}" \
    "-DCAST_BUILD_COMMIT=\"$CAST_BUILD_COMMIT\"" \
    "${LINK_FLAGS[@]}"

echo ""
echo "Bootstrap binary: ./$OUT"
echo "Run 'cast build --release' to self-host."
