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
main_dep="$(echo "$work"/incr/target/debug/deps/src_main.c-*.o.d)"
other_dep="$(echo "$work"/incr/target/debug/deps/src_other.c-*.o.d)"
printf 'C:\\proj\\target\\debug\\deps\\main.c.o: src/main.c include\\a.h\ninclude\\a.h:\n' > "$main_dep"
printf 'C:\\proj\\target\\debug\\deps\\other.c.o: src/other.c\n' > "$other_dep"
printf '#pragma once\n#define VALUE 1\n' > "$work/incr/include\\a.h"
sleep 1
touch "${main_dep%.d}" "${other_dep%.d}"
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

# Cargo-style output: right-aligned status verbs on stderr, plain
# when piped, program output alone on stdout.
"$cast_bin" new styleapp --c >"$work/style.out" 2>"$work/style.err"
if grep -q '^    Creating binary (application) `styleapp` package$' "$work/style.err" && grep -q '^note: ' "$work/style.err" && [ ! -s "$work/style.out" ]; then
    pass "cargo-style creating status"
else
    cat "$work/style.err" >"$log"; fail "cargo-style creating status"
fi
(cd "$work/styleapp" && "$cast_bin" run) >"$work/style.out" 2>"$work/style.err"
if grep -q '^   Compiling styleapp v' "$work/style.err" && grep -qE '^    Finished `dev` profile \[unoptimized \+ debuginfo\] target\(s\) in [0-9]+\.[0-9][0-9]s$' "$work/style.err" && grep -q '^     Running `target/debug/styleapp' "$work/style.err" && grep -qx 'Hello, World!' "$work/style.out" && ! grep -q "$(printf '\033')" "$work/style.err"; then
    pass "cargo-style build and run status"
else
    cat "$work/style.err" "$work/style.out" >"$log"; fail "cargo-style build and run status"
fi
(cd "$work/styleapp" && "$cast_bin" build) >"$work/style.out" 2>"$work/style.err"
if ! grep -q 'Compiling' "$work/style.err" && grep -q '^    Finished `dev` profile ' "$work/style.err"; then
    pass "cargo-style fresh build has no compiling line"
else
    cat "$work/style.err" >"$log"; fail "cargo-style fresh build has no compiling line"
fi
(cd "$work/styleapp" && "$cast_bin" clean) >"$work/style.out" 2>"$work/style.err"
if grep -qE '^     Removed [0-9]+ files, [0-9.]+(B|KiB|MiB) total$' "$work/style.err"; then
    pass "cargo-style clean removed line"
else
    cat "$work/style.err" >"$log"; fail "cargo-style clean removed line"
fi
if "$cast_bin" frobnicate >"$work/style.out" 2>"$work/style.err"; then
    fail "cargo-style error label"
elif grep -q '^error: unrecognized subcommand `frobnicate`$' "$work/style.err" && grep -q '^Usage: cast \[OPTIONS\] <COMMAND>$' "$work/style.err" && grep -q '^help: try `cast --help`' "$work/style.err"; then
    pass "cargo-style error label"
else
    cat "$work/style.err" >"$log"; fail "cargo-style error label"
fi
check_output_contains "version output" "cast 0.1.0-beta.1" "$cast_bin" --version
"$cast_bin" --version >"$work/version.out" 2>"$work/version.err"
if grep -qE '^cast 0\.1\.0-beta\.1$' "$work/version.out" && grep -qE '^commit: ([0-9a-fA-F]{7,64}|unknown)$' "$work/version.out" && grep -qE '^host: .+$' "$work/version.out" && grep -qE '^profile: (debug|release)$' "$work/version.out" && [ ! -s "$work/version.err" ]; then
    pass "version detailed lines"
else
    cat "$work/version.out" "$work/version.err" >"$log"; fail "version detailed lines"
fi
if [ "$("$cast_bin" -V)" = "$("$cast_bin" --version)" ]; then
    pass "version -V matches --version"
else
    fail "version -V matches --version"
fi
# ${CAST_GIT_HEAD} in defines expands to CAST_BUILD_COMMIT.
"$cast_bin" new commitapp --c >"$log" 2>&1
sed -i.bak 's|^compiler = "auto"|compiler = "auto"\ndefines = ["APP_COMMIT=\\"${CAST_GIT_HEAD}\\""]|' "$work/commitapp/Cast.toml" && rm -f "$work/commitapp/Cast.toml.bak"
printf '#include <stdio.h>\nint main(void) { printf("commit=%%s\\n", APP_COMMIT); return 0; }\n' > "$work/commitapp/src/main.c"
check_output_contains "CAST_GIT_HEAD token expands" "commit=0123456789abcdef0123456789abcdef01234567" sh -c "cd '$work/commitapp' && CAST_BUILD_COMMIT=0123456789abcdef0123456789abcdef01234567 '$cast_bin' run"
check_output_contains "CAST_GIT_HEAD token fingerprint moves" "commit=89abcdef0123456789abcdef0123456789abcdef" sh -c "cd '$work/commitapp' && CAST_BUILD_COMMIT=89abcdef0123456789abcdef0123456789abcdef '$cast_bin' run"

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


# Git and registry dependencies, local fixtures only
winpath() {
    if command -v cygpath >/dev/null 2>&1; then
        cygpath -m "$1"
    else
        echo "$1"
    fi
}
git_fixture_commit() {
    git -C "$1" add -A >"$log" 2>&1
    git -C "$1" -c user.name=Cast -c user.email=cast@example.com commit -q -m "$2" >"$log" 2>&1
}
reg_home="$(winpath "$work/cast-home")"

mkdir -p "$work/gitlib-src"
printf '#pragma once\nint foo_value(void);\n' > "$work/gitlib-src/libfoo.h"
printf '#include "libfoo.h"\nint foo_value(void) { return 40 + FOO_BONUS; }\n' > "$work/gitlib-src/foo.c"
printf 'this is not C at all ;;;\n' > "$work/gitlib-src/extra.c"
git init -q "$work/gitlib-src"
git_fixture_commit "$work/gitlib-src" "foo v1"
git -C "$work/gitlib-src" tag v1.0.0
git clone -q --bare "$work/gitlib-src" "$work/gitlib.git"
printf '#include "libfoo.h"\nint foo_value(void) { return 41 + FOO_BONUS; }\n' > "$work/gitlib-src/foo.c"
git_fixture_commit "$work/gitlib-src" "foo v2"
git -C "$work/gitlib-src" tag v1.1.0
git -C "$work/gitlib-src" push -q "$work/gitlib.git" HEAD v1.1.0
gitlib_rev1="$(git -C "$work/gitlib.git" rev-parse 'v1.0.0^{commit}')"
gitlib_rev2="$(git -C "$work/gitlib.git" rev-parse 'v1.1.0^{commit}')"

"$cast_bin" new gitapp --c >"$log" 2>&1
printf '#include <stdio.h>\n#include "libfoo.h"\nint main(void) { printf("foo=%%d\\n", foo_value()); return 0; }\n' > "$work/gitapp/src/main.c"
printf '\n[dependencies.gitlib]\ngit = "%s"\ntag = "v1.0.0"\nlang = "c"\nedition = "c99"\ntarget_type = "staticlib"\nsources = ["foo.c"]\ninclude_dirs = ["."]\ndefines = ["FOO_BONUS=2"]\n' "$(winpath "$work/gitlib.git")" >> "$work/gitapp/Cast.toml"
if (cd "$work/gitapp" && CAST_HOME="$reg_home" "$cast_bin" run) >"$log" 2>&1 && grep -q "foo=42" "$log" && grep -q "Downloading packages ..." "$log" && grep -q "Downloaded gitlib v1.0.0" "$log" && grep -q "Locking 1 packages" "$log" && grep -q "^   Compiling gitlib v" "$log" && ! grep -q "Compiling gitlib v.*checkouts" "$log" && ! grep -q "Fetching" "$log"; then
    pass "git dependency recipe builds and runs with fetch progress"
else
    fail "git dependency recipe builds and runs with fetch progress"
fi
if grep -q "rev = \"$gitlib_rev1\"" "$work/gitapp/Cast.lock" && grep -q 'source = "git"' "$work/gitapp/Cast.lock"; then
    pass "lockfile pins git dependency rev"
else
    fail "lockfile pins git dependency rev"
fi
if (cd "$work/gitapp" && CAST_HOME="$reg_home" "$cast_bin" build --offline) >"$log" 2>&1 && ! grep -qE "Fetching|Updating|Downloading|Downloaded|Locking" "$log"; then
    pass "offline cache build shows no fetch progress"
else
    fail "offline cache build shows no fetch progress"
fi
cp "$work/gitapp/Cast.lock" "$work/gitapp.lock.bak"
sed -i.bak 's/recipe_hash = "[0-9a-f]*"/recipe_hash = "0000000000000000"/' "$work/gitapp/Cast.lock" && rm -f "$work/gitapp/Cast.lock.bak"
if (cd "$work/gitapp" && CAST_HOME="$reg_home" "$cast_bin" build) >"$log" 2>&1; then
    fail "tampered lockfile rejected (expected failure, got success)"
elif grep -q "cast update" "$log"; then
    pass "tampered lockfile rejected"
else
    fail "tampered lockfile rejected"
fi
cp "$work/gitapp.lock.bak" "$work/gitapp/Cast.lock"
check_output_contains "update moves git dependency to newer tag" "Updating gitlib v1.0.0 -> v1.1.0" sh -c "cd '$work/gitapp' && CAST_HOME='$reg_home' '$cast_bin' update"
check_output_contains "run after git update" "foo=43" sh -c "cd '$work/gitapp' && CAST_HOME='$reg_home' '$cast_bin' run"
if grep -q "rev = \"$gitlib_rev2\"" "$work/gitapp/Cast.lock"; then
    pass "lockfile follows git update"
else
    fail "lockfile follows git update"
fi
check_output_contains "update with nothing to do" "Finished all dependencies are up to date" sh -c "cd '$work/gitapp' && CAST_HOME='$reg_home' '$cast_bin' update"
if (cd "$work/gitapp" && CAST_HOME="$(winpath "$work/empty-home")" "$cast_bin" build --offline) >"$log" 2>&1; then
    fail "offline missing cache fails plain (expected failure, got success)"
elif grep -q "gitlib" "$log" && grep -q "not in the cache" "$log"; then
    pass "offline missing cache fails plain"
else
    fail "offline missing cache fails plain"
fi

"$cast_bin" new missinggit --c >"$log" 2>&1
printf '\n[dependencies.nope]\ngit = "%s"\ntag = "v1.0.0"\nlang = "c"\nedition = "c99"\ntarget_type = "staticlib"\nsources = ["foo.c"]\n' "$(winpath "$work/no-such-repo.git")" >> "$work/missinggit/Cast.toml"
if (cd "$work/missinggit" && CAST_HOME="$reg_home" "$cast_bin" build) >"$log" 2>&1; then
    fail "missing git repo fails plain (expected failure, got success)"
elif grep -q "nope" "$log"; then
    pass "missing git repo fails plain"
else
    fail "missing git repo fails plain"
fi

