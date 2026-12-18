#!/usr/bin/env bash
set -u

cast_bin="${1:?usage: matrix.sh <path-to-cast>}"
cast_bin="$(cd "$(dirname "$cast_bin")" && pwd)/$(basename "$cast_bin")"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
log="$work/last.log"

passed=0
failed=0
skipped=0

pass() {
    passed=$((passed + 1))
    echo "ok - $1"
}

fail() {
    failed=$((failed + 1))
    echo "FAIL - $1"
    if [ -s "$log" ]; then
        sed 's/^/    /' "$log"
    fi
}

skip() {
    skipped=$((skipped + 1))
    echo "skip - $1 ($2)"
}

check() {
    name="$1"
    shift
    if "$@" >"$log" 2>&1; then
        pass "$name"
    else
        fail "$name"
    fi
}

check_fails() {
    name="$1"
    shift
    if "$@" >"$log" 2>&1; then
        fail "$name (expected failure, got success)"
    else
        pass "$name"
    fi
}

check_output_contains() {
    name="$1"
    pattern="$2"
    shift 2
    if "$@" >"$log" 2>&1 && grep -q "$pattern" "$log"; then
        pass "$name"
    else
        fail "$name"
    fi
}

case "$(uname -s)" in
    Darwin)
        static_lib_name() { echo "lib$1.a"; }
        dylib_name() { echo "lib$1.dylib"; }
        exe_name() { echo "$1"; }
        ;;
    MINGW*|MSYS*|CYGWIN*)
        static_lib_name() { echo "$1.lib"; }
        dylib_name() { echo "$1.dll"; }
        exe_name() { echo "$1.exe"; }
        ;;
    *)
        static_lib_name() { echo "lib$1.a"; }
        dylib_name() { echo "lib$1.so"; }
        exe_name() { echo "$1"; }
        ;;
esac

cd "$work"

# C binary
check "new C project" "$cast_bin" new chello --c
check_output_contains "run C project" "Hello, World!" sh -c "cd '$work/chello' && '$cast_bin' run"
check "release build" sh -c "cd '$work/chello' && '$cast_bin' build --release"
if [ -f "$work/chello/target/release/$(exe_name chello)" ]; then
    pass "release artifact exists"
else
    fail "release artifact exists"
fi

# C++ binary
check "new C++ project" "$cast_bin" new cpphello --cpp
check_output_contains "run C++ project" "Hello, World!" sh -c "cd '$work/cpphello' && '$cast_bin' run"

# init
mkdir -p "$work/inited"
check "init project" sh -c "cd '$work/inited' && '$cast_bin' init --c"
check_output_contains "run inited project" "Hello, World!" sh -c "cd '$work/inited' && '$cast_bin' run"

# Libraries
check "new static library" "$cast_bin" new statlib --c --lib
check "build static library" sh -c "cd '$work/statlib' && '$cast_bin' build"
if [ -f "$work/statlib/target/debug/$(static_lib_name statlib)" ]; then
    pass "static library artifact exists"
else
    fail "static library artifact exists"
fi

check "new dynamic library" "$cast_bin" new dynlib --c --dylib
check "build dynamic library" sh -c "cd '$work/dynlib' && '$cast_bin' build"
if [ -f "$work/dynlib/target/debug/$(dylib_name dynlib)" ]; then
    pass "dynamic library artifact exists"
else
    fail "dynamic library artifact exists"
fi

# Test command
mkdir -p "$work/chello/tests"
printf 'int main(void) { return 0; }\n' > "$work/chello/tests/t1.c"
printf 'int main(void) { return 0; }\n' > "$work/chello/tests/t2.c"
check_output_contains "test command passes" "2 passed; 0 failed" sh -c "cd '$work/chello' && '$cast_bin' test -j2"
printf 'int main(void) { return 1; }\n' > "$work/chello/tests/t2.c"
check_fails "test command reports failure" sh -c "cd '$work/chello' && '$cast_bin' test"
printf 'int main(void) { return 0; }\n' > "$work/chello/tests/t2.c"

