# Generic recipe primitives: platform appends, generated file, depends
prim_expected="$(platform_value 117 319 218)"
value_lib baselib-src base 1
git_repo "$work/baselib-src" "base v1" v1.0.0 "$work/baselib.git"
baselib_rev="$(git -C "$work/baselib.git" rev-parse 'v1.0.0^{commit}')"

mkdir -p "$work/primlib-src"
putf "$work/primlib-src/prim.h" '#pragma once\nint prim_value(void);\n'
putf "$work/primlib-src/prim.c" '#include "prim.h"\n#include "prim_config.h"\n#include "base.h"\nint prim_platform_bonus(void);\nint prim_value(void) { return base_value() + PRIM_VALUE + PRIM_PLATFORM + prim_platform_bonus(); }\n'
putf "$work/primlib-src/plat_windows.c" 'int prim_platform_bonus(void) { return 100; }\n'
putf "$work/primlib-src/plat_linux.c" 'int prim_platform_bonus(void) { return 200; }\n'
putf "$work/primlib-src/plat_macos.c" 'int prim_platform_bonus(void) { return 300; }\n'
git_repo "$work/primlib-src" "prim v1" v1.0.0 "$work/primlib.git"
git -C "$work/primlib-src" tag v1.1.0
git -C "$work/primlib-src" push -q "$work/primlib.git" HEAD v1.1.0
primlib_rev1="$(git -C "$work/primlib.git" rev-parse 'v1.0.0^{commit}')"
primlib_rev2="$(git -C "$work/primlib.git" rev-parse 'v1.1.0^{commit}')"

mkdir -p "$work/cyclelib-src"
putf "$work/cyclelib-src/cycle.c" 'int cycle_value(void) { return 0; }\n'
git_repo "$work/cyclelib-src" "cycle" v1.0.0 "$work/cyclelib.git"
cyclelib_rev="$(git -C "$work/cyclelib.git" rev-parse 'v1.0.0^{commit}')"

mkdir -p "$work/index-prim/index"
putf "$work/index-prim/index/baselib.toml" 'name = "baselib"\nupstream = "%s"\ngit = "%s"\n\n[[versions]]\nversion = "1.0.0"\ntag = "v1.0.0"\nrev = "%s"\nlang = "c"\nedition = "c99"\ntarget_type = "staticlib"\nsources = ["base.c"]\ninclude_dirs = ["."]\n' "$(winpath "$work/baselib-src")" "$(winpath "$work/baselib.git")" "$baselib_rev"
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
    putf "$work/index-prim/index/$cycle_name.toml" 'name = "%s"\nupstream = "%s"\ngit = "%s"\n\n[[versions]]\nversion = "1.0.0"\ntag = "v1.0.0"\nrev = "%s"\nlang = "c"\nedition = "c99"\ntarget_type = "staticlib"\nsources = ["cycle.c"]\ninclude_dirs = ["."]\ndepends = ["%s"]\n' "$cycle_name" "$(winpath "$work/cyclelib-src")" "$(winpath "$work/cyclelib.git")" "$cyclelib_rev" "$cycle_other"
done
git init -q "$work/index-prim"
git_fixture_commit "$work/index-prim" "prim index"

new_app primapp --c
putf "$work/primapp/src/main.c" '#include <stdio.h>\n#include "prim.h"\nint main(void) { printf("prim=%%d\\n", prim_value() + PRIM_PUBLIC); return 0; }\n'
addf "$work/primapp/Cast.toml" '\n[registries]\nprim = "%s"\n\n[dependencies.primlib]\nversion = "1.0.0"\nregistry = "prim"\n' "$(winpath "$work/index-prim")"
check_out_home "platform appends, generated file, and recipe depends build and run" "prim=$prim_expected" primapp run
check_greps "lockfile pins transitive recipe dependency" "$work/primapp/Cast.lock" 'name = "baselib"' 'name = "primlib"'
# Recipe-hash-only change at the same pin: build syncs the lock
# like Cargo, no cast update needed. Both entries are zeroed, so
# both count in the Locking line.
sed_file "$work/primapp/Cast.lock" 's/recipe_hash = "[0-9a-f]*"/recipe_hash = "0000000000000000"/g'
check_cmd_greps "build auto-syncs recipe hash changes" "Locking 2 packages" "prim=$prim_expected" -- cast_home_in primapp run
check_greps "auto-sync rewrites recipe hashes in lock" "$work/primapp/Cast.lock" --not 'recipe_hash = "0000000000000000"'
cast_home_in primapp build >"$log" 2>&1 && ! grep -q "Locking" "$log"
verdict "warm build after recipe hash sync shows no Locking" $?
# A transitive entry missing from the lock is pinned again on
# build, without moving the existing primlib pin.
awk 'BEGIN { RS = ""; ORS = "\n\n" } !/name = "baselib"/' "$work/primapp/Cast.lock" > "$work/primapp.lock.tmp"
mv "$work/primapp.lock.tmp" "$work/primapp/Cast.lock"
check_cmd_greps "build auto-locks missing transitive entry" "Locking 1 package" "Updating \`prim\` index" "prim=$prim_expected" -- cast_home_in primapp run
check_greps "auto-locked transitive entry keeps parent pin" "$work/primapp/Cast.lock" \
    'name = "baselib"' "rev = \"$baselib_rev\"" 'name = "primlib"' 'version = "1.0.0"' "rev = \"$primlib_rev1\""