"$cast_bin" new revapp --c >"$log" 2>&1
printf '#include <stdio.h>\n#include "libfoo.h"\nint main(void) { printf("foo=%%d\\n", foo_value()); return 0; }\n' > "$work/revapp/src/main.c"
printf '\n[dependencies.gitlib]\ngit = "%s"\nrev = "%s"\nlang = "c"\nedition = "c99"\ntarget_type = "staticlib"\nsources = ["foo.c"]\ninclude_dirs = ["."]\ndefines = ["FOO_BONUS=2"]\n' "$(winpath "$work/gitlib.git")" "$gitlib_rev1" >> "$work/revapp/Cast.toml"
check_output_contains "git rev dependency builds and runs" "foo=42" sh -c "cd '$work/revapp' && CAST_HOME='$reg_home' '$cast_bin' run"
check_output_contains "rev dependency never moves on update" "Finished all dependencies are up to date" sh -c "cd '$work/revapp' && CAST_HOME='$reg_home' '$cast_bin' update"

# Native Cast.toml inside a git dependency, no recipe
"$cast_bin" new natlib --c --lib >"$log" 2>&1
printf '#pragma once\nint nat_value(void);\n' > "$work/natlib/include/natlib.h"
printf '#include "natlib.h"\nint nat_value(void) { return 5; }\n' > "$work/natlib/src/lib.c"
git init -q "$work/natlib"
git_fixture_commit "$work/natlib" "natlib"
git -C "$work/natlib" tag v0.1.0
git clone -q --bare "$work/natlib" "$work/natlib.git"
"$cast_bin" new natapp --c >"$log" 2>&1
printf '#include <stdio.h>\n#include "natlib.h"\nint main(void) { printf("nat=%%d\\n", nat_value()); return 0; }\n' > "$work/natapp/src/main.c"
printf '\n[dependencies.natlib]\ngit = "%s"\ntag = "v0.1.0"\n' "$(winpath "$work/natlib.git")" >> "$work/natapp/Cast.toml"
check_output_contains "native git dependency builds and runs" "nat=5" sh -c "cd '$work/natapp' && CAST_HOME='$reg_home' '$cast_bin' run"

# Registry dependency from a local index fixture
mkdir -p "$work/reglib-src"
printf '#pragma once\nint bar_value(void);\n' > "$work/reglib-src/bar.h"
printf '#include "bar.h"\nint bar_value(void) { return 7; }\n' > "$work/reglib-src/bar.c"
git init -q "$work/reglib-src"
git_fixture_commit "$work/reglib-src" "bar v1"
git -C "$work/reglib-src" tag v2.0.0
git clone -q --bare "$work/reglib-src" "$work/reglib.git"
printf '#include "bar.h"\nint bar_value(void) { return 8; }\n' > "$work/reglib-src/bar.c"
git_fixture_commit "$work/reglib-src" "bar v2"
git -C "$work/reglib-src" tag v2.1.0
git -C "$work/reglib-src" push -q "$work/reglib.git" HEAD v2.1.0
reglib_rev1="$(git -C "$work/reglib.git" rev-parse 'v2.0.0^{commit}')"
reglib_rev2="$(git -C "$work/reglib.git" rev-parse 'v2.1.0^{commit}')"
mkdir -p "$work/index-src/index"
printf 'name = "reglib"\nupstream = "%s"\ngit = "%s"\n\n[[versions]]\nversion = "2.0.0"\ntag = "v2.0.0"\nrev = "%s"\nlang = "c"\nedition = "c99"\ntarget_type = "staticlib"\nsources = ["bar.c"]\ninclude_dirs = ["."]\n\n[[versions]]\nversion = "2.1.0"\ntag = "v2.1.0"\nrev = "%s"\nlang = "c"\nedition = "c99"\ntarget_type = "staticlib"\nsources = ["bar.c"]\ninclude_dirs = ["."]\n' "$(winpath "$work/reglib-src")" "$(winpath "$work/reglib.git")" "$reglib_rev1" "$reglib_rev2" > "$work/index-src/index/reglib.toml"
git init -q "$work/index-src"
git_fixture_commit "$work/index-src" "index"
"$cast_bin" new regapp --c >"$log" 2>&1
printf '#include <stdio.h>\n#include "bar.h"\nint main(void) { printf("bar=%%d\\n", bar_value()); return 0; }\n' > "$work/regapp/src/main.c"
printf '\n[registries]\nlocal = "%s"\n\n[dependencies.reglib]\nversion = "2.0.0"\nregistry = "local"\n' "$(winpath "$work/index-src")" >> "$work/regapp/Cast.toml"
if (cd "$work/regapp" && CAST_HOME="$reg_home" "$cast_bin" run) >"$log" 2>&1 && grep -q "bar=7" "$log" && grep -q "Updating \`local\` index" "$log" && grep -q "Downloading packages ..." "$log" && grep -q "Downloaded reglib v2.0.0" "$log" && grep -q "Locking 1 packages" "$log" && grep -q "^   Compiling reglib v2.0.0$" "$log" && ! grep -q "Fetching" "$log"; then
    pass "registry dependency builds and runs with fetch progress"
else
    fail "registry dependency builds and runs with fetch progress"
fi
if (cd "$work/regapp" && CAST_HOME="$reg_home" "$cast_bin" build) >"$log" 2>&1 && ! grep -qE "Fetching|Updating|Downloading|Downloaded|Locking" "$log"; then
    pass "warm registry build shows no fetch progress"
else
    fail "warm registry build shows no fetch progress"
fi
if grep -q 'source = "registry+local"' "$work/regapp/Cast.lock" && grep -q 'version = "2.0.0"' "$work/regapp/Cast.lock"; then
    pass "lockfile pins registry dependency"
else
    fail "lockfile pins registry dependency"
fi
if (cd "$work/regapp" && CAST_HOME="$reg_home" "$cast_bin" update reglib) >"$log" 2>&1 && grep -q "Updating reglib 2.0.0 -> 2.1.0" "$log" && grep -q "Updating \`local\` index" "$log" && grep -q "Downloading packages ..." "$log" && grep -q "Downloaded reglib v2.1.0" "$log" && ! grep -q "Fetching" "$log"; then
    pass "update moves registry dependency with fetch progress"
else
    fail "update moves registry dependency with fetch progress"
fi
check_output_contains "run after registry update" "bar=8" sh -c "cd '$work/regapp' && CAST_HOME='$reg_home' '$cast_bin' run"

# Old index mirror field is rejected strict, no dual-key fallback
mkdir -p "$work/index-old/index"
printf 'name = "reglib"\nupstream = "%s"\nmirror = "%s"\n\n[[versions]]\nversion = "2.0.0"\ntag = "v2.0.0"\nrev = "%s"\nlang = "c"\nedition = "c99"\ntarget_type = "staticlib"\nsources = ["bar.c"]\ninclude_dirs = ["."]\n' "$(winpath "$work/reglib-src")" "$(winpath "$work/reglib.git")" "$reglib_rev1" > "$work/index-old/index/reglib.toml"
git init -q "$work/index-old"
git_fixture_commit "$work/index-old" "old index"
"$cast_bin" new oldapp --c >"$log" 2>&1
printf '\n[registries]\nold = "%s"\n\n[dependencies.reglib]\nversion = "2.0.0"\nregistry = "old"\n' "$(winpath "$work/index-old")" >> "$work/oldapp/Cast.toml"
if (cd "$work/oldapp" && CAST_HOME="$reg_home" "$cast_bin" build) >"$log" 2>&1; then
    fail "old index mirror field rejected (expected failure, got success)"
elif grep -q 'unknown key `mirror`' "$log"; then
    pass "old index mirror field rejected"
else
    fail "old index mirror field rejected"
fi

# Registry entries set tag, rev, or both. A rev-only entry pins a
# full commit hash with no tag anywhere upstream.
index_fixture() {
    fixture_dir="$1"
    fixture_name="$2"
    fixture_upstream="$3"
    fixture_git="$4"
    shift 4
    mkdir -p "$fixture_dir/index"
    {
        printf 'name = "%s"\nupstream = "%s"\ngit = "%s"\n\n' "$fixture_name" "$(winpath "$fixture_upstream")" "$(winpath "$fixture_git")"
        for fixture_line in "$@"; do
            printf '%s\n' "$fixture_line"
        done
    } > "$fixture_dir/index/$fixture_name.toml"
    git init -q "$fixture_dir"
    git_fixture_commit "$fixture_dir" "index"
}
registry_app() {
    app_name="$1"
    app_dep="$2"
    app_version="$3"
    app_registry="$4"
    app_index="$5"
    app_main="$6"
    "$cast_bin" new "$app_name" --c >"$log" 2>&1
    printf '%s\n' "$app_main" > "$work/$app_name/src/main.c"
    printf '\n[registries]\n%s = "%s"\n\n[dependencies.%s]\nversion = "%s"\nregistry = "%s"\n' "$app_registry" "$(winpath "$app_index")" "$app_dep" "$app_version" "$app_registry" >> "$work/$app_name/Cast.toml"
}
rev_main='#include <stdio.h>
#include "rev.h"
int main(void) { printf("rev=%d\n", rev_value()); return 0; }'
bar_main='#include <stdio.h>
#include "bar.h"
int main(void) { printf("bar=%d\n", bar_value()); return 0; }'

mkdir -p "$work/revlib-src"
printf '#pragma once\nint rev_value(void);\n' > "$work/revlib-src/rev.h"
printf '#include "rev.h"\nint rev_value(void) { return 11; }\n' > "$work/revlib-src/rev.c"
git init -q "$work/revlib-src"
git_fixture_commit "$work/revlib-src" "rev v1"
git clone -q --bare "$work/revlib-src" "$work/revlib.git"
printf '#include "rev.h"\nint rev_value(void) { return 12; }\n' > "$work/revlib-src/rev.c"
git_fixture_commit "$work/revlib-src" "rev v2"
git -C "$work/revlib-src" push -q "$work/revlib.git" HEAD
revlib_rev1="$(git -C "$work/revlib.git" rev-parse 'HEAD~1')"
revlib_rev2="$(git -C "$work/revlib.git" rev-parse 'HEAD')"
if [ -z "$(git -C "$work/revlib.git" tag --list)" ]; then
    pass "rev-only fixture upstream has no tags"
else
    fail "rev-only fixture upstream has no tags"
fi

index_fixture "$work/index-revonly" revlib "$work/revlib-src" "$work/revlib.git" \
    '[[versions]]' \
    'version = "0.1.0-beta.1"' \
    "rev = \"$revlib_rev1\"" \
    'lang = "c"' \
    'edition = "c99"' \
    'target_type = "staticlib"' \
    'sources = ["rev.c"]' \
    'include_dirs = ["."]'
registry_app revonlyapp revlib "0.1.0-beta.1" revonly "$work/index-revonly" "$rev_main"
check_output_contains "rev-only beta registry entry builds and runs" "rev=11" sh -c "cd '$work/revonlyapp' && CAST_HOME='$reg_home' '$cast_bin' run"
if grep -q 'source = "registry+revonly"' "$work/revonlyapp/Cast.lock" && grep -q 'version = "0.1.0-beta.1"' "$work/revonlyapp/Cast.lock" && grep -q "rev = \"$revlib_rev1\"" "$work/revonlyapp/Cast.lock" && ! grep -q '^tag =' "$work/revonlyapp/Cast.lock"; then
    pass "lockfile records rev-only entry rev with no tag"
else
    fail "lockfile records rev-only entry rev with no tag"
