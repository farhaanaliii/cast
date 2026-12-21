# C binary
check_cast "new C project" new chello --c
check_out_in "run C project" "Hello, World!" chello run
check_in "release build" chello build --release
check_file "release artifact exists" "$work/chello/target/release/$(exe_name chello)"

# C++ binary
check_cast "new C++ project" new cpphello --cpp
check_out_in "run C++ project" "Hello, World!" cpphello run

# init
mkdir -p "$work/inited"
check_in "init project" inited init --c
check_out_in "run inited project" "Hello, World!" inited run

# Libraries
check_cast "new static library" new statlib --c --lib
check_in "build static library" statlib build
check_file "static library artifact exists" "$work/statlib/target/debug/$(static_lib_name statlib)"

check_cast "new dynamic library" new dynlib --c --dylib
check_in "build dynamic library" dynlib build
check_file "dynamic library artifact exists" "$work/dynlib/target/debug/$(dylib_name dynlib)"

# Test command
mkdir -p "$work/chello/tests"
putf "$work/chello/tests/t1.c" 'int main(void) { return 0; }\n'
putf "$work/chello/tests/t2.c" 'int main(void) { return 0; }\n'
check_out_in "test command passes" "2 passed; 0 failed" chello test -j2
putf "$work/chello/tests/t2.c" 'int main(void) { return 1; }\n'
check_fails_in "test command reports failure" chello test
putf "$work/chello/tests/t2.c" 'int main(void) { return 0; }\n'

# Check command
check_in "check passes" chello check -j2
putf "$work/chello/src/broken.c" 'int broken( {\n'
check_fails_in "check fails on broken code" chello check
rm "$work/chello/src/broken.c"
check_in "check passes again after broken removed" chello check
check_cmd_greps "warm check is incremental no-op" "check prepare" "0/" -- cast_in chello check -v
sed_file "$work/chello/Cast.toml" 's/version = "0.1.0"/version = "0.1.1"/'
check_cmd_greps "version-only edit keeps warm check no-op" "0/" -- cast_in chello check -v
sed_file "$work/chello/Cast.toml" 's/version = "0.1.1"/version = "0.1.0"/'

# compile_commands.json: generated at the root on check/build with
# exact compiler arguments, gitignored in scaffolds.
check_file "compile_commands generated" "$work/chello/compile_commands.json"
check_output_contains "compile_commands has arguments" '"arguments"' grep '"arguments"' "$work/chello/compile_commands.json"
check_output_contains "compile_commands has std flag" '"-std=c17"' grep '"-std=c17"' "$work/chello/compile_commands.json"
check_output_contains "compile_commands has include dir" 'Iinclude' grep 'Iinclude' "$work/chello/compile_commands.json"
check_output_contains "scaffold gitignores compile_commands" 'compile_commands.json' grep -x 'compile_commands.json' "$work/chello/.gitignore"
rm "$work/chello/compile_commands.json"
check_in "build regenerates compile_commands" chello build
check_file "compile_commands regenerated" "$work/chello/compile_commands.json"

# Link error hint for known Windows API symbols
new_app linkhint --c
putf "$work/linkhint/src/main.c" 'unsigned long GetFileVersionInfoSizeW(const void *, unsigned long *);\nint main(void) { unsigned long h = 0; return (int)GetFileVersionInfoSizeW(0, &h); }\n'
check_fails_greps "link hint names version lib" 'libs = \["version"\]' -- cast_in linkhint build

# Format
if command -v clang-format >/dev/null 2>&1; then
    check_in "fmt formats" chello fmt
    check_in "fmt --check passes after fmt" chello fmt --check
else
    skip "fmt formats" "clang-format not found"
    skip "fmt --check passes after fmt" "clang-format not found"
    check_fails_in "fmt fails plain without clang-format" chello fmt --check
fi

# Clean
check_in "clean removes target" chello clean
check_no_dir "target directory removed" "$work/chello/target"
check_in "clean again is ok" chello clean

# Info
check_out_in "info --json package" '"package_name": "chello"' chello info --json
check_out_in "info --json dependencies key" '"dependencies"' chello info --json
check_out_in "info --json pkg_config key" '"pkg_config"' chello info --json