# Check command
check "check passes" sh -c "cd '$work/chello' && '$cast_bin' check -j2"
printf 'int broken( {\n' > "$work/chello/src/broken.c"
check_fails "check fails on broken code" sh -c "cd '$work/chello' && '$cast_bin' check"
rm "$work/chello/src/broken.c"

# Format
if command -v clang-format >/dev/null 2>&1; then
    check "fmt formats" sh -c "cd '$work/chello' && '$cast_bin' fmt"
    check "fmt --check passes after fmt" sh -c "cd '$work/chello' && '$cast_bin' fmt --check"
else
    skip "fmt formats" "clang-format not found"
    skip "fmt --check passes after fmt" "clang-format not found"
    check_fails "fmt fails plain without clang-format" sh -c "cd '$work/chello' && '$cast_bin' fmt --check"
fi

# Clean
check "clean removes target" sh -c "cd '$work/chello' && '$cast_bin' clean"
if [ ! -d "$work/chello/target" ]; then
    pass "target directory removed"
else
    fail "target directory removed"
fi
check "clean again is ok" sh -c "cd '$work/chello' && '$cast_bin' clean"

# Info
check_output_contains "info --json package" '"package_name": "chello"' sh -c "cd '$work/chello' && '$cast_bin' info --json"
check_output_contains "info --json dependencies key" '"dependencies"' sh -c "cd '$work/chello' && '$cast_bin' info --json"
check_output_contains "info --json pkg_config key" '"pkg_config"' sh -c "cd '$work/chello' && '$cast_bin' info --json"

# Incremental builds
"$cast_bin" new incr --c >"$log" 2>&1
printf '#pragma once\n#define VALUE 1\n' > "$work/incr/include/a.h"
printf '#include <stdio.h>\n#include "a.h"\nint main(void) { printf("%%d\\n", VALUE); return 0; }\n' > "$work/incr/src/main.c"
printf 'int other(void) { return 2; }\n' > "$work/incr/src/other.c"
check "incremental first build" sh -c "cd '$work/incr' && '$cast_bin' build -j2"
(cd "$work/incr" && "$cast_bin" build -v) >"$log" 2>&1
count="$(grep -c ' -c ' "$log" || true)"
if [ "$count" = "0" ]; then
    pass "incremental no-op compiles nothing"
else
    fail "incremental no-op compiles nothing (compiled $count)"
fi
sleep 1
touch "$work/incr/include/a.h"
(cd "$work/incr" && "$cast_bin" build -v) >"$log" 2>&1
count="$(grep -c ' -c ' "$log" || true)"
if [ "$count" = "1" ] && grep -q 'main\.c' "$log"; then
    pass "header touch recompiles only dependents"
else
    fail "header touch recompiles only dependents (compiled $count)"
fi
sed -i.bak 's/"-Wall"/"-Wall", "-DCAST_MATRIX=1"/' "$work/incr/Cast.toml" && rm -f "$work/incr/Cast.toml.bak"
(cd "$work/incr" && "$cast_bin" build -v) >"$log" 2>&1
count="$(grep -c ' -c ' "$log" || true)"
if [ "$count" = "2" ]; then
    pass "flag change recompiles all sources"
else
    fail "flag change recompiles all sources (compiled $count)"
fi
printf 'C:\\proj\\target\\debug\\deps\\main.c.o: src/main.c include\\a.h\ninclude\\a.h:\n' > "$work/incr/target/debug/deps/main.c.o.d"
printf 'C:\\proj\\target\\debug\\deps\\other.c.o: src/other.c\n' > "$work/incr/target/debug/deps/other.c.o.d"
printf '#pragma once\n#define VALUE 1\n' > "$work/incr/include\\a.h"
touch "$work/incr/target/debug/deps/main.c.o" "$work/incr/target/debug/deps/other.c.o"
(cd "$work/incr" && "$cast_bin" build -v) >"$log" 2>&1
count="$(grep -c ' -c ' "$log" || true)"
if [ "$count" = "0" ]; then
    pass "windows depfile target parses"
