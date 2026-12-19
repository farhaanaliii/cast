#!/usr/bin/env bash
set -e

if [ -n "${CC:-}" ]; then CC_WAS_SET=1; fi
CC="${CC:-gcc}"
RELEASE=0

for arg in "$@"; do
    case "$arg" in
        --release) RELEASE=1 ;;
        *) echo "error: unknown argument '$arg' (only --release is supported)" >&2; exit 1 ;;
    esac
done

if ! command -v "$CC" &>/dev/null; then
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

WARN_FLAGS=(
    -Wall -Wextra -Wpedantic
    -Wshadow -Wconversion -Wsign-conversion
    -Wdouble-promotion -Wformat=2 -Wformat-overflow=2 -Wformat-truncation=2
    -Wundef -Wuninitialized -Wunused
    -Wstrict-prototypes -Wmissing-prototypes -Wmissing-declarations
    -Wredundant-decls -Wnested-externs -Wold-style-definition
    -Wwrite-strings -Wcast-qual -Wcast-align
    -Wpointer-arith -Wswitch-enum
    -Wmissing-field-initializers -Wnull-dereference -Wimplicit-fallthrough
)

DEFINES=(
    -D_POSIX_C_SOURCE=200809L
    -D_XOPEN_SOURCE=700
)

# _POSIX_C_SOURCE/_XOPEN_SOURCE hide Darwin fields such as
# st_mtimespec; _DARWIN_C_SOURCE re-exposes them on macOS.
if [ "$(uname -s)" = "Darwin" ]; then
    DEFINES+=(-D_DARWIN_C_SOURCE)
fi

if [ "$RELEASE" -eq 1 ]; then
    if [ "$(uname -s)" = "Darwin" ]; then
        PROFILE_FLAGS=(
            -O2 -DNDEBUG
            -fstack-protector-strong
            -fvisibility=hidden -flto
            -fno-strict-aliasing
        )
        LINK_FLAGS=(-flto=auto)
    else
        PROFILE_FLAGS=(
            -O2 -DNDEBUG
            -fstack-protector-strong -fstack-clash-protection
            -D_FORTIFY_SOURCE=2
            -fPIE -fvisibility=hidden -flto
            -fno-strict-aliasing
        )
        LINK_FLAGS=(-pie -Wl,-z,relro -Wl,-z,now -Wl,-z,noexecstack -flto=auto)
    fi
    OUT=cast
else
    if [ "$(uname -s)" = "Darwin" ]; then
        PROFILE_FLAGS=(
            -Og -g3 -fno-omit-frame-pointer
            -fstack-protector-all
            -D_GLIBCXX_DEBUG
            -fsanitize=address,undefined
            -fno-sanitize-recover=all
        )
        LINK_FLAGS=(-fsanitize=address,undefined)
    else
        PROFILE_FLAGS=(
            -Og -g3 -fno-omit-frame-pointer
            -fstack-protector-all
            -D_FORTIFY_SOURCE=1 -D_GLIBCXX_DEBUG
            -fsanitize=address,undefined,leak
            -fno-sanitize-recover=all
        )
        LINK_FLAGS=(-fsanitize=address,undefined,leak)
    fi
    OUT=cast
fi

"$CC" src/*.c -o "$OUT" -std=c17 \
    "${WARN_FLAGS[@]}" \
    "${DEFINES[@]}" \
    "${PROFILE_FLAGS[@]}" \
    "${LINK_FLAGS[@]}"

echo ""
echo "Bootstrap binary: ./$OUT"
echo "Run 'cast build --release' to self-host."