# Incremental builds
new_app incr --c
putf "$work/incr/include/a.h" '#pragma once\n#define VALUE 1\n'
putf "$work/incr/src/main.c" '#include <stdio.h>\n#include "a.h"\nint main(void) { printf("%%d\\n", VALUE); return 0; }\n'
putf "$work/incr/src/other.c" 'int other(void) { return 2; }\n'
check_in "incremental first build" incr build -j2
cast_in incr build -v >"$log" 2>&1
check_compiles "incremental no-op compiles nothing" 0
sleep 1
touch "$work/incr/include/a.h"
cast_in incr build -v >"$log" 2>&1
check_compiles "header touch recompiles only dependents" 1 'main\.c'
sed_file "$work/incr/Cast.toml" 's/"-Wall"/"-Wall", "-DCAST_MATRIX=1"/'
cast_in incr build -v >"$log" 2>&1
check_compiles "flag change recompiles all sources" 2
main_dep="$(echo "$work"/incr/target/debug/deps/src_main.c-*.o.d)"
other_dep="$(echo "$work"/incr/target/debug/deps/src_other.c-*.o.d)"
putf "$main_dep" 'C:\\proj\\target\\debug\\deps\\main.c.o: src/main.c include\\a.h\ninclude\\a.h:\n'
putf "$other_dep" 'C:\\proj\\target\\debug\\deps\\other.c.o: src/other.c\n'
putf "$work/incr/include\\a.h" '#pragma once\n#define VALUE 1\n'
sleep 1
touch "${main_dep%.d}" "${other_dep%.d}"
cast_in incr build -v >"$log" 2>&1
check_compiles "windows depfile target parses" 0
sleep 1
check_output_contains "verbose shows compiler command" "Running" sh -c "cd '$work/incr' && touch src/main.c && '$cast_bin' build -v"

# Strict CLI
check_fails_in "unknown flag rejected" incr build --bogus-flag
check_fails_cast "unknown subcommand rejected" frobnicate
check_fails_cast "extra positional rejected" new one two
check_fails_cast "unknown global flag rejected" --bogus
check_out "help build" "Usage: cast build" help build
check_out "build --help" "Usage: cast build" build --help
check_fails_cast "help unknown rejected" help frobnicate
check_fails_cast "conflicting scaffold flags rejected" new conflict --c --cpp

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
if grep -qE '^     Removed [0-9]+ files, [0-9.]+ (B|KiB|MiB) total$' "$work/style.err"; then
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
check_out "version output" "cast 0.1.0-beta.3" --version
"$cast_bin" --version >"$work/version.out" 2>"$work/version.err"
if grep -qE '^cast 0\.1\.0-beta\.3$' "$work/version.out" && grep -qE '^commit: ([0-9a-fA-F]{7,64}|unknown)$' "$work/version.out" && grep -qE '^host: .+$' "$work/version.out" && grep -qE '^profile: (debug|release)$' "$work/version.out" && [ ! -s "$work/version.err" ]; then
    pass "version detailed lines"
else
    cat "$work/version.out" "$work/version.err" >"$log"; fail "version detailed lines"
fi
[ "$("$cast_bin" -V)" = "$("$cast_bin" --version)" ]
verdict "version -V matches --version" $?
# CAST_BUILD_COMMIT from the environment becomes a define.
new_app commitapp --c
putf "$work/commitapp/src/main.c" '#include <stdio.h>\n#ifndef CAST_BUILD_COMMIT\n#define CAST_BUILD_COMMIT "unknown"\n#endif\nint main(void) { printf("commit=%%s\\n", CAST_BUILD_COMMIT); return 0; }\n'
check_out_env_in "CAST_BUILD_COMMIT env define" "commit=0123456789abcdef0123456789abcdef01234567" commitapp CAST_BUILD_COMMIT=0123456789abcdef0123456789abcdef01234567 run
check_out_env_in "CAST_BUILD_COMMIT fingerprint moves" "commit=89abcdef0123456789abcdef0123456789abcdef" commitapp CAST_BUILD_COMMIT=89abcdef0123456789abcdef0123456789abcdef run
check_out_env_in "CAST_BUILD_COMMIT invalid is unknown" "commit=unknown" commitapp CAST_BUILD_COMMIT=not-a-hash run