else
    fail "windows depfile target parses (compiled $count)"
fi
sleep 1
check_output_contains "verbose shows compiler command" "Running" sh -c "cd '$work/incr' && touch src/main.c && '$cast_bin' build -v"

# Strict CLI
check_fails "unknown flag rejected" sh -c "cd '$work/incr' && '$cast_bin' build --bogus-flag"
check_fails "unknown subcommand rejected" "$cast_bin" frobnicate
check_fails "extra positional rejected" "$cast_bin" new one two
check_fails "unknown global flag rejected" "$cast_bin" --bogus
check_output_contains "help build" "Usage: cast build" "$cast_bin" help build
check_output_contains "build --help" "Usage: cast build" "$cast_bin" build --help
check_fails "help unknown rejected" "$cast_bin" help frobnicate
check_fails "conflicting scaffold flags rejected" "$cast_bin" new conflict --c --cpp

# Jobs
for i in 1 2 3 4 5 6 7 8; do
    printf 'int f%s(void) { return %s; }\n' "$i" "$i" > "$work/incr/src/f$i.c"
done
check "parallel build -j4" sh -c "cd '$work/incr' && '$cast_bin' clean >/dev/null && '$cast_bin' build -j4"
check "sequential build -j1" sh -c "cd '$work/incr' && '$cast_bin' clean >/dev/null && '$cast_bin' build -j1"
check_fails "jobs zero rejected" sh -c "cd '$work/incr' && '$cast_bin' build -j0"
check_fails "jobs non-numeric rejected" sh -c "cd '$work/incr' && '$cast_bin' build --jobs=abc"

# Run arguments
"$cast_bin" new argapp --c >"$log" 2>&1
printf '#include <stdio.h>\nint main(int argc, char **argv) { printf("arg=%%s\\n", argc > 1 ? argv[1] : "none"); return 0; }\n' > "$work/argapp/src/main.c"
check_output_contains "run passes arguments after --" "arg=hello" sh -c "cd '$work/argapp' && '$cast_bin' run -- hello"

# Local path dependencies, transitive
"$cast_bin" new base --c --lib >"$log" 2>&1
"$cast_bin" new mid --c --lib >"$log" 2>&1
"$cast_bin" new depapp --c >"$log" 2>&1
printf '#ifndef BASE_H\n#define BASE_H\nint base_value(void);\n#endif\n' > "$work/base/include/base.h"
printf '#include "base.h"\nint base_value(void) { return 20; }\n' > "$work/base/src/lib.c"
printf '#ifndef MID_H\n#define MID_H\nint mid_value(void);\n#endif\n' > "$work/mid/include/mid.h"
printf '#include "mid.h"\n#include "base.h"\nint mid_value(void) { return base_value() + 22; }\n' > "$work/mid/src/lib.c"
printf '\n[dependencies]\nbase = "../base"\n' >> "$work/mid/Cast.toml"
printf '#include <stdio.h>\n#include "mid.h"\nint main(void) { printf("value=%%d\\n", mid_value()); return 0; }\n' > "$work/depapp/src/main.c"
printf '\n[dependencies]\nmid = "../mid"\n' >> "$work/depapp/Cast.toml"
check_output_contains "transitive path dependency runs" "value=42" sh -c "cd '$work/depapp' && '$cast_bin' run"
check "check with path dependency" sh -c "cd '$work/depapp' && '$cast_bin' check"

printf '\n[dependencies]\ndepapp = "../depapp"\n' >> "$work/base/Cast.toml"
check_fails "dependency cycle rejected" sh -c "cd '$work/depapp' && '$cast_bin' build"

"$cast_bin" new missingdep --c >"$log" 2>&1
printf '\n[dependencies]\nnope = "../nope"\n' >> "$work/missingdep/Cast.toml"
check_fails "missing dependency rejected" sh -c "cd '$work/missingdep' && '$cast_bin' build"