fi
check "rev-only clean before offline rebuild" sh -c "cd '$work/revonlyapp' && CAST_HOME='$reg_home' '$cast_bin' clean"
check_output_contains "rev-only offline rebuild uses cache" "rev=11" sh -c "cd '$work/revonlyapp' && CAST_HOME='$reg_home' '$cast_bin' run --offline"
if (cd "$work/revonlyapp" && CAST_HOME="$(winpath "$work/empty-home-rev")" "$cast_bin" build --offline) >"$log" 2>&1; then
    fail "rev-only offline missing cache fails plain (expected failure, got success)"
elif grep -q "revlib" "$log" && grep -q "not in the cache" "$log"; then
    pass "rev-only offline missing cache fails plain"
else
    fail "rev-only offline missing cache fails plain"
fi
printf '\n[[versions]]\nversion = "0.1.0"\nrev = "%s"\nlang = "c"\nedition = "c99"\ntarget_type = "staticlib"\nsources = ["rev.c"]\ninclude_dirs = ["."]\n' "$revlib_rev2" >> "$work/index-revonly/index/revlib.toml"
git_fixture_commit "$work/index-revonly" "index rev 0.1.0"
check_output_contains "update moves rev-only beta entry to release" "Updating revlib 0.1.0-beta.1 -> 0.1.0" sh -c "cd '$work/revonlyapp' && CAST_HOME='$reg_home' '$cast_bin' update revlib"
check_output_contains "run after rev-only update" "rev=12" sh -c "cd '$work/revonlyapp' && CAST_HOME='$reg_home' '$cast_bin' run"
if grep -q "rev = \"$revlib_rev2\"" "$work/revonlyapp/Cast.lock" && ! grep -q '^tag =' "$work/revonlyapp/Cast.lock"; then
    pass "lockfile follows rev-only update with no tag"
else
    fail "lockfile follows rev-only update with no tag"
fi
cp "$work/revonlyapp/Cast.lock" "$work/revonlyapp.lock.bak"
sed -i.bak "s/rev = \"$revlib_rev2\"/rev = \"$revlib_rev1\"/" "$work/revonlyapp/Cast.lock" && rm -f "$work/revonlyapp/Cast.lock.bak"
if (cd "$work/revonlyapp" && CAST_HOME="$reg_home" "$cast_bin" build) >"$log" 2>&1; then
    fail "tampered rev-only lockfile rejected (expected failure, got success)"
elif grep -q "does not match Cast.lock" "$log"; then
    pass "tampered rev-only lockfile rejected"
else
    fail "tampered rev-only lockfile rejected"
fi
cp "$work/revonlyapp.lock.bak" "$work/revonlyapp/Cast.lock"

# Native Cast.toml package through a rev-only entry, no recipe
natlib_rev="$(git -C "$work/natlib.git" rev-parse 'HEAD')"
index_fixture "$work/index-natrev" natlib "$work/natlib" "$work/natlib.git" \
    '[[versions]]' \
    'version = "0.1.0"' \
    "rev = \"$natlib_rev\""
registry_app natrevapp natlib "0.1.0" natrev "$work/index-natrev" '#include <stdio.h>
#include "natlib.h"
int main(void) { printf("nat=%d\n", nat_value()); return 0; }'
check_output_contains "native rev-only registry entry builds and runs" "nat=5" sh -c "cd '$work/natrevapp' && CAST_HOME='$reg_home' '$cast_bin' run"
check_output_contains "native rev-only offline rebuild uses cache" "nat=5" sh -c "cd '$work/natrevapp' && CAST_HOME='$reg_home' '$cast_bin' clean >/dev/null && CAST_HOME='$reg_home' '$cast_bin' run --offline"

# Uppercase full hash is the same rev, lock records it lowercase
revlib_rev1_upper="$(printf '%s' "$revlib_rev1" | tr 'a-f' 'A-F')"
index_fixture "$work/index-upper" revlib "$work/revlib-src" "$work/revlib.git" \
    '[[versions]]' \
    'version = "0.1.0-beta.1"' \
    "rev = \"$revlib_rev1_upper\"" \
    'lang = "c"' \
    'edition = "c99"' \
    'target_type = "staticlib"' \
    'sources = ["rev.c"]' \
    'include_dirs = ["."]'
registry_app upperapp revlib "0.1.0-beta.1" upper "$work/index-upper" "$rev_main"
check_output_contains "uppercase rev-only entry builds and runs" "rev=11" sh -c "cd '$work/upperapp' && CAST_HOME='$reg_home' '$cast_bin' run"
if grep -q "rev = \"$revlib_rev1\"" "$work/upperapp/Cast.lock"; then
    pass "lockfile records uppercase rev lowercase"
else
    fail "lockfile records uppercase rev lowercase"
fi

# Tag-only entry resolves the tag and locks the resolved rev
index_fixture "$work/index-tagonly" reglib "$work/reglib-src" "$work/reglib.git" \
    '[[versions]]' \
    'version = "2.0.0"' \
    'tag = "v2.0.0"' \
    'lang = "c"' \
    'edition = "c99"' \
    'target_type = "staticlib"' \
    'sources = ["bar.c"]' \
    'include_dirs = ["."]'
registry_app tagonlyapp reglib "2.0.0" tagonly "$work/index-tagonly" "$bar_main"
check_output_contains "tag-only registry entry builds and runs" "bar=7" sh -c "cd '$work/tagonlyapp' && CAST_HOME='$reg_home' '$cast_bin' run"
if grep -q 'tag = "v2.0.0"' "$work/tagonlyapp/Cast.lock" && grep -q "rev = \"$reglib_rev1\"" "$work/tagonlyapp/Cast.lock"; then
    pass "lockfile records tag-only entry tag and resolved rev"
else
    fail "lockfile records tag-only entry tag and resolved rev"
fi
check_output_contains "tag-only rebuild with lock runs" "bar=7" sh -c "cd '$work/tagonlyapp' && CAST_HOME='$reg_home' '$cast_bin' run"
check_output_contains "tag-only offline rebuild uses cache" "bar=7" sh -c "cd '$work/tagonlyapp' && CAST_HOME='$reg_home' '$cast_bin' clean >/dev/null && CAST_HOME='$reg_home' '$cast_bin' run --offline"

# Tag and rev together, agreeing, exactly as before
index_fixture "$work/index-both" reglib "$work/reglib-src" "$work/reglib.git" \
    '[[versions]]' \
    'version = "2.1.0"' \
    'tag = "v2.1.0"' \
    "rev = \"$reglib_rev2\"" \
    'lang = "c"' \
    'edition = "c99"' \
    'target_type = "staticlib"' \
    'sources = ["bar.c"]' \
    'include_dirs = ["."]'
registry_app bothapp reglib "2.1.0" both "$work/index-both" "$bar_main"
check_output_contains "tag and rev agreeing entry builds and runs" "bar=8" sh -c "cd '$work/bothapp' && CAST_HOME='$reg_home' '$cast_bin' run"
if grep -q 'tag = "v2.1.0"' "$work/bothapp/Cast.lock" && grep -q "rev = \"$reglib_rev2\"" "$work/bothapp/Cast.lock"; then
    pass "lockfile records agreeing tag and rev"
else
    fail "lockfile records agreeing tag and rev"
fi

# An entry gaining or dropping its tag is accepted by explicit update
sed -i.bak "s/^tag = \"v2.0.0\"/tag = \"v2.0.0\"\\
rev = \"$reglib_rev1\"/" "$work/index-tagonly/index/reglib.toml" && rm -f "$work/index-tagonly/index/reglib.toml.bak"
git_fixture_commit "$work/index-tagonly" "index tag and rev"
check "update accepts tag-only entry gaining rev" sh -c "cd '$work/tagonlyapp' && CAST_HOME='$reg_home' '$cast_bin' update reglib"
check_output_contains "run after tag-only entry gains rev" "bar=7" sh -c "cd '$work/tagonlyapp' && CAST_HOME='$reg_home' '$cast_bin' run"
sed -i.bak '/^tag = "v2.1.0"$/d' "$work/index-both/index/reglib.toml" && rm -f "$work/index-both/index/reglib.toml.bak"
git_fixture_commit "$work/index-both" "index rev only"
check "update accepts entry dropping tag" sh -c "cd '$work/bothapp' && CAST_HOME='$reg_home' '$cast_bin' update reglib"
check_output_contains "run after entry drops tag" "bar=8" sh -c "cd '$work/bothapp' && CAST_HOME='$reg_home' '$cast_bin' run"
if grep -q "rev = \"$reglib_rev2\"" "$work/bothapp/Cast.lock" && ! grep -q '^tag =' "$work/bothapp/Cast.lock"; then
    pass "lockfile drops tag after entry drops tag"
else
    fail "lockfile drops tag after entry drops tag"
fi

# A moved tag is fetched and accepted only by explicit update
mkdir -p "$work/taglib-src"
printf '#pragma once\nint tag_value(void);\n' > "$work/taglib-src/tag.h"
printf '#include "tag.h"\nint tag_value(void) { return 31; }\n' > "$work/taglib-src/tag.c"
git init -q "$work/taglib-src"
git_fixture_commit "$work/taglib-src" "tag v1"
git -C "$work/taglib-src" tag v1.0.0
git clone -q --bare "$work/taglib-src" "$work/taglib.git"
index_fixture "$work/index-tagmove" taglib "$work/taglib-src" "$work/taglib.git" \
    '[[versions]]' \
    'version = "1.0.0"' \
    'tag = "v1.0.0"' \
    'lang = "c"' \
    'edition = "c99"' \
    'target_type = "staticlib"' \
    'sources = ["tag.c"]' \
    'include_dirs = ["."]'
registry_app tagmoveapp taglib "1.0.0" tagmove "$work/index-tagmove" '#include <stdio.h>
#include "tag.h"
int main(void) { printf("tag=%d\n", tag_value()); return 0; }'
check_output_contains "tag-only entry before tag moves" "tag=31" sh -c "cd '$work/tagmoveapp' && CAST_HOME='$reg_home' '$cast_bin' run"
printf '#include "tag.h"\nint tag_value(void) { return 32; }\n' > "$work/taglib-src/tag.c"
git_fixture_commit "$work/taglib-src" "tag v1 moved"
git -C "$work/taglib-src" tag -f v1.0.0
git -C "$work/taglib-src" push -q --force "$work/taglib.git" HEAD refs/tags/v1.0.0
taglib_rev2="$(git -C "$work/taglib.git" rev-parse 'v1.0.0^{commit}')"
check "update fetches and accepts moved tag" sh -c "cd '$work/tagmoveapp' && CAST_HOME='$reg_home' '$cast_bin' update taglib"
check_output_contains "run after moved tag update" "tag=32" sh -c "cd '$work/tagmoveapp' && CAST_HOME='$reg_home' '$cast_bin' run"
if grep -q "rev = \"$taglib_rev2\"" "$work/tagmoveapp/Cast.lock"; then
    pass "lockfile follows moved tag rev"
else
    fail "lockfile follows moved tag rev"
fi

printf '#include "tag.h"\nint tag_value(void) { return 33; }\n' > "$work/taglib-src/tag.c"
git_fixture_commit "$work/taglib-src" "tag v1 moved again"
git -C "$work/taglib-src" tag -f v1.0.0
git -C "$work/taglib-src" push -q --force "$work/taglib.git" HEAD refs/tags/v1.0.0
registry_app tagmoveapp2 taglib "1.0.0" tagmove "$work/index-tagmove" '#include <stdio.h>
#include "tag.h"
int main(void) { printf("tag=%d\n", tag_value()); return 0; }'
check "second app update refreshes moved tag cache" sh -c "cd '$work/tagmoveapp2' && CAST_HOME='$reg_home' '$cast_bin' run >/dev/null && CAST_HOME='$reg_home' '$cast_bin' update taglib"
if (cd "$work/tagmoveapp" && CAST_HOME="$reg_home" "$cast_bin" build) >"$log" 2>&1; then
    fail "build rejects tag moved past lock (expected failure, got success)"