# Jobs
for i in 1 2 3 4 5 6 7 8; do
    putf "$work/incr/src/f$i.c" 'int f%s(void) { return %s; }\n' "$i" "$i"
done
check "parallel build -j4" sh -c "cd '$work/incr' && '$cast_bin' clean >/dev/null && '$cast_bin' build -j4"
check "sequential build -j1" sh -c "cd '$work/incr' && '$cast_bin' clean >/dev/null && '$cast_bin' build -j1"
check_fails_in "jobs zero rejected" incr build -j0
check_fails_in "jobs non-numeric rejected" incr build --jobs=abc

# Run arguments
new_app argapp --c
putf "$work/argapp/src/main.c" '#include <stdio.h>\nint main(int argc, char **argv) { printf("arg=%%s\\n", argc > 1 ? argv[1] : "none"); return 0; }\n'
check_out_in "run passes arguments after --" "arg=hello" argapp run -- hello

# Local path dependencies, transitive
new_app base --c --lib
new_app mid --c --lib
new_app depapp --c
putf "$work/base/include/base.h" '#ifndef BASE_H\n#define BASE_H\nint base_value(void);\n#endif\n'
putf "$work/base/src/lib.c" '#include "base.h"\nint base_value(void) { return 20; }\n'
putf "$work/mid/include/mid.h" '#ifndef MID_H\n#define MID_H\nint mid_value(void);\n#endif\n'
putf "$work/mid/src/lib.c" '#include "mid.h"\n#include "base.h"\nint mid_value(void) { return base_value() + 22; }\n'
path_dep mid base base
main_printing depapp mid.h value mid_value
path_dep depapp mid mid
check_out_in "transitive path dependency runs" "value=42" depapp run
check_in "check with path dependency" depapp check

path_dep base depapp depapp
check_fails_in "dependency cycle rejected" depapp build

new_app missingdep --c
path_dep missingdep nope nope
check_fails_in "missing dependency rejected" missingdep build

# System library
new_app syslib --c
putf "$work/syslib/src/main.c" '#include <stdio.h>\n#include <math.h>\nint main(void) { printf("sqrt=%%.0f\\n", sqrt(16.0)); return 0; }\n'
sed_file "$work/syslib/Cast.toml" 's/^libs = \[\]/libs = ["m"]/'
check_out_in "system library links" "sqrt=4" syslib run

# pkg-config
if command -v pkg-config >/dev/null 2>&1 && pkg-config --modversion zlib >/dev/null 2>&1; then
    new_app pkgapp --c
    putf "$work/pkgapp/src/main.c" '#include <stdio.h>\n#include <zlib.h>\nint main(void) { printf("zlib=%%s\\n", zlibVersion()); return 0; }\n'
    sed_file "$work/pkgapp/Cast.toml" 's/^pkg_config = \[\]/pkg_config = ["zlib"]/'
    check_out_in "pkg-config package links" "zlib=" pkgapp run
else
    skip "pkg-config package links" "pkg-config or zlib not found"
fi

new_app pkgmissing --c
sed_file "$work/pkgmissing/Cast.toml" 's/^pkg_config = \[\]/pkg_config = ["no-such-pkg-xyz"]/'
check_fails_in "missing pkg-config package rejected" pkgmissing build