# System library
"$cast_bin" new syslib --c >"$log" 2>&1
printf '#include <stdio.h>\n#include <math.h>\nint main(void) { printf("sqrt=%%.0f\\n", sqrt(16.0)); return 0; }\n' > "$work/syslib/src/main.c"
sed -i.bak 's/^libs = \[\]/libs = ["m"]/' "$work/syslib/Cast.toml" && rm -f "$work/syslib/Cast.toml.bak"
check_output_contains "system library links" "sqrt=4" sh -c "cd '$work/syslib' && '$cast_bin' run"

# pkg-config
if command -v pkg-config >/dev/null 2>&1 && pkg-config --modversion zlib >/dev/null 2>&1; then
    "$cast_bin" new pkgapp --c >"$log" 2>&1
    printf '#include <stdio.h>\n#include <zlib.h>\nint main(void) { printf("zlib=%%s\\n", zlibVersion()); return 0; }\n' > "$work/pkgapp/src/main.c"
    sed -i.bak 's/^pkg_config = \[\]/pkg_config = ["zlib"]/' "$work/pkgapp/Cast.toml" && rm -f "$work/pkgapp/Cast.toml.bak"
    check_output_contains "pkg-config package links" "zlib=" sh -c "cd '$work/pkgapp' && '$cast_bin' run"
else
    skip "pkg-config package links" "pkg-config or zlib not found"
fi

"$cast_bin" new pkgmissing --c >"$log" 2>&1
sed -i.bak 's/^pkg_config = \[\]/pkg_config = ["no-such-pkg-xyz"]/' "$work/pkgmissing/Cast.toml" && rm -f "$work/pkgmissing/Cast.toml.bak"
check_fails "missing pkg-config package rejected" sh -c "cd '$work/pkgmissing' && '$cast_bin' build"

# Strict manifest validation
"$cast_bin" new strictapp --c >"$log" 2>&1
printf '[package]\nname = "strictapp"\nversion = "0.1.0"\nlang = "c"\nedition = "c17"\ntarget_type = "bin"\n' > "$work/strictapp/Cast.toml"
check "minimal manifest builds" sh -c "cd '$work/strictapp' && '$cast_bin' build"
printf '[package\nname = \n' > "$work/strictapp/Cast.toml"
check_fails "malformed manifest rejected" sh -c "cd '$work/strictapp' && '$cast_bin' build"
printf '[package]\nname = 42\nversion = "0.1.0"\nlang = "c"\nedition = "c17"\ntarget_type = "bin"\n' > "$work/strictapp/Cast.toml"
check_fails "wrong manifest value type rejected" sh -c "cd '$work/strictapp' && '$cast_bin' build"
printf '[package]\nname = "strictapp"\nversion = "0.1.0"\nlang = "c"\nedition = "c17"\ntarget_type = "bin"\nnme = "strictapp"\n' > "$work/strictapp/Cast.toml"
check_fails "unknown manifest key rejected" sh -c "cd '$work/strictapp' && '$cast_bin' build"
printf '[package]\nname = "strictapp"\nversion = "0.1.0"\nlang = "c"\nedition = "c17"\ntarget_type = "bin"\n[packge]\nname = "strictapp"\n' > "$work/strictapp/Cast.toml"
check_fails "unknown manifest section rejected" sh -c "cd '$work/strictapp' && '$cast_bin' build"
printf '[package]\nversion = "0.1.0"\nlang = "c"\nedition = "c17"\ntarget_type = "bin"\n' > "$work/strictapp/Cast.toml"
check_fails "missing required manifest field rejected" sh -c "cd '$work/strictapp' && '$cast_bin' build"
printf '[package]\nname = "strictapp"\nversion = "0.1.0"\nlang = "rust"\nedition = "c17"\ntarget_type = "bin"\n' > "$work/strictapp/Cast.toml"
check_fails "invalid manifest lang rejected" sh -c "cd '$work/strictapp' && '$cast_bin' build"
printf '[package]\nname = "strictapp"\nversion = "0.1.0"\nlang = "c"\nedition = "c17"\ntarget_type = "executable"\n' > "$work/strictapp/Cast.toml"
check_fails "invalid manifest target_type rejected" sh -c "cd '$work/strictapp' && '$cast_bin' build"
printf '[package]\nname = "strictapp"\nname = "other"\nversion = "0.1.0"\nlang = "c"\nedition = "c17"\ntarget_type = "bin"\n' > "$work/strictapp/Cast.toml"
check_fails "duplicate manifest key rejected" sh -c "cd '$work/strictapp' && '$cast_bin' build"