elif grep -q "does not match Cast.lock" "$log" && grep -q "now resolves to rev" "$log"; then
    pass "build rejects tag moved past lock"
else
    fail "build rejects tag moved past lock"
fi

# Strict entry failures, each with its plain error and no lockfile
index_fixture "$work/index-disagree" reglib "$work/reglib-src" "$work/reglib.git" \
    '[[versions]]' \
    'version = "2.0.0"' \
    'tag = "v2.0.0"' \
    "rev = \"$reglib_rev2\"" \
    'lang = "c"' \
    'edition = "c99"' \
    'target_type = "staticlib"' \
    'sources = ["bar.c"]' \
    'include_dirs = ["."]'
registry_app disagreeapp reglib "2.0.0" disagree "$work/index-disagree" "$bar_main"
if (cd "$work/disagreeapp" && CAST_HOME="$reg_home" "$cast_bin" build) >"$log" 2>&1; then
    fail "tag and rev disagreeing rejected (expected failure, got success)"
elif grep -q "index pins rev $reglib_rev2" "$log" && [ ! -f "$work/disagreeapp/Cast.lock" ]; then
    pass "tag and rev disagreeing rejected with no lockfile"
else
    fail "tag and rev disagreeing rejected with no lockfile"
fi

index_fixture "$work/index-neither" revlib "$work/revlib-src" "$work/revlib.git" \
    '[[versions]]' \
    'version = "1.0.0"' \
    'lang = "c"' \
    'edition = "c99"' \
    'target_type = "staticlib"' \
    'sources = ["rev.c"]' \
    'include_dirs = ["."]'
registry_app neitherapp revlib "1.0.0" neither "$work/index-neither" "$rev_main"
if (cd "$work/neitherapp" && CAST_HOME="$reg_home" "$cast_bin" build) >"$log" 2>&1; then
    fail "entry with neither tag nor rev rejected (expected failure, got success)"
elif grep -q 'must set `tag`, `rev`, or both' "$log" && [ ! -f "$work/neitherapp/Cast.lock" ]; then
    pass "entry with neither tag nor rev rejected with no lockfile"
else
    fail "entry with neither tag nor rev rejected with no lockfile"
fi

index_fixture "$work/index-shortrev" revlib "$work/revlib-src" "$work/revlib.git" \
    '[[versions]]' \
    'version = "1.0.0"' \
    "rev = \"${revlib_rev1%?????????????????????????????????}\"" \
    'lang = "c"' \
    'edition = "c99"' \
    'target_type = "staticlib"' \
    'sources = ["rev.c"]' \
    'include_dirs = ["."]'
registry_app shortrevapp revlib "1.0.0" shortrev "$work/index-shortrev" "$rev_main"
if (cd "$work/shortrevapp" && CAST_HOME="$reg_home" "$cast_bin" build) >"$log" 2>&1; then
    fail "short rev rejected (expected failure, got success)"
elif grep -q 'key `rev` in \[\[versions\]\] must be a full commit hash' "$log" && [ ! -f "$work/shortrevapp/Cast.lock" ]; then
    pass "short rev rejected with no lockfile"
else
    fail "short rev rejected with no lockfile"
fi

index_fixture "$work/index-badrev" revlib "$work/revlib-src" "$work/revlib.git" \
    '[[versions]]' \
    'version = "1.0.0"' \
    'rev = "gggggggggggggggggggggggggggggggggggggggg"' \
    'lang = "c"' \
    'edition = "c99"' \
    'target_type = "staticlib"' \
    'sources = ["rev.c"]' \
    'include_dirs = ["."]'
registry_app badrevapp revlib "1.0.0" badrev "$work/index-badrev" "$rev_main"
if (cd "$work/badrevapp" && CAST_HOME="$reg_home" "$cast_bin" build) >"$log" 2>&1; then
    fail "non-hex rev rejected (expected failure, got success)"
elif grep -q 'must be a full commit hash' "$log"; then
    pass "non-hex rev rejected"
else
    fail "non-hex rev rejected"
fi

index_fixture "$work/index-missingrev" revlib "$work/revlib-src" "$work/revlib.git" \
    '[[versions]]' \
    'version = "1.0.0"' \
    'rev = "0000000000000000000000000000000000000000"' \
    'lang = "c"' \
    'edition = "c99"' \
    'target_type = "staticlib"' \
    'sources = ["rev.c"]' \
    'include_dirs = ["."]'
registry_app missingrevapp revlib "1.0.0" missingrev "$work/index-missingrev" "$rev_main"
if (cd "$work/missingrevapp" && CAST_HOME="$reg_home" "$cast_bin" build) >"$log" 2>&1; then
    fail "rev missing upstream rejected (expected failure, got success)"
elif grep -q 'rev `0000000000000000000000000000000000000000` not found' "$log" && [ ! -f "$work/missingrevapp/Cast.lock" ]; then
    pass "rev missing upstream rejected with no lockfile"
else
    fail "rev missing upstream rejected with no lockfile"
fi

index_fixture "$work/index-missingtag" reglib "$work/reglib-src" "$work/reglib.git" \
    '[[versions]]' \
    'version = "9.9.9"' \
    'tag = "v9.9.9"' \
    'lang = "c"' \
    'edition = "c99"' \
    'target_type = "staticlib"' \
    'sources = ["bar.c"]' \
    'include_dirs = ["."]'
registry_app missingtagapp reglib "9.9.9" missingtag "$work/index-missingtag" "$bar_main"
if (cd "$work/missingtagapp" && CAST_HOME="$reg_home" "$cast_bin" build) >"$log" 2>&1; then
    fail "tag missing upstream rejected (expected failure, got success)"
elif grep -q 'tag `v9.9.9` not found' "$log"; then
    pass "tag missing upstream rejected"
else
    fail "tag missing upstream rejected"
fi

index_fixture "$work/index-emptytag" revlib "$work/revlib-src" "$work/revlib.git" \
    '[[versions]]' \
    'version = "1.0.0"' \
    'tag = ""' \
    "rev = \"$revlib_rev1\"" \
    'lang = "c"' \
    'edition = "c99"' \
    'target_type = "staticlib"' \
    'sources = ["rev.c"]' \
    'include_dirs = ["."]'
registry_app emptytagapp revlib "1.0.0" emptytag "$work/index-emptytag" "$rev_main"
if (cd "$work/emptytagapp" && CAST_HOME="$reg_home" "$cast_bin" build) >"$log" 2>&1; then
    fail "empty tag rejected (expected failure, got success)"
elif grep -q 'key `tag` in \[\[versions\]\] must be a non-empty string' "$log"; then
    pass "empty tag rejected"
else
    fail "empty tag rejected"
fi

index_fixture "$work/index-noversion" revlib "$work/revlib-src" "$work/revlib.git" \
    '[[versions]]' \
    "rev = \"$revlib_rev1\"" \
    'lang = "c"' \
    'edition = "c99"' \
    'target_type = "staticlib"' \
    'sources = ["rev.c"]' \
    'include_dirs = ["."]'
registry_app noversionapp revlib "1.0.0" noversion "$work/index-noversion" "$rev_main"
if (cd "$work/noversionapp" && CAST_HOME="$reg_home" "$cast_bin" build) >"$log" 2>&1; then
    fail "entry without version rejected (expected failure, got success)"
elif grep -q 'missing required key `version`' "$log"; then
    pass "entry without version rejected"
else
    fail "entry without version rejected"
fi

# A rev that lands upstream after the cache was primed is fetched
mkdir -p "$work/fetchlib-src"
printf '#pragma once\nint fetch_value(void);\n' > "$work/fetchlib-src/fetch.h"
printf '#include "fetch.h"\nint fetch_value(void) { return 21; }\n' > "$work/fetchlib-src/fetch.c"
git init -q "$work/fetchlib-src"
git_fixture_commit "$work/fetchlib-src" "fetch v1"
git clone -q --bare "$work/fetchlib-src" "$work/fetchlib.git"
fetchlib_rev1="$(git -C "$work/fetchlib.git" rev-parse 'HEAD')"
index_fixture "$work/index-fetch" fetchlib "$work/fetchlib-src" "$work/fetchlib.git" \
    '[[versions]]' \
    'version = "1.0.0"' \
    "rev = \"$fetchlib_rev1\"" \
    'lang = "c"' \
    'edition = "c99"' \
    'target_type = "staticlib"' \
    'sources = ["fetch.c"]' \
    'include_dirs = ["."]'
registry_app fetchapp fetchlib "1.0.0" fetch "$work/index-fetch" '#include <stdio.h>
#include "fetch.h"
int main(void) { printf("fetch=%d\n", fetch_value()); return 0; }'
check_output_contains "rev-only entry primes cache" "fetch=21" sh -c "cd '$work/fetchapp' && CAST_HOME='$reg_home' '$cast_bin' run"
printf '#include "fetch.h"\nint fetch_value(void) { return 22; }\n' > "$work/fetchlib-src/fetch.c"
git_fixture_commit "$work/fetchlib-src" "fetch v2"
git -C "$work/fetchlib-src" push -q "$work/fetchlib.git" HEAD
fetchlib_rev2="$(git -C "$work/fetchlib.git" rev-parse 'HEAD')"
printf '\n[[versions]]\nversion = "2.0.0"\nrev = "%s"\nlang = "c"\nedition = "c99"\ntarget_type = "staticlib"\nsources = ["fetch.c"]\ninclude_dirs = ["."]\n' "$fetchlib_rev2" >> "$work/index-fetch/index/fetchlib.toml"
git_fixture_commit "$work/index-fetch" "index fetch 2.0.0"
check_output_contains "update fetches rev landed after cache primed" "Updating fetchlib 1.0.0 -> 2.0.0" sh -c "cd '$work/fetchapp' && CAST_HOME='$reg_home' '$cast_bin' update fetchlib"
check_output_contains "run after fetched rev update" "fetch=22" sh -c "cd '$work/fetchapp' && CAST_HOME='$reg_home' '$cast_bin' run"
check_output_contains "fetched rev offline rebuild uses cache" "fetch=22" sh -c "cd '$work/fetchapp' && CAST_HOME='$reg_home' '$cast_bin' clean >/dev/null && CAST_HOME='$reg_home' '$cast_bin' run --offline"

# Same name at two revs in one graph is a conflict
"$cast_bin" new midlib --c --lib >"$log" 2>&1
printf '\n[dependencies.gitlib]\ngit = "%s"\ntag = "v1.1.0"\nlang = "c"\nedition = "c99"\ntarget_type = "staticlib"\nsources = ["foo.c"]\ninclude_dirs = ["."]\ndefines = ["FOO_BONUS=2"]\n' "$(winpath "$work/gitlib.git")" >> "$work/midlib/Cast.toml"
"$cast_bin" new conflictapp --c >"$log" 2>&1
printf '\n[dependencies]\nmidlib = "../midlib"\n\n[dependencies.gitlib]\ngit = "%s"\ntag = "v1.0.0"\nlang = "c"\nedition = "c99"\ntarget_type = "staticlib"\nsources = ["foo.c"]\ninclude_dirs = ["."]\ndefines = ["FOO_BONUS=2"]\n' "$(winpath "$work/gitlib.git")" >> "$work/conflictapp/Cast.toml"
if (cd "$work/conflictapp" && CAST_HOME="$reg_home" "$cast_bin" build) >"$log" 2>&1; then
    fail "dependency conflict rejected (expected failure, got success)"