# Recipe dependency cycle and conflict fail plain
new_app cycleapp --c
addf "$work/cycleapp/Cast.toml" '\n[registries]\nprim = "%s"\n\n[dependencies.cyclea]\nversion = "1.0.0"\nregistry = "prim"\n' "$(winpath "$work/index-prim")"
check_fails_greps "recipe dependency cycle rejected naming both" "cycle" "cyclea" "cycleb" -- cast_home_in cycleapp build
new_app primconflict --c
addf "$work/primconflict/Cast.toml" '\n[registries]\nprim = "%s"\n\n[dependencies.primlib]\nversion = "1.0.0"\nregistry = "prim"\n\n[dependencies.baselib]\ngit = "%s"\ntag = "v1.0.0"\nlang = "c"\nedition = "c99"\ntarget_type = "staticlib"\nsources = ["base.c"]\ninclude_dirs = ["."]\n' "$(winpath "$work/index-prim")" "$(winpath "$work/baselib.git")"
check_fails_greps "recipe dependency conflict rejected naming both" "conflict" "baselib" -- cast_home_in primconflict build

# Consumer recipe with generate and platform sections
mkdir -p "$work/genlib-src"
putf "$work/genlib-src/gen.h" '#pragma once\nint gen_value(void);\n'
putf "$work/genlib-src/gen.c" '#include "gen.h"\n#include "gen_config.h"\nint gen_platform_bonus(void);\nint gen_value(void) { return GEN_VALUE + gen_platform_bonus(); }\n'
putf "$work/genlib-src/plat_windows.c" 'int gen_platform_bonus(void) { return 1; }\n'
putf "$work/genlib-src/plat_linux.c" 'int gen_platform_bonus(void) { return 2; }\n'
putf "$work/genlib-src/plat_macos.c" 'int gen_platform_bonus(void) { return 3; }\n'
git_repo "$work/genlib-src" "gen v1" v1.0.0 "$work/genlib.git"
gen_expected="$(platform_value 41 43 42)"
new_app genapp --c
main_printing genapp gen.h gen gen_value
git_recipe_dep genapp genlib "$(winpath "$work/genlib.git")" 'tag = "v1.0.0"' gen.c '\n[dependencies.genlib.generate]\nfile = "gen_config.h"\nlines = ["#define GEN_VALUE 40"]\n\n[dependencies.genlib.platforms.windows]\nsources = ["plat_windows.c"]\n\n[dependencies.genlib.platforms.linux]\nsources = ["plat_linux.c"]\n\n[dependencies.genlib.platforms.macos]\nsources = ["plat_macos.c"]\n'
check_out_home "consumer recipe generate and platform sections build and run" "gen=$gen_expected" genapp run
check_cmd_greps "unchanged generated file does not force recompile" --not "gen.c" -- cast_home_in genapp build -v

# Single-header recipe: the generated file is the implementation source
mkdir -p "$work/singlelib-src"
putf "$work/singlelib-src/single.h" '#pragma once\nint single_value(void);\n#ifdef SINGLE_IMPLEMENTATION\nint single_value(void) { return 7; }\n#endif\n'
git_repo "$work/singlelib-src" "single v1" v1.0.0 "$work/singlelib.git"
new_app singleapp --c
main_printing singleapp single.h single single_value
git_recipe_dep singleapp singlelib "$(winpath "$work/singlelib.git")" 'tag = "v1.0.0"' single.c '\n[dependencies.singlelib.generate]\nfile = "single.c"\nlines = ["#define SINGLE_IMPLEMENTATION", "#include \\"single.h\\""]\n'
check_out_home "single-header generated source builds and runs" "single=7" singleapp run
check_out_home "single-header generated source checks" "Finished \`dev\` profile" singleapp check
putf "$work/singlelib-src/single.c" 'int shadowed(void) { return 0; }\n'
git_fixture_commit "$work/singlelib-src" "shadow"
git -C "$work/singlelib-src" tag v1.1.0
git -C "$work/singlelib-src" push -q "$work/singlelib.git" HEAD v1.1.0
sed_file "$work/singleapp/Cast.toml" 's/tag = "v1.0.0"/tag = "v1.1.0"/'
rm -f "$work/singleapp/Cast.lock"
check_fails_greps "generated source shadowing a tree file rejected" "refusing to shadow" -- cast_home_in singleapp build

