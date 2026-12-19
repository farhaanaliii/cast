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
mapfile -t WARN_FLAGS < <(cast_build_flags warn)
if cast_compiler_is_gnu "$CC"; then
    mapfile -t GNU_WARN_FLAGS < <(cast_build_flags warn.gnu)
    WARN_FLAGS+=("${GNU_WARN_FLAGS[@]}")
fi
if [ "${CAST_WERROR:-}" = "1" ]; then
    WARN_FLAGS+=(-Werror)
fi
mapfile -t DEFINES < <(cast_build_flags defines)
mapfile -t PLATFORM_DEFINES < <(cast_build_flags "defines.$PLATFORM")
DEFINES+=("${PLATFORM_DEFINES[@]}")

if [ "$RELEASE" -eq 1 ]; then
    mapfile -t PROFILE_FLAGS < <(cast_build_flags release)
    mapfile -t PLATFORM_PROFILE_FLAGS < <(cast_build_flags "release.$PLATFORM")
    mapfile -t LINK_FLAGS < <(cast_build_flags release.link)
    mapfile -t PLATFORM_LINK_FLAGS < <(cast_build_flags "release.link.$PLATFORM")
else
    mapfile -t PROFILE_FLAGS < <(cast_build_flags debug)
    mapfile -t PLATFORM_PROFILE_FLAGS < <(cast_build_flags "debug.$PLATFORM")
    mapfile -t LINK_FLAGS < <(cast_build_flags debug.link)
    mapfile -t PLATFORM_LINK_FLAGS < <(cast_build_flags "debug.link.$PLATFORM")
fi
PROFILE_FLAGS+=("${PLATFORM_PROFILE_FLAGS[@]}")
LINK_FLAGS+=("${PLATFORM_LINK_FLAGS[@]}")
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