# Strict manifest validation
new_app strictapp --c
putf "$work/strictapp/Cast.toml" '[package]\nname = "strictapp"\nversion = "0.1.0"\nlang = "c"\nedition = "c17"\ntarget_type = "bin"\n'
check_in "minimal manifest builds" strictapp build
putf "$work/strictapp/Cast.toml" '[package\nname = \n'
check_fails_in "malformed manifest rejected" strictapp build
putf "$work/strictapp/Cast.toml" '[package]\nname = 42\nversion = "0.1.0"\nlang = "c"\nedition = "c17"\ntarget_type = "bin"\n'
check_fails_in "wrong manifest value type rejected" strictapp build
putf "$work/strictapp/Cast.toml" '[package]\nname = "strictapp"\nversion = "0.1.0"\nlang = "c"\nedition = "c17"\ntarget_type = "bin"\nnme = "strictapp"\n'
check_fails_in "unknown manifest key rejected" strictapp build
putf "$work/strictapp/Cast.toml" '[package]\nname = "strictapp"\nversion = "0.1.0"\nlang = "c"\nedition = "c17"\ntarget_type = "bin"\n[packge]\nname = "strictapp"\n'
check_fails_in "unknown manifest section rejected" strictapp build
putf "$work/strictapp/Cast.toml" '[package]\nversion = "0.1.0"\nlang = "c"\nedition = "c17"\ntarget_type = "bin"\n'
check_fails_in "missing required manifest field rejected" strictapp build
putf "$work/strictapp/Cast.toml" '[package]\nname = "strictapp"\nversion = "0.1.0"\nlang = "rust"\nedition = "c17"\ntarget_type = "bin"\n'
check_fails_in "invalid manifest lang rejected" strictapp build
putf "$work/strictapp/Cast.toml" '[package]\nname = "strictapp"\nversion = "0.1.0"\nlang = "c"\nedition = "c17"\ntarget_type = "executable"\n'
check_fails_in "invalid manifest target_type rejected" strictapp build
putf "$work/strictapp/Cast.toml" '[package]\nname = "strictapp"\nname = "other"\nversion = "0.1.0"\nlang = "c"\nedition = "c17"\ntarget_type = "bin"\n'
check_fails_in "duplicate manifest key rejected" strictapp build

# Source selection
new_app selapp --c
putf "$work/selapp/src/main.c" '#include <stdio.h>\nint main(void) { printf("sel=ok\\n"); return 0; }\n'
putf "$work/selapp/src/skip.c" 'this is not C at all ;;;\n'
sel_manifest() {
    putf "$work/selapp/Cast.toml" '[package]\nname = "selapp"\nversion = "0.1.0"\nlang = "c"\nedition = "c17"\ntarget_type = "bin"\n[build]\n%s\n' "$1"
}
sel_manifest 'sources = ["src/main.c"]'
check_out_in "sources exact list ignores unlisted broken file" "sel=ok" selapp run
sel_manifest 'exclude = ["src/skip.c"]'
check_in "exclude exact file drops it" selapp build
mkdir -p "$work/selapp/src/gen"
putf "$work/selapp/src/gen/bad.c" 'also not C ;;;\n'
sel_manifest 'exclude = ["src/skip.c", "src/gen"]'
check_in "exclude directory prefix drops subtree" selapp build
sel_manifest 'sources = ["src/main.c"]
exclude = ["src/skip.c"]'
check_fails_in "sources plus exclude rejected" selapp build
sel_manifest 'sources = ["src/nope.c"]'
check_fails_greps "missing source rejected with path named" "src/nope.c" -- cast_in selapp build
sel_manifest 'sources = ["src/main.c", "./src/main.c"]'
check_fails_in "duplicate source rejected" selapp build
sel_manifest 'exclude = ["src/nope"]'
check_fails_in "exclude matching nothing rejected" selapp build
sel_manifest 'sources = ["/tmp/abs.c"]'
check_fails_in "absolute source path rejected" selapp build
sel_manifest 'sources = ["../outside.c"]'
check_fails_in "dotdot source path rejected" selapp build
mkdir -p "$work/selapp/src/a" "$work/selapp/src/a_b"
putf "$work/selapp/src/a/b_c.c" 'int b_c_value(void) { return 1; }\n'
putf "$work/selapp/src/a_b/c.c" 'int c_value(void) { return 2; }\n'
putf "$work/selapp/src/main.c" '#include <stdio.h>\nint b_c_value(void);\nint c_value(void);\nint main(void) { printf("collision=%%d\\n", b_c_value() + c_value()); return 0; }\n'
sel_manifest 'sources = ["src/main.c", "src/a/b_c.c", "src/a_b/c.c"]'
check_out_in "object name collision case links" "collision=3" selapp run
check_cmd_greps "info lists resolved sources only" "src/main.c" --not "skip.c" -- cast_in selapp info --json