# Strict recipe subsection rules
depstrict_recipe() {
    depstrict_manifest "[dependencies.foo]
git = \"https://example.invalid/foo\"
tag = \"v1.0.0\"
lang = \"c\"
edition = \"c99\"
target_type = \"staticlib\"
sources = [\"foo.c\"]$1"
}
depstrict_recipe '

[dependencies.foo.platforms.plan9]
libs = ["m"]'
check_fails_in "unknown platform rejected" depstrict build
depstrict_recipe '

[dependencies.foo.platforms.linux]
bogus = ["m"]'
check_fails_in "unknown platform key rejected" depstrict build
depstrict_recipe '

[dependencies.foo.generate]
file = "../evil.h"
lines = ["#define X 1"]'
check_fails_in "generated file path escape rejected" depstrict build
depstrict_recipe '
depends = ["bar"]'
check_fails_in "depends on git dependency rejected" depstrict build
depstrict_recipe '

[dependencies.foo.platforms.linux]
generate_lines = ["#define X 1"]'
check_fails_in "platform generate_lines without generate rejected" depstrict build

# Native platform sections: GUI-shaped library, consumer has zero
# platform config and still builds and links cargo-like.
mkdir -p "$work/guilib/src" "$work/guilib/include"
putf "$work/guilib/include/gui.h" '#pragma once\nint gui_value(void);\n'
putf "$work/guilib/src/gui.c" '#include "gui.h"\nint gui_backend(void);\nint gui_value(void) { return GUI_PRIVATE + GUI_PLATFORM + gui_backend(); }\n'
putf "$work/guilib/src/gui_windows.c" 'int gui_backend(void) { return 1; }\n'
putf "$work/guilib/src/gui_linux.c" '#include <math.h>\n#include <zlib.h>\nint gui_backend(void) { return (int)sqrt(16.0) + (compressBound(0) > 0 ? 1 : 0); }\n'
putf "$work/guilib/src/gui_macos.c" '#include <math.h>\nint gui_backend(void) { return (int)sqrt(16.0); }\n'
putf "$work/guilib/app.rc" '1 24 "gui.manifest"\n'
putf "$work/guilib/gui.manifest" '<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\n<assembly xmlns="urn:schemas-microsoft-com:asm.v1" manifestVersion="1.0">\n  <trustInfo xmlns="urn:schemas-microsoft-com:asm.v3">\n    <security>\n      <requestedPrivileges>\n        <requestedExecutionLevel level="asInvoker" uiAccess="false"/>\n      </requestedPrivileges>\n    </security>\n  </trustInfo>\n</assembly>\n'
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
new_app guiapp --c
putf "$work/guiapp/src/main.c" '#include <stdio.h>\n#include "gui.h"\nint main(void) { int value = gui_value() + GUI_PUBLIC; FILE *out = fopen("gui-result.txt", "w"); if (!out) return 1; fprintf(out, "gui=%%d\\n", value); fclose(out); printf("gui=%%d\\n", value); return 0; }\n'
path_dep guiapp guilib guilib
gui_expected="$(platform_value 17 22 22)"
# A Windows GUI-subsystem exe has no console, so stdout is not captured
# there. The fixture also writes its result to a file in the app directory.
if cast_in guiapp run >"$log" 2>&1 && grep -q "gui=$gui_expected" "$work/guiapp/gui-result.txt"; then
    pass "native platform GUI library builds consumer with no platform config"
else
    cat "$work/guiapp/gui-result.txt" >>"$log" 2>/dev/null || true
    fail "native platform GUI library builds consumer with no platform config"
fi
(cd "$work/guiapp" && "$cast_bin" clean && "$cast_bin" build -v) >"$log" 2>&1
case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*)
        grep -q -- "-mwindows" "$log" && grep -q "windres" "$log"
        verdict "gui subsystem and resources reach Windows link" $?
        ;;
    *)
        grep -q "ignoring 1 Windows resource" "$log"
        verdict "Windows resources skipped with plain note off Windows" $?
        ;;
esac