elif grep -q "conflict" "$log" && grep -q "v1.0.0" "$log" && grep -q "v1.1.0" "$log"; then
    pass "dependency conflict rejected naming both"
else
    fail "dependency conflict rejected naming both"
fi

# Strict dependency manifest rules
"$cast_bin" new depstrict --c >"$log" 2>&1
depstrict_manifest() {
    printf '[package]\nname = "depstrict"\nversion = "0.1.0"\nlang = "c"\nedition = "c17"\ntarget_type = "bin"\n%s\n' "$1" > "$work/depstrict/Cast.toml"
}
depstrict_manifest '[dependencies.foo]
version = "1.0.0"'
check_fails "version without registry rejected" sh -c "cd '$work/depstrict' && '$cast_bin' build"
depstrict_manifest '[dependencies.foo]
git = "https://example.invalid/foo"
tag = "v1.0.0"
rev = "0123456789abcdef0123456789abcdef01234567"'
check_fails "both tag and rev rejected" sh -c "cd '$work/depstrict' && '$cast_bin' build"
depstrict_manifest '[dependencies.foo]
git = "https://example.invalid/foo"
tag = "v1.0.0"
sources = ["foo.c"]'
check_fails "partial recipe rejected" sh -c "cd '$work/depstrict' && '$cast_bin' build"

# Update CLI
check_output_contains "help update" "Usage: cast update" "$cast_bin" help update
check_output_contains "update --help" "Usage: cast update" "$cast_bin" update --help
check_fails "update unknown flag rejected" "$cast_bin" update --bogus-flag
check_fails "update extra positional rejected" "$cast_bin" update one two
check_output_contains "build help shows offline" "offline Use only" "$cast_bin" help build

# Generic recipe primitives: platform appends, generated file, depends
case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*) prim_expected=117 ;;
    Darwin) prim_expected=319 ;;
    *) prim_expected=218 ;;
esac
mkdir -p "$work/baselib-src"
printf '#pragma once\nint base_value(void);\n' > "$work/baselib-src/base.h"
printf '#include "base.h"\nint base_value(void) { return 1; }\n' > "$work/baselib-src/base.c"
git init -q "$work/baselib-src"
git_fixture_commit "$work/baselib-src" "base v1"
git -C "$work/baselib-src" tag v1.0.0
git clone -q --bare "$work/baselib-src" "$work/baselib.git"
baselib_rev="$(git -C "$work/baselib.git" rev-parse 'v1.0.0^{commit}')"

mkdir -p "$work/primlib-src"
printf '#pragma once\nint prim_value(void);\n' > "$work/primlib-src/prim.h"
printf '#include "prim.h"\n#include "prim_config.h"\n#include "base.h"\nint prim_platform_bonus(void);\nint prim_value(void) { return base_value() + PRIM_VALUE + PRIM_PLATFORM + prim_platform_bonus(); }\n' > "$work/primlib-src/prim.c"
printf 'int prim_platform_bonus(void) { return 100; }\n' > "$work/primlib-src/plat_windows.c"
printf 'int prim_platform_bonus(void) { return 200; }\n' > "$work/primlib-src/plat_linux.c"
printf 'int prim_platform_bonus(void) { return 300; }\n' > "$work/primlib-src/plat_macos.c"
git init -q "$work/primlib-src"
git_fixture_commit "$work/primlib-src" "prim v1"
git -C "$work/primlib-src" tag v1.0.0
git clone -q --bare "$work/primlib-src" "$work/primlib.git"
git -C "$work/primlib-src" tag v1.1.0
git -C "$work/primlib-src" push -q "$work/primlib.git" HEAD v1.1.0
primlib_rev1="$(git -C "$work/primlib.git" rev-parse 'v1.0.0^{commit}')"
primlib_rev2="$(git -C "$work/primlib.git" rev-parse 'v1.1.0^{commit}')"

mkdir -p "$work/cyclelib-src"
printf 'int cycle_value(void) { return 0; }\n' > "$work/cyclelib-src/cycle.c"
git init -q "$work/cyclelib-src"
git_fixture_commit "$work/cyclelib-src" "cycle"
git -C "$work/cyclelib-src" tag v1.0.0
git clone -q --bare "$work/cyclelib-src" "$work/cyclelib.git"
cyclelib_rev="$(git -C "$work/cyclelib.git" rev-parse 'v1.0.0^{commit}')"

mkdir -p "$work/index-prim/index"
printf 'name = "baselib"\nupstream = "%s"\ngit = "%s"\n\n[[versions]]\nversion = "1.0.0"\ntag = "v1.0.0"\nrev = "%s"\nlang = "c"\nedition = "c99"\ntarget_type = "staticlib"\nsources = ["base.c"]\ninclude_dirs = ["."]\n' "$(winpath "$work/baselib-src")" "$(winpath "$work/baselib.git")" "$baselib_rev" > "$work/index-prim/index/baselib.toml"
prim_entry() {
    printf '[[versions]]\nversion = "%s"\ntag = "%s"\nrev = "%s"\nlang = "c"\nedition = "c99"\ntarget_type = "staticlib"\nsources = ["prim.c"]\ninclude_dirs = ["."]\ndepends = ["baselib"]\npublic_defines = ["PRIM_PUBLIC=5"]\n\n[versions.generate]\nfile = "prim_config.h"\nlines = ["#define PRIM_VALUE 10"]\n\n[versions.platforms.windows]\nsources = ["plat_windows.c"]\ngenerate_lines = ["#define PRIM_PLATFORM 1"]\nlibs = ["ws2_32"]\n\n[versions.platforms.linux]\nsources = ["plat_linux.c"]\ngenerate_lines = ["#define PRIM_PLATFORM 2"]\nlibs = ["m"]\n\n[versions.platforms.macos]\nsources = ["plat_macos.c"]\ngenerate_lines = ["#define PRIM_PLATFORM 3"]\nlibs = ["m"]\n\n' "$1" "$2" "$3"
}
{
    printf 'name = "primlib"\nupstream = "%s"\ngit = "%s"\n\n' "$(winpath "$work/primlib-src")" "$(winpath "$work/primlib.git")"
    prim_entry "1.0.0" "v1.0.0" "$primlib_rev1"
    prim_entry "1.1.0" "v1.1.0" "$primlib_rev2"
} > "$work/index-prim/index/primlib.toml"
for cycle_name in cyclea cycleb; do
    if [ "$cycle_name" = "cyclea" ]; then cycle_other="cycleb"; else cycle_other="cyclea"; fi
    printf 'name = "%s"\nupstream = "%s"\ngit = "%s"\n\n[[versions]]\nversion = "1.0.0"\ntag = "v1.0.0"\nrev = "%s"\nlang = "c"\nedition = "c99"\ntarget_type = "staticlib"\nsources = ["cycle.c"]\ninclude_dirs = ["."]\ndepends = ["%s"]\n' "$cycle_name" "$(winpath "$work/cyclelib-src")" "$(winpath "$work/cyclelib.git")" "$cyclelib_rev" "$cycle_other" > "$work/index-prim/index/$cycle_name.toml"
done
git init -q "$work/index-prim"
git_fixture_commit "$work/index-prim" "prim index"

"$cast_bin" new primapp --c >"$log" 2>&1
printf '#include <stdio.h>\n#include "prim.h"\nint main(void) { printf("prim=%%d\\n", prim_value() + PRIM_PUBLIC); return 0; }\n' > "$work/primapp/src/main.c"
printf '\n[registries]\nprim = "%s"\n\n[dependencies.primlib]\nversion = "1.0.0"\nregistry = "prim"\n' "$(winpath "$work/index-prim")" >> "$work/primapp/Cast.toml"
check_output_contains "platform appends, generated file, and recipe depends build and run" "prim=$prim_expected" sh -c "cd '$work/primapp' && CAST_HOME='$reg_home' '$cast_bin' run"
if grep -q 'name = "baselib"' "$work/primapp/Cast.lock" && grep -q 'name = "primlib"' "$work/primapp/Cast.lock"; then
    pass "lockfile pins transitive recipe dependency"
else
    fail "lockfile pins transitive recipe dependency"
fi
# Recipe-hash-only change: update must accept and rewrite the lock
sed -i.bak 's/recipe_hash = "[0-9a-f]*"/recipe_hash = "0000000000000000"/' "$work/primapp/Cast.lock" && rm -f "$work/primapp/Cast.lock.bak"
check "update accepts recipe-hash-only change" sh -c "cd '$work/primapp' && CAST_HOME='$reg_home' '$cast_bin' update baselib"
if grep -q 'recipe_hash = "0000000000000000"' "$work/primapp/Cast.lock"; then
    fail "update rewrites recipe hash in lock"
else
    pass "update rewrites recipe hash in lock"
fi
check_output_contains "run after recipe hash update" "prim=$prim_expected" sh -c "cd '$work/primapp' && CAST_HOME='$reg_home' '$cast_bin' run"

# Recipe dependency cycle and conflict fail plain
"$cast_bin" new cycleapp --c >"$log" 2>&1
printf '\n[registries]\nprim = "%s"\n\n[dependencies.cyclea]\nversion = "1.0.0"\nregistry = "prim"\n' "$(winpath "$work/index-prim")" >> "$work/cycleapp/Cast.toml"
if (cd "$work/cycleapp" && CAST_HOME="$reg_home" "$cast_bin" build) >"$log" 2>&1; then
    fail "recipe dependency cycle rejected (expected failure, got success)"
elif grep -q "cycle" "$log" && grep -q "cyclea" "$log" && grep -q "cycleb" "$log"; then
    pass "recipe dependency cycle rejected naming both"
else
    fail "recipe dependency cycle rejected naming both"
fi
"$cast_bin" new primconflict --c >"$log" 2>&1
printf '\n[registries]\nprim = "%s"\n\n[dependencies.primlib]\nversion = "1.0.0"\nregistry = "prim"\n\n[dependencies.baselib]\ngit = "%s"\ntag = "v1.0.0"\nlang = "c"\nedition = "c99"\ntarget_type = "staticlib"\nsources = ["base.c"]\ninclude_dirs = ["."]\n' "$(winpath "$work/index-prim")" "$(winpath "$work/baselib.git")" >> "$work/primconflict/Cast.toml"
if (cd "$work/primconflict" && CAST_HOME="$reg_home" "$cast_bin" build) >"$log" 2>&1; then
    fail "recipe dependency conflict rejected (expected failure, got success)"
elif grep -q "conflict" "$log" && grep -q "baselib" "$log"; then
    pass "recipe dependency conflict rejected naming both"
else
    fail "recipe dependency conflict rejected naming both"
fi