# Source selection
"$cast_bin" new selapp --c >"$log" 2>&1
printf '#include <stdio.h>\nint main(void) { printf("sel=ok\\n"); return 0; }\n' > "$work/selapp/src/main.c"
printf 'this is not C at all ;;;\n' > "$work/selapp/src/skip.c"
sel_manifest() {
    printf '[package]\nname = "selapp"\nversion = "0.1.0"\nlang = "c"\nedition = "c17"\ntarget_type = "bin"\n[build]\n%s\n' "$1" > "$work/selapp/Cast.toml"
}
sel_manifest 'sources = ["src/main.c"]'
check_output_contains "sources exact list ignores unlisted broken file" "sel=ok" sh -c "cd '$work/selapp' && '$cast_bin' run"
sel_manifest 'exclude = ["src/skip.c"]'
check "exclude exact file drops it" sh -c "cd '$work/selapp' && '$cast_bin' build"
mkdir -p "$work/selapp/src/gen"
printf 'also not C ;;;\n' > "$work/selapp/src/gen/bad.c"
sel_manifest 'exclude = ["src/skip.c", "src/gen"]'
check "exclude directory prefix drops subtree" sh -c "cd '$work/selapp' && '$cast_bin' build"
sel_manifest 'sources = ["src/main.c"]
exclude = ["src/skip.c"]'
check_fails "sources plus exclude rejected" sh -c "cd '$work/selapp' && '$cast_bin' build"
sel_manifest 'sources = ["src/nope.c"]'
if (cd "$work/selapp" && "$cast_bin" build) >"$log" 2>&1; then
    fail "missing source rejected with path named (expected failure, got success)"
elif grep -q "src/nope.c" "$log"; then
    pass "missing source rejected with path named"
else
    fail "missing source rejected with path named"
fi
sel_manifest 'sources = ["src/main.c", "./src/main.c"]'
check_fails "duplicate source rejected" sh -c "cd '$work/selapp' && '$cast_bin' build"
sel_manifest 'exclude = ["src/nope"]'
check_fails "exclude matching nothing rejected" sh -c "cd '$work/selapp' && '$cast_bin' build"
sel_manifest 'sources = ["/tmp/abs.c"]'
check_fails "absolute source path rejected" sh -c "cd '$work/selapp' && '$cast_bin' build"
sel_manifest 'sources = ["../outside.c"]'
check_fails "dotdot source path rejected" sh -c "cd '$work/selapp' && '$cast_bin' build"
mkdir -p "$work/selapp/src/a" "$work/selapp/src/a_b"
printf 'int b_c_value(void) { return 1; }\n' > "$work/selapp/src/a/b_c.c"
printf 'int c_value(void) { return 2; }\n' > "$work/selapp/src/a_b/c.c"
printf '#include <stdio.h>\nint b_c_value(void);\nint c_value(void);\nint main(void) { printf("collision=%%d\\n", b_c_value() + c_value()); return 0; }\n' > "$work/selapp/src/main.c"
sel_manifest 'sources = ["src/main.c", "src/a/b_c.c", "src/a_b/c.c"]'
check_output_contains "object name collision case links" "collision=3" sh -c "cd '$work/selapp' && '$cast_bin' run"
if (cd "$work/selapp" && "$cast_bin" info --json) >"$log" 2>&1 && grep -q "src/main.c" "$log" && ! grep -q "skip.c" "$log"; then
    pass "info lists resolved sources only"
else
    fail "info lists resolved sources only"
fi

echo ""
echo "matrix: $passed passed, $skipped skipped, $failed failed"
if [ "$failed" -ne 0 ]; then
    exit 1
fi