# Native platform strict rules
native_strict() {
    new_app nativestrict --c || true
    rm -rf "$work/nativestrict"
    new_app nativestrict --c
    addf "$work/nativestrict/Cast.toml" '\n%s\n' "$1"
}
native_strict '[platforms.plan9]
libs = ["m"]'
check_fails_in "native unknown platform rejected" nativestrict build
native_strict '[platforms.linux]
bogus = ["m"]'
check_fails_in "native unknown platform key rejected" nativestrict build
native_strict '[platforms.linux]
subsystem = "banana"'
check_fails_in "native bad subsystem rejected" nativestrict build
native_strict '[platforms.windows]
resources = ["app.txt"]'
check_fails_in "native non-rc resource rejected" nativestrict build
native_strict '[platforms.linux]
generate_lines = ["#define X 1"]'
check_fails_in "native generate_lines rejected" nativestrict build
native_strict '[platforms.linux.profile.debug]
bogus = ["-lm"]'
check_fails_in "native platform profile unknown key rejected" nativestrict build
new_app profplat --c
putf "$work/profplat/src/main.c" '#include <stdio.h>\nint main(void) { printf("prof=%%d\\n", PROFILE_VALUE); return 0; }\n'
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
prof_debug="$(platform_value 1 3 2)"
prof_release="$(platform_value 11 13 12)"
check_out_in "platform profile debug flags build and run" "prof=$prof_debug" profplat run
check_out_in "platform profile release flags build and run" "prof=$prof_release" profplat run --release

# pkg_config install hint shown when package is missing
new_app pkghint --c
sed_file "$work/pkghint/Cast.toml" 's/^pkg_config = \[\]/pkg_config = ["no-such-pkg-xyz|install with: sudo apt install libnope-dev"]/'
check_fails_greps "missing pkg-config package shows install hint" "no-such-pkg-xyz" "sudo apt install libnope-dev" -- cast_in pkghint build

# Compiler environment: CC respected, MSVC rejected plainly,
# manifest compiler wins over CC.
new_app ccenv --c
check_env_in "CC env compiler builds" ccenv CC=gcc build
check_fails_greps "CC=cl rejected with MSVC message" "MSVC" -- cast_env_in ccenv CC=cl build
sed_file "$work/ccenv/Cast.toml" 's/^compiler = "auto"/compiler = "gcc"/'
check_env_in "manifest compiler wins over CC" ccenv CC=cl build

# Dynamic library dependency: consumer runs with no loader setup,
# shared library copied next to the executable.
new_app dyndep --c --dylib
mkdir -p "$work/dyndep/include"
putf "$work/dyndep/include/dyndep.h" '#pragma once\nint dyn_value(void);\n'
putf "$work/dyndep/src/dyndep.c" '#include "dyndep.h"\nint dyn_value(void) { return 42; }\n'
rm -f "$work/dyndep/src/lib.c"
ls "$work/dyndep/src" >>"$log" 2>&1
new_app dynapp --c
main_printing dynapp dyndep.h dyn dyn_value
path_dep dynapp dyndep dyndep
check_out_in "dylib dependency consumer runs" "dyn=42" dynapp run
check_file "shared library copied next to executable" "$work/dynapp/target/debug/$(dylib_name dyndep)"
case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*)
        [ -f "$work/dyndep/target/debug/libdyndep.dll.a" ]
        verdict "windows import library generated" $?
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
putf "$work/conclib/Cast.toml" '[package]\nname = "conclib"\nversion = "1.0.0"\nlang = "c"\nedition = "c17"\ntarget_type = "staticlib"\n\n[build]\ninclude_dirs = ["include"]\n'
putf "$work/conclib/include/conclib.h" '#pragma once\nint conc_value(void);\n'
putf "$work/conclib/src/conclib.c" '#include "conclib.h"\nint conc_value(void) { return 7; }\n'
(cd "$work/conclib" && git init -q && git config user.email t@t && git config user.name t && git add -A && git commit -qm init && git tag v1.0.0)
for n in concapp1 concapp2; do
    new_app "$n" --c
    putf "$work/$n/src/main.c" '#include <stdio.h>\n#include "conclib.h"\nint main(void) { printf("conc=%%d\\n", conc_value()); return 0; }\n'
    addf "$work/$n/Cast.toml" '\n[dependencies.conclib]\ngit = "%s/conclib"\ntag = "v1.0.0"\n' "$work"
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
! find "$work" -name "*.cast-tmp-*" | grep -q .
verdict "no atomic temp files left behind" $?

# Unicode and long paths. Compiler arguments must be relative so
# the MinGW assembler never sees the non-ASCII project directory,
# and the scaffolded package name must be ASCII for binutils.
mkdir -p "$work/ünïcode-プロジェクト"
check_in "unicode path init" ünïcode-プロジェクト init --c
check_out_in "unicode path runs" "Hello, World!" ünïcode-プロジェクト run
# Force a real compile for the verbose capture. Touching the source
# is not enough on Windows, where same-second timestamps can make
# the build a no-op with no Running lines to assert on.
cast_in ünïcode-プロジェクト clean >"$log" 2>&1
if cast_in ünïcode-プロジェクト build -v >"$log" 2>&1 \
    && grep "Running" "$log" | grep -q "src/main.c" && ! grep "Running" "$log" | grep -q "ünïcode"; then
    pass "unicode path compiler args relative"
else
    fail "unicode path compiler args relative"
fi
if cast_in ünïcode-プロジェクト build -v >"$log" 2>&1 \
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