# Consumer recipe with generate and platform sections
mkdir -p "$work/genlib-src"
printf '#pragma once\nint gen_value(void);\n' > "$work/genlib-src/gen.h"
printf '#include "gen.h"\n#include "gen_config.h"\nint gen_platform_bonus(void);\nint gen_value(void) { return GEN_VALUE + gen_platform_bonus(); }\n' > "$work/genlib-src/gen.c"
printf 'int gen_platform_bonus(void) { return 1; }\n' > "$work/genlib-src/plat_windows.c"
printf 'int gen_platform_bonus(void) { return 2; }\n' > "$work/genlib-src/plat_linux.c"
printf 'int gen_platform_bonus(void) { return 3; }\n' > "$work/genlib-src/plat_macos.c"
git init -q "$work/genlib-src"
git_fixture_commit "$work/genlib-src" "gen v1"
git -C "$work/genlib-src" tag v1.0.0
git clone -q --bare "$work/genlib-src" "$work/genlib.git"
case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*) gen_expected=41 ;;
    Darwin) gen_expected=43 ;;
    *) gen_expected=42 ;;
esac
"$cast_bin" new genapp --c >"$log" 2>&1
printf '#include <stdio.h>\n#include "gen.h"\nint main(void) { printf("gen=%%d\\n", gen_value()); return 0; }\n' > "$work/genapp/src/main.c"
printf '\n[dependencies.genlib]\ngit = "%s"\ntag = "v1.0.0"\nlang = "c"\nedition = "c99"\ntarget_type = "staticlib"\nsources = ["gen.c"]\ninclude_dirs = ["."]\n\n[dependencies.genlib.generate]\nfile = "gen_config.h"\nlines = ["#define GEN_VALUE 40"]\n\n[dependencies.genlib.platforms.windows]\nsources = ["plat_windows.c"]\n\n[dependencies.genlib.platforms.linux]\nsources = ["plat_linux.c"]\n\n[dependencies.genlib.platforms.macos]\nsources = ["plat_macos.c"]\n' "$(winpath "$work/genlib.git")" >> "$work/genapp/Cast.toml"
check_output_contains "consumer recipe generate and platform sections build and run" "gen=$gen_expected" sh -c "cd '$work/genapp' && CAST_HOME='$reg_home' '$cast_bin' run"
if (cd "$work/genapp" && CAST_HOME="$reg_home" "$cast_bin" build -v) >"$log" 2>&1 && ! grep -q "gen.c" "$log"; then
    pass "unchanged generated file does not force recompile"
else
    fail "unchanged generated file does not force recompile"
fi

# Single-header recipe: the generated file is the implementation source
mkdir -p "$work/singlelib-src"
printf '#pragma once\nint single_value(void);\n#ifdef SINGLE_IMPLEMENTATION\nint single_value(void) { return 7; }\n#endif\n' > "$work/singlelib-src/single.h"
git init -q "$work/singlelib-src"
git_fixture_commit "$work/singlelib-src" "single v1"
git -C "$work/singlelib-src" tag v1.0.0
git clone -q --bare "$work/singlelib-src" "$work/singlelib.git"
"$cast_bin" new singleapp --c >"$log" 2>&1
printf '#include <stdio.h>\n#include "single.h"\nint main(void) { printf("single=%%d\\n", single_value()); return 0; }\n' > "$work/singleapp/src/main.c"
printf '\n[dependencies.singlelib]\ngit = "%s"\ntag = "v1.0.0"\nlang = "c"\nedition = "c99"\ntarget_type = "staticlib"\nsources = ["single.c"]\ninclude_dirs = ["."]\n\n[dependencies.singlelib.generate]\nfile = "single.c"\nlines = ["#define SINGLE_IMPLEMENTATION", "#include \\"single.h\\""]\n' "$(winpath "$work/singlelib.git")" >> "$work/singleapp/Cast.toml"
check_output_contains "single-header generated source builds and runs" "single=7" sh -c "cd '$work/singleapp' && CAST_HOME='$reg_home' '$cast_bin' run"
check_output_contains "single-header generated source checks" "Finished \`dev\` profile" sh -c "cd '$work/singleapp' && CAST_HOME='$reg_home' '$cast_bin' check"
printf 'int shadowed(void) { return 0; }\n' > "$work/singlelib-src/single.c"
git_fixture_commit "$work/singlelib-src" "shadow"
git -C "$work/singlelib-src" tag v1.1.0
git -C "$work/singlelib-src" push -q "$work/singlelib.git" HEAD v1.1.0
sed -i.bak 's/tag = "v1.0.0"/tag = "v1.1.0"/' "$work/singleapp/Cast.toml" && rm -f "$work/singleapp/Cast.toml.bak" "$work/singleapp/Cast.lock"
if (cd "$work/singleapp" && CAST_HOME="$reg_home" "$cast_bin" build) >"$log" 2>&1; then
    fail "generated source shadowing a tree file rejected (expected failure, got success)"
elif grep -q "refusing to shadow" "$log"; then
    pass "generated source shadowing a tree file rejected"
else
    fail "generated source shadowing a tree file rejected"
fi

# Strict recipe subsection rules
depstrict_manifest '[dependencies.foo]
git = "https://example.invalid/foo"
tag = "v1.0.0"
lang = "c"
edition = "c99"
target_type = "staticlib"
sources = ["foo.c"]

[dependencies.foo.platforms.plan9]
libs = ["m"]'
check_fails "unknown platform rejected" sh -c "cd '$work/depstrict' && '$cast_bin' build"
depstrict_manifest '[dependencies.foo]
git = "https://example.invalid/foo"
tag = "v1.0.0"
lang = "c"
edition = "c99"
target_type = "staticlib"
sources = ["foo.c"]

[dependencies.foo.platforms.linux]
bogus = ["m"]'
check_fails "unknown platform key rejected" sh -c "cd '$work/depstrict' && '$cast_bin' build"
depstrict_manifest '[dependencies.foo]
git = "https://example.invalid/foo"
tag = "v1.0.0"
lang = "c"
edition = "c99"
target_type = "staticlib"
sources = ["foo.c"]

[dependencies.foo.generate]
file = "../evil.h"
lines = ["#define X 1"]'
check_fails "generated file path escape rejected" sh -c "cd '$work/depstrict' && '$cast_bin' build"
depstrict_manifest '[dependencies.foo]
git = "https://example.invalid/foo"
tag = "v1.0.0"
lang = "c"
edition = "c99"
target_type = "staticlib"
sources = ["foo.c"]
depends = ["bar"]'
check_fails "depends on git dependency rejected" sh -c "cd '$work/depstrict' && '$cast_bin' build"
depstrict_manifest '[dependencies.foo]
git = "https://example.invalid/foo"
tag = "v1.0.0"
lang = "c"
edition = "c99"
target_type = "staticlib"
sources = ["foo.c"]

[dependencies.foo.platforms.linux]
generate_lines = ["#define X 1"]'
check_fails "platform generate_lines without generate rejected" sh -c "cd '$work/depstrict' && '$cast_bin' build"

# Native platform sections: GUI-shaped library, consumer has zero
# platform config and still builds and links cargo-like.
mkdir -p "$work/guilib/src" "$work/guilib/include"
printf '#pragma once\nint gui_value(void);\n' > "$work/guilib/include/gui.h"
printf '#include "gui.h"\nint gui_backend(void);\nint gui_value(void) { return GUI_PRIVATE + GUI_PLATFORM + gui_backend(); }\n' > "$work/guilib/src/gui.c"
printf 'int gui_backend(void) { return 1; }\n' > "$work/guilib/src/gui_windows.c"
printf '#include <math.h>\n#include <zlib.h>\nint gui_backend(void) { return (int)sqrt(16.0) + (compressBound(0) > 0 ? 1 : 0); }\n' > "$work/guilib/src/gui_linux.c"
printf '#include <math.h>\nint gui_backend(void) { return (int)sqrt(16.0); }\n' > "$work/guilib/src/gui_macos.c"
printf '1 24 "gui.manifest"\n' > "$work/guilib/app.rc"
printf '<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\n<assembly xmlns="urn:schemas-microsoft-com:asm.v1" manifestVersion="1.0">\n  <trustInfo xmlns="urn:schemas-microsoft-com:asm.v3">\n    <security>\n      <requestedPrivileges>\n        <requestedExecutionLevel level="asInvoker" uiAccess="false"/>\n      </requestedPrivileges>\n    </security>\n  </trustInfo>\n</assembly>\n' > "$work/guilib/gui.manifest"
cat > "$work/guilib/Cast.toml" <<'EOF'
[package]
name = "guilib"
version = "0.1.0"
lang = "c"
edition = "c17"
target_type = "staticlib"

[build]
include_dirs = ["include"]
sources = ["src/gui.c"]
defines = ["GUI_PRIVATE=10"]
public_defines = ["GUI_PUBLIC=5"]
resources = ["app.rc"]

[platforms.windows]
sources = ["src/gui_windows.c"]
defines = ["GUI_PLATFORM=1"]
libs = ["user32", "comctl32"]
subsystem = "gui"

[platforms.linux]
sources = ["src/gui_linux.c"]
defines = ["GUI_PLATFORM=2"]
ldflags = ["-lm"]
pkg_config = ["zlib|install with: sudo apt install zlib1g-dev"]

[platforms.macos]
sources = ["src/gui_macos.c"]
defines = ["GUI_PLATFORM=3"]
libs = ["m"]
EOF
"$cast_bin" new guiapp --c >"$log" 2>&1
printf '#include <stdio.h>\n#include "gui.h"\nint main(void) { int value = gui_value() + GUI_PUBLIC; FILE *out = fopen("gui-result.txt", "w"); if (!out) return 1; fprintf(out, "gui=%%d\\n", value); fclose(out); printf("gui=%%d\\n", value); return 0; }\n' > "$work/guiapp/src/main.c"
printf '\n[dependencies]\nguilib = "../guilib"\n' >> "$work/guiapp/Cast.toml"
case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*) gui_expected=17 ;;
    Darwin) gui_expected=22 ;;
    *) gui_expected=22 ;;
esac
# A Windows GUI-subsystem exe has no console, so stdout is not captured
# there. The fixture also writes its result to a file in the app directory.
if (cd "$work/guiapp" && "$cast_bin" run) >"$log" 2>&1 && grep -q "gui=$gui_expected" "$work/guiapp/gui-result.txt"; then
    pass "native platform GUI library builds consumer with no platform config"
else
    cat "$work/guiapp/gui-result.txt" >>"$log" 2>/dev/null || true
    fail "native platform GUI library builds consumer with no platform config"
fi
(cd "$work/guiapp" && "$cast_bin" clean && "$cast_bin" build -v) >"$log" 2>&1
case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*)
        if grep -q -- "-mwindows" "$log" && grep -q "windres" "$log"; then
            pass "gui subsystem and resources reach Windows link"
        else
            fail "gui subsystem and resources reach Windows link"
        fi
        ;;
    *)
        if grep -q "ignoring 1 Windows resource" "$log"; then
            pass "Windows resources skipped with plain note off Windows"
        else
            fail "Windows resources skipped with plain note off Windows"
        fi
        ;;
esac

