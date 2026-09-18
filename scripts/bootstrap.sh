#!/usr/bin/env bash
set -e

CC="${CC:-gcc}"
RELEASE=0

for arg in "$@"; do
    case "$arg" in
        --release) RELEASE=1 ;;
    esac
done

if ! command -v "$CC" &>/dev/null; then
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

if [ "$RELEASE" -eq 1 ]; then
    PROFILE_FLAGS=(
        -O2 -DNDEBUG
        -fstack-protector-strong -fstack-clash-protection
        -D_FORTIFY_SOURCE=2
        -fPIE -fvisibility=hidden -flto
        -fno-strict-aliasing
    )
    LINK_FLAGS=(-pie -Wl,-z,relro -Wl,-z,now -Wl,-z,noexecstack -flto)
    OUT=cast
else
    PROFILE_FLAGS=(
        -Og -g3 -fno-omit-frame-pointer
        -fstack-protector-all
        -D_FORTIFY_SOURCE=1 -D_GLIBCXX_DEBUG
        -fsanitize=address,undefined,leak
        -fno-sanitize-recover=all
    )
    LINK_FLAGS=(-fsanitize=address,undefined,leak)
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