# Native platform strict rules
native_strict() {
    "$cast_bin" new nativestrict --c >"$log" 2>&1 || true
    rm -rf "$work/nativestrict"
    "$cast_bin" new nativestrict --c >"$log" 2>&1
    printf '\n%s\n' "$1" >> "$work/nativestrict/Cast.toml"
}
native_strict '[platforms.plan9]
libs = ["m"]'
check_fails "native unknown platform rejected" sh -c "cd '$work/nativestrict' && '$cast_bin' build"
native_strict '[platforms.linux]
bogus = ["m"]'
check_fails "native unknown platform key rejected" sh -c "cd '$work/nativestrict' && '$cast_bin' build"
native_strict '[platforms.linux]
subsystem = "banana"'
check_fails "native bad subsystem rejected" sh -c "cd '$work/nativestrict' && '$cast_bin' build"
native_strict '[platforms.windows]
resources = ["app.txt"]'
check_fails "native non-rc resource rejected" sh -c "cd '$work/nativestrict' && '$cast_bin' build"
native_strict '[platforms.linux]
generate_lines = ["#define X 1"]'
check_fails "native generate_lines rejected" sh -c "cd '$work/nativestrict' && '$cast_bin' build"
native_strict '[platforms.linux.profile.debug]
bogus = ["-lm"]'
check_fails "native platform profile unknown key rejected" sh -c "cd '$work/nativestrict' && '$cast_bin' build"
"$cast_bin" new profplat --c >"$log" 2>&1
printf '#include <stdio.h>\nint main(void) { printf("prof=%%d\\n", PROFILE_VALUE); return 0; }\n' > "$work/profplat/src/main.c"
cat >> "$work/profplat/Cast.toml" <<'EOF'

[platforms.windows.profile.debug]
flags = ["-DPROFILE_VALUE=1"]
ldflags = ["-Wl,--stack,8388608"]

[platforms.linux.profile.debug]
flags = ["-DPROFILE_VALUE=2"]
ldflags = ["-lm"]

[platforms.macos.profile.debug]
flags = ["-DPROFILE_VALUE=3"]
ldflags = ["-lm"]

[platforms.windows.profile.release]
flags = ["-DPROFILE_VALUE=11"]

[platforms.linux.profile.release]
flags = ["-DPROFILE_VALUE=12"]

[platforms.macos.profile.release]
flags = ["-DPROFILE_VALUE=13"]
EOF
case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*) prof_debug=1; prof_release=11 ;;
    Darwin) prof_debug=3; prof_release=13 ;;
    *) prof_debug=2; prof_release=12 ;;
esac
check_output_contains "platform profile debug flags build and run" "prof=$prof_debug" sh -c "cd '$work/profplat' && '$cast_bin' run"
check_output_contains "platform profile release flags build and run" "prof=$prof_release" sh -c "cd '$work/profplat' && '$cast_bin' run --release"

# pkg_config install hint shown when package is missing
"$cast_bin" new pkghint --c >"$log" 2>&1
sed -i.bak 's/^pkg_config = \[\]/pkg_config = ["no-such-pkg-xyz|install with: sudo apt install libnope-dev"]/' "$work/pkghint/Cast.toml" && rm -f "$work/pkghint/Cast.toml.bak"
if (cd "$work/pkghint" && "$cast_bin" build) >"$log" 2>&1; then
    fail "missing pkg-config package with hint fails (expected failure, got success)"
elif grep -q "no-such-pkg-xyz" "$log" && grep -q "sudo apt install libnope-dev" "$log"; then
    pass "missing pkg-config package shows install hint"
else
    fail "missing pkg-config package shows install hint"
fi

# Compiler environment: CC respected, MSVC rejected plainly,
# manifest compiler wins over CC.
"$cast_bin" new ccenv --c >"$log" 2>&1
check "CC env compiler builds" sh -c "cd '$work/ccenv' && CC=gcc '$cast_bin' build"
if (cd "$work/ccenv" && CC=cl "$cast_bin" build) >"$log" 2>&1; then
    fail "CC=cl rejected (expected failure, got success)"
elif grep -q "MSVC" "$log"; then
    pass "CC=cl rejected with MSVC message"
else
    fail "CC=cl rejected with MSVC message"
fi
sed -i.bak 's/^compiler = "auto"/compiler = "gcc"/' "$work/ccenv/Cast.toml" && rm -f "$work/ccenv/Cast.toml.bak"
check "manifest compiler wins over CC" sh -c "cd '$work/ccenv' && CC=cl '$cast_bin' build"

# Dynamic library dependency: consumer runs with no loader setup,
# shared library copied next to the executable.
"$cast_bin" new dyndep --c --dylib >"$log" 2>&1
mkdir -p "$work/dyndep/include"
printf '#pragma once\nint dyn_value(void);\n' > "$work/dyndep/include/dyndep.h"
printf '#include "dyndep.h"\nint dyn_value(void) { return 42; }\n' > "$work/dyndep/src/dyndep.c"
rm -f "$work/dyndep/src/lib.c"
ls "$work/dyndep/src" >>"$log" 2>&1
"$cast_bin" new dynapp --c >"$log" 2>&1
printf '#include <stdio.h>\n#include "dyndep.h"\nint main(void) { printf("dyn=%%d\\n", dyn_value()); return 0; }\n' > "$work/dynapp/src/main.c"
printf '\n[dependencies]\ndyndep = "../dyndep"\n' >> "$work/dynapp/Cast.toml"
check_output_contains "dylib dependency consumer runs" "dyn=42" sh -c "cd '$work/dynapp' && '$cast_bin' run"
if [ -f "$work/dynapp/target/debug/$(dylib_name dyndep)" ]; then
    pass "shared library copied next to executable"
else
    fail "shared library copied next to executable"
fi
case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*)
        if [ -f "$work/dyndep/target/debug/libdyndep.dll.a" ]; then
            pass "windows import library generated"
        else
            fail "windows import library generated"
        fi
        ;;
    Linux)
        if command -v readelf >/dev/null 2>&1 && readelf -d "$work/dyndep/target/debug/libdyndep.so" 2>/dev/null | grep -q "SONAME.*libdyndep.so"; then
            pass "linux soname set"
        else
            skip "linux soname set" "readelf not found"
        fi
        ;;
esac

# Concurrent builds sharing one cache and one dependency checkout.
mkdir -p "$work/conclib/src" "$work/conclib/include"
printf '[package]\nname = "conclib"\nversion = "1.0.0"\nlang = "c"\nedition = "c17"\ntarget_type = "staticlib"\n\n[build]\ninclude_dirs = ["include"]\n' > "$work/conclib/Cast.toml"
printf '#pragma once\nint conc_value(void);\n' > "$work/conclib/include/conclib.h"
printf '#include "conclib.h"\nint conc_value(void) { return 7; }\n' > "$work/conclib/src/conclib.c"
(cd "$work/conclib" && git init -q && git config user.email t@t && git config user.name t && git add -A && git commit -qm init && git tag v1.0.0)
for n in concapp1 concapp2; do
    "$cast_bin" new "$n" --c >"$log" 2>&1
    printf '#include <stdio.h>\n#include "conclib.h"\nint main(void) { printf("conc=%%d\\n", conc_value()); return 0; }\n' > "$work/$n/src/main.c"
    printf '\n[dependencies.conclib]\ngit = "%s/conclib"\ntag = "v1.0.0"\n' "$work" >> "$work/$n/Cast.toml"
done
rm -rf "$work/conc-home"
(cd "$work/concapp1" && CAST_HOME="$work/conc-home" "$cast_bin" build >"$work/conc1.log" 2>&1) &
conc_pid1=$!
(cd "$work/concapp2" && CAST_HOME="$work/conc-home" "$cast_bin" build >"$work/conc2.log" 2>&1) &
conc_pid2=$!
conc_ok=1
wait "$conc_pid1" || conc_ok=0
wait "$conc_pid2" || conc_ok=0
if [ "$conc_ok" -eq 1 ]; then
    pass "concurrent builds share cache safely"
else
    cat "$work/conc1.log" "$work/conc2.log" >"$log" 2>/dev/null || true
    fail "concurrent builds share cache safely"
fi
check_output_contains "concurrent consumer runs" "conc=7" sh -c "cd '$work/concapp1' && CAST_HOME='$work/conc-home' '$cast_bin' run"

# Atomic writes leave no temp files behind.
if find "$work" -name "*.cast-tmp-*" | grep -q .; then
    fail "no atomic temp files left behind"
else
    pass "no atomic temp files left behind"
fi

# Unicode and long paths. Compiler arguments must be relative so
# the MinGW assembler never sees the non-ASCII project directory,
# and the scaffolded package name must be ASCII for binutils.
mkdir -p "$work/ünïcode-プロジェクト"
check "unicode path init" sh -c "cd '$work/ünïcode-プロジェクト' && '$cast_bin' init --c"
check_output_contains "unicode path runs" "Hello, World!" sh -c "cd '$work/ünïcode-プロジェクト' && '$cast_bin' run"
# Force a real compile for the verbose capture. Touching the source
# is not enough on Windows, where same-second timestamps can make
# the build a no-op with no Running lines to assert on.
(cd "$work/ünïcode-プロジェクト" && "$cast_bin" clean) >"$log" 2>&1
if (cd "$work/ünïcode-プロジェクト" && "$cast_bin" build -v) >"$log" 2>&1 \
    && grep "Running" "$log" | grep -q "src/main.c" && ! grep "Running" "$log" | grep -q "ünïcode"; then
    pass "unicode path compiler args relative"
else
    fail "unicode path compiler args relative"
fi
if (cd "$work/ünïcode-プロジェクト" && "$cast_bin" build -v) >"$log" 2>&1 \
    && ! grep -q "Running" "$log"; then
    pass "unicode path incremental no-op"
else
    fail "unicode path incremental no-op"
fi
long_dir="$work"
i=0
while [ "$i" -lt 10 ]; do
    long_dir="$long_dir/aaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
    i=$((i + 1))
done
mkdir -p "$long_dir"
case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*)
        # The MSYS2 shell cannot start a native program from a
        # working directory over 260 characters; that failure is
        # the shell's, before Cast runs. Launch through PowerShell
        # instead, which sets a real Win32 working directory, so
        # Cast's longPathAware manifest is what gets proven. The
        # launcher is a script file in the short work directory:
        # an encoded command would need iconv to build UTF-16LE
        # base64, and MSYS2 CI images do not ship iconv. The UTF-8
        # BOM makes Windows PowerShell read the script as UTF-8.
        #
        # PowerShell itself is not longPathAware, so starting
        # cast.exe from the plain long directory fails with
        # "The directory name is invalid" on runners where the
        # LongPathsEnabled policy is off, before Cast runs. The
        # extended-length \\?\ form of the same directory bypasses
        # MAX_PATH for the working directory, so probe with that
        # first, then the plain form, and only skip when both are
        # refused by policy. The probe creates nothing, so the
        # init below runs exactly once, in whichever form worked.
        # cygpath -w on a path over MAX_PATH already returns the
        # extended-length form (\\?\D:\...), so strip any existing
        # extended prefix before classifying: drive paths take
        # \\?\D:\..., true UNC paths take \\?\UNC\server\share.
        # The plain form is the stripped path. Both forms come
        # back single-quote escaped for the PowerShell script.
        win_long_paths() {
            case "$1" in
                '\\?\UNC\'*)
                    win_plain="\\\\${1#'\\?\UNC\'}"
                    win_ext="$1"
                    ;;
                '\\?\'*)
                    win_plain="${1#'\\?\'}"
                    win_ext="$1"
                    ;;
                '\\'*)
                    win_plain="$1"
                    win_ext="\\\\?\\UNC\\${1#'\\'}"
                    ;;
                [A-Za-z]:\\*)
                    win_plain="$1"
                    win_ext="\\\\?\\$1"
                    ;;
                *)
                    win_plain="$1"
                    win_ext="$1"
                    ;;
            esac
            printf '%s\n%s\n' \
                "$(printf '%s' "$win_plain" | sed "s/'/''/g")" \
                "$(printf '%s' "$win_ext" | sed "s/'/''/g")"
        }
        win_long_raw="$(cygpath -w "$long_dir")"
        win_long_dir="$(win_long_paths "$win_long_raw" | sed -n '1p')"
        win_long_ext="$(win_long_paths "$win_long_raw" | sed -n '2p')"
        win_cast_bin="$(cygpath -w "$cast_bin" | sed "s/'/''/g")"
        long_ps_mode=ext
        long_ps() {
            case "$long_ps_mode" in
                ext) ps_dir="$win_long_ext" ;;
                *) ps_dir="$win_long_dir" ;;
            esac
            # SetCurrentDirectory sets the Win32 working directory
            # directly; the PowerShell file-system provider does
            # not accept extended-length paths reliably.
            printf '\357\273\277$ErrorActionPreference = %s; [System.IO.Directory]::SetCurrentDirectory(%s); & %s %s; exit $LASTEXITCODE\n' \
                "'Stop'" "'$ps_dir'" "'$win_cast_bin'" "$1" >"$work/long-path.ps1"
            powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass \
                -File "$(cygpath -w "$work/long-path.ps1")"
        }
        long_blocked=0
        if long_ps "--version" >"$log" 2>&1; then
            long_ps_mode=ext
        elif grep -qiE "too long|long path|directory name is invalid" "$log"; then
            cp "$log" "$work/long-path-ext.log"
            long_ps_mode=plain
            if long_ps "--version" >"$log" 2>&1; then
                long_ps_mode=plain
            elif grep -qiE "too long|long path|directory name is invalid" "$log"; then
                long_blocked=1
            else
                cat "$work/long-path-ext.log" >>"$log"
                long_blocked=2
            fi
        else
            long_blocked=2
        fi
        if [ "$long_blocked" -eq 0 ]; then
            if long_ps "init --c" >"$log" 2>&1; then
                pass "long path init"
                if long_ps "run" >"$log" 2>&1 && grep -q "Hello, World!" "$log"; then
                    pass "long path runs"
                elif grep -qiE "too long|long path|directory name is invalid" "$log"; then
                    skip "long path runs" "runner policy blocks long working directories"
                else
                    fail "long path runs"
                fi
            elif grep -qiE "too long|long path|directory name is invalid" "$log"; then
                skip "long path init" "runner policy blocks long working directories"
                skip "long path runs" "runner policy blocks long working directories"
            else
                fail "long path init"
                fail "long path runs"
            fi
        elif [ "$long_blocked" -eq 1 ]; then
            skip "long path init" "runner policy blocks long working directories"
            skip "long path runs" "runner policy blocks long working directories"
        else
            fail "long path init"
            fail "long path runs"
        fi
        ;;
    *)
        check "long path init" sh -c "cd '$long_dir' && '$cast_bin' init --c"
        check_output_contains "long path runs" "Hello, World!" sh -c "cd '$long_dir' && '$cast_bin' run"
        ;;
esac


# Self update against a fake local release, plus cache cleaning.
check_output_contains "help self" "Usage: cast self update" "$cast_bin" help self
check_output_contains "self update --help" "Usage: cast self update" "$cast_bin" self update --help
check_fails "self without subcommand rejected" "$cast_bin" self
check_fails "self unknown subcommand rejected" "$cast_bin" self frobnicate
check_fails "self update extra argument rejected" "$cast_bin" self update extra
check_fails "clean cache and all conflict rejected" sh -c "cd '$work/styleapp' && '$cast_bin' clean --cache --all"

mkdir -p "$work/cleanhome/cache/index" "$work/styleapp/target"
printf 'cached\n' > "$work/cleanhome/cache/index/entry"
printf 'keep\n' > "$work/cleanhome/keep.txt"
printf 'built\n' > "$work/styleapp/target/artifact"
check_output_contains "clean --cache removes cache only" "from cache" sh -c "cd '$work' && CAST_HOME='$(winpath "$work/cleanhome")' '$cast_bin' clean --cache"
if [ ! -e "$work/cleanhome/cache" ] && [ -f "$work/cleanhome/keep.txt" ] && [ -f "$work/styleapp/target/artifact" ]; then
    pass "clean --cache leaves project target and CAST_HOME files"
else
    fail "clean --cache leaves project target and CAST_HOME files"
fi
mkdir -p "$work/cleanhome/cache/git"
printf 'cached\n' > "$work/cleanhome/cache/git/entry"
(cd "$work/styleapp" && CAST_HOME="$(winpath "$work/cleanhome")" "$cast_bin" clean --all) >"$log" 2>&1
if [ ! -e "$work/cleanhome/cache" ] && [ ! -e "$work/styleapp/target" ] && grep -q 'from cache' "$log"; then
    pass "clean --all removes target and cache"
else
    fail "clean --all removes target and cache"
fi

self_exe="$(exe_name cast)"
mkdir -p "$work/selfbase/v0.1.0-beta.2" "$work/selfstage" "$work/selfbin"
printf '#include <stdio.h>\nint main(void) { printf("cast 0.1.0-beta.2\\ncommit: fake\\nhost: fake\\nprofile: release\\n"); return 0; }\n' > "$work/selfstage/fake.c"
"${CC:-gcc}" "$work/selfstage/fake.c" -o "$work/selfstage/$self_exe" >"$log" 2>&1
printf 'fake readme\n' > "$work/selfstage/README.md"
printf 'fake license\n' > "$work/selfstage/LICENSE"
case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*)
        self_asset="cast-x86_64-pc-windows-gnu.zip"
        (cd "$work/selfstage" && zip -q "$work/selfbase/v0.1.0-beta.2/$self_asset" "$self_exe" README.md LICENSE)
        ;;
    *)
        self_asset="cast-x86_64-unknown-linux-gnu.tar.gz"
        tar -czf "$work/selfbase/v0.1.0-beta.2/$self_asset" -C "$work/selfstage" "$self_exe" README.md LICENSE
        ;;
esac
if command -v sha256sum >/dev/null 2>&1; then
    self_sum="$(sha256sum "$work/selfbase/v0.1.0-beta.2/$self_asset" | awk '{print $1}')"
else
    self_sum="$(shasum -a 256 "$work/selfbase/v0.1.0-beta.2/$self_asset" | awk '{print $1}')"
fi
printf '%s  %s\n' "$self_sum" "$self_asset" > "$work/selfbase/v0.1.0-beta.2/SHA256SUMS.txt"
printf '%s\n' '[{"tag_name":"v0.1.0-beta.3","draft":true,"prerelease":true},{"tag_name":"v0.1.0-beta.2","draft":false,"prerelease":true},{"tag_name":"v0.1.0-beta.1","draft":false,"prerelease":true}]' > "$work/selfbase/releases.json"
self_base_path="$(winpath "$work/selfbase")"
case "$self_base_path" in
    /*) self_base_url="file://$self_base_path" ;;
    *) self_base_url="file:///$self_base_path" ;;
esac
cp "$cast_bin" "$work/selfbin/$self_exe"
check_output_contains "self update --check reports available" "Available cast v0.1.0-beta.2" sh -c "CAST_SELF_UPDATE_BASE='$self_base_url' '$work/selfbin/$self_exe' self update --check"
if "$work/selfbin/$self_exe" --version | grep -q 'cast 0.1.0-beta.1'; then
    pass "self update --check leaves binary alone"
else
    fail "self update --check leaves binary alone"
fi
mkdir -p "$work/selfbad/v0.1.0-beta.2"
cp "$work/selfbase/releases.json" "$work/selfbad/releases.json"
cp "$work/selfbase/v0.1.0-beta.2/$self_asset" "$work/selfbad/v0.1.0-beta.2/$self_asset"
printf '%064d  %s\n' 0 "$self_asset" > "$work/selfbad/v0.1.0-beta.2/SHA256SUMS.txt"
self_bad_path="$(winpath "$work/selfbad")"
case "$self_bad_path" in
    /*) self_bad_url="file://$self_bad_path" ;;
    *) self_bad_url="file:///$self_bad_path" ;;
esac
if CAST_SELF_UPDATE_BASE="$self_bad_url" "$work/selfbin/$self_exe" self update >"$log" 2>&1; then
    fail "self update checksum mismatch refused (expected failure, got success)"
elif grep -q 'checksum mismatch' "$log" && "$work/selfbin/$self_exe" --version | grep -q 'cast 0.1.0-beta.1'; then
    pass "self update checksum mismatch refused"
else
    fail "self update checksum mismatch refused"
fi
CAST_SELF_UPDATE_BASE="$self_base_url" "$work/selfbin/$self_exe" self update >"$log" 2>&1
if grep -q 'Checking for updates' "$log" && grep -q 'Downloading cast v0.1.0-beta.2' "$log" && grep -q 'Installing cast v0.1.0-beta.2' "$log" && grep -q 'Finished cast updated to v0.1.0-beta.2' "$log" && "$work/selfbin/$self_exe" --version | grep -q 'cast 0.1.0-beta.2'; then
    pass "self update replaces binary from fake release"
else
    fail "self update replaces binary from fake release"
fi
case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*)
        # The fake binary has no cleanup; the .old file proves the
        # rename-aside happened. Real cast removes it next run.
        if [ -f "$work/selfbin/$self_exe.old" ]; then
            pass "self update renames running exe aside on Windows"
        else
            fail "self update renames running exe aside on Windows"
        fi
        ;;
esac
printf '%s\n' '[{"tag_name":"v0.1.0-beta.1","draft":false,"prerelease":true}]' > "$work/selfbase/releases.json"
check_output_contains "self update up to date" "cast is up to date" sh -c "CAST_SELF_UPDATE_BASE='$self_base_url' '$cast_bin' self update --check"

# Ctrl+C during parallel compile: children die, partial objects are
# removed, exit code is 130. POSIX signal delivery only; the Windows
# console handler is cross-compiled but needs a real console.
case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*|Darwin)
        skip "ctrl+c interrupts parallel build" "signal delivery needs POSIX shell"
        ;;
    *)
        "$cast_bin" new sigapp --c >"$log" 2>&1
        for i in 1 2 3 4; do
            printf 'int sig_%s(void) { return %s; }\n' "$i" "$i" > "$work/sigapp/src/sig$i.c"
        done
        printf '#!/bin/sh\nfor a in "$@"; do if [ "$a" = "-c" ]; then sleep 5; fi; done\nexec gcc "$@"\n' > "$work/slow-gcc.sh"
        chmod +x "$work/slow-gcc.sh"
        sed -i.bak "s|^compiler = \"auto\"|compiler = \"$work/slow-gcc.sh\"|" "$work/sigapp/Cast.toml" && rm -f "$work/sigapp/Cast.toml.bak"
        (cd "$work/sigapp" && exec "$cast_bin" build -j2) >"$log" 2>&1 &
        sig_pid=$!
        sleep 1
        kill -INT "$sig_pid" 2>/dev/null || true
        sig_code=0
        wait "$sig_pid" || sig_code=$?
        if [ "$sig_code" -eq 130 ] && grep -qi "interrupted" "$log"; then
            pass "ctrl+c interrupts parallel build with 130"
        else
            echo "exit code $sig_code" >>"$log"
            fail "ctrl+c interrupts parallel build with 130"
        fi
        if find "$work/sigapp/target" -name "*.o" 2>/dev/null | grep -q .; then
            fail "partial objects removed after interrupt"
        else
            pass "partial objects removed after interrupt"
        fi
        ;;
esac


echo ""
echo "matrix: $passed passed, $skipped skipped, $failed failed"
if [ "$failed" -ne 0 ]; then
    exit 1
fi
