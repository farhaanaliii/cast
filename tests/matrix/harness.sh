# Shared harness for the matrix areas in tests/matrix/. Sourced by
# tests/matrix.sh; areas run in order and share one work directory,
# so later areas may use fixtures earlier areas created.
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

# verdict NAME STATUS: pass when STATUS is 0, fail otherwise.
verdict() {
    if [ "$2" -eq 0 ]; then pass "$1"; else fail "$1"; fi
}

check() {
    name="$1"; shift
    if "$@" >"$log" 2>&1; then pass "$name"; else fail "$name"; fi
}

check_fails() {
    name="$1"; shift
    if "$@" >"$log" 2>&1; then
        fail "$name (expected failure, got success)"
    else
        pass "$name"
    fi
}

check_output_contains() {
    name="$1"; pattern="$2"; shift 2
    if "$@" >"$log" 2>&1 && grep -q -- "$pattern" "$log"; then
        pass "$name"
    else
        fail "$name"
    fi
}

# Run cast in a work subdirectory, with or without the shared
# registry cache home. The *_in / *_home check forms wrap these.
cast_in() {
    dir="$1"; shift
    (cd "$work/$dir" && "$cast_bin" "$@")
}

cast_home_in() {
    dir="$1"; shift
    (cd "$work/$dir" && CAST_HOME="$reg_home" "$cast_bin" "$@")
}

# cast_home_value_in HOME DIR ARGS...: cast_in with a given CAST_HOME.
cast_home_value_in() {
    home_value="$1"; dir="$2"; shift 2
    (cd "$work/$dir" && CAST_HOME="$home_value" "$cast_bin" "$@")
}

# cast_env_in DIR NAME=VALUE ARGS...: cast_in with one env var set.
cast_env_in() {
    dir="$1"; env_pair="$2"; shift 2
    (cd "$work/$dir" && env "$env_pair" "$cast_bin" "$@")
}

check_cast() { name="$1"; shift; check "$name" "$cast_bin" "$@"; }
check_fails_cast() { name="$1"; shift; check_fails "$name" "$cast_bin" "$@"; }
check_out() { name="$1"; pattern="$2"; shift 2; check_output_contains "$name" "$pattern" "$cast_bin" "$@"; }
check_in() { name="$1"; dir="$2"; shift 2; check "$name" cast_in "$dir" "$@"; }
check_home() { name="$1"; dir="$2"; shift 2; check "$name" cast_home_in "$dir" "$@"; }
check_fails_in() { name="$1"; dir="$2"; shift 2; check_fails "$name" cast_in "$dir" "$@"; }
check_fails_home() { name="$1"; dir="$2"; shift 2; check_fails "$name" cast_home_in "$dir" "$@"; }
check_out_in() { name="$1"; pattern="$2"; dir="$3"; shift 3; check_output_contains "$name" "$pattern" cast_in "$dir" "$@"; }
check_out_home() { name="$1"; pattern="$2"; dir="$3"; shift 3; check_output_contains "$name" "$pattern" cast_home_in "$dir" "$@"; }
check_env_in() { name="$1"; dir="$2"; env_pair="$3"; shift 3; check "$name" cast_env_in "$dir" "$env_pair" "$@"; }
check_out_env_in() { name="$1"; pattern="$2"; dir="$3"; env_pair="$4"; shift 4; check_output_contains "$name" "$pattern" cast_env_in "$dir" "$env_pair" "$@"; }

# check_compiles NAME COUNT [PATTERN]: the last verbose build log
# compiled exactly COUNT sources, and mentions PATTERN when given.
check_compiles() {
    count="$(grep -c ' -c ' "$log" || true)"
    if [ "$count" = "$2" ] && { [ -z "${3:-}" ] || grep -q -- "$3" "$log"; }; then
        pass "$1"
    else
        fail "$1 (compiled $count)"
    fi
}

# file_url PATH: file:// URL for a local path on any platform.
file_url() {
    case "$1" in
        /*) echo "file://$1" ;;
        *) echo "file:///$1" ;;
    esac
}

sha256_of() {
    if command -v sha256sum >/dev/null 2>&1; then
        sha256sum "$1" | awk '{print $1}'
    else
        shasum -a 256 "$1" | awk '{print $1}'
    fi
}

# make_zip_archive OUTPUT DIR FILE...: create a zip holding FILEs
# from DIR at the archive root. Windows runners do not guarantee
# zip or python3 on the MSYS2 path, so prefer PowerShell there;
# elsewhere use the first Python launcher that exists, then zip.
make_zip_archive() {
    zip_output="$1"; zip_dir="$2"; shift 2
    case "$(uname -s)" in
        MINGW*|MSYS*|CYGWIN*)
            ps_cmd=""
            for ps_candidate in powershell.exe pwsh.exe pwsh \
                /c/Windows/System32/WindowsPowerShell/v1.0/powershell.exe; do
                if command -v "$ps_candidate" >/dev/null 2>&1 || [ -x "$ps_candidate" ]; then
                    ps_cmd="$ps_candidate"
                    break
                fi
            done
            if [ -n "$ps_cmd" ]; then
                CAST_ZIP_DIR="$(winpath "$zip_dir")" \
                CAST_ZIP_OUTPUT="$(winpath "$zip_output")" \
                CAST_ZIP_FILES="$(printf '%s\n' "$@")" \
                "$ps_cmd" -NoProfile -NonInteractive -Command \
                    '$files = $env:CAST_ZIP_FILES -split "`n" | ForEach-Object { Join-Path $env:CAST_ZIP_DIR $_ }; Compress-Archive -LiteralPath $files -DestinationPath $env:CAST_ZIP_OUTPUT -Force'
                return
            fi
            ;;
    esac
    for py_cmd in python3 python; do
        if command -v "$py_cmd" >/dev/null 2>&1; then
            (cd "$zip_dir" && "$py_cmd" -m zipfile -c "$zip_output" "$@")
            return
        fi
    done
    if command -v py >/dev/null 2>&1; then
        (cd "$zip_dir" && py -3 -m zipfile -c "$zip_output" "$@")
        return
    fi
    if command -v zip >/dev/null 2>&1; then
        (cd "$zip_dir" && zip -q "$zip_output" "$@")
        return
    fi
    echo "error: no PowerShell, Python, or zip found to build $zip_output" >&2
    return 1
}

# check_greps NAME FILE [--not] PATTERN...: every pattern before
# --not must match FILE, every pattern after it must not.
check_greps() {
    name="$1"; file="$2"; shift 2
    ok=0; negate=0
    for pattern in "$@"; do
        if [ "$pattern" = "--not" ]; then negate=1; continue; fi
        if [ "$negate" -eq 0 ]; then
            grep -q -- "$pattern" "$file" || ok=1
        else
            grep -q -- "$pattern" "$file" && ok=1
        fi
    done
    verdict "$name" "$ok"
}

# check_cmd_greps NAME PATTERN... [--not PATTERN...] -- CMD...
# CMD must succeed and its output must match / not match.
check_cmd_greps() {
    name="$1"; shift
    has=(); has_not=(); negate=0
    while [ "$1" != "--" ]; do
        if [ "$1" = "--not" ]; then negate=1
        elif [ "$negate" -eq 0 ]; then has+=("$1")
        else has_not+=("$1"); fi
        shift
    done
    shift
    if ! "$@" >"$log" 2>&1; then fail "$name"; return; fi
    ok=0
    for pattern in ${has[@]+"${has[@]}"}; do grep -q -- "$pattern" "$log" || ok=1; done
    for pattern in ${has_not[@]+"${has_not[@]}"}; do grep -q -- "$pattern" "$log" && ok=1; done
    verdict "$name" "$ok"
}

# check_fails_greps NAME [--nofile FILE] PATTERN... -- CMD...
# CMD must fail, its output must match every pattern, and FILE
# (when given) must not exist afterwards.
check_fails_greps() {
    name="$1"; shift
    nofile=""
    if [ "$1" = "--nofile" ]; then nofile="$2"; shift 2; fi
    patterns=()
    while [ "$1" != "--" ]; do patterns+=("$1"); shift; done
    shift
    if "$@" >"$log" 2>&1; then
        fail "$name (expected failure, got success)"
        return
    fi
    ok=0
    for pattern in ${patterns[@]+"${patterns[@]}"}; do grep -q -- "$pattern" "$log" || ok=1; done
    if [ -n "$nofile" ] && [ -f "$nofile" ]; then ok=1; fi
    verdict "$name" "$ok"
}

check_file() { if [ -f "$2" ]; then pass "$1"; else fail "$1"; fi; }
check_no_dir() { if [ ! -d "$2" ]; then pass "$1"; else fail "$1"; fi; }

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

# platform_value WINDOWS MACOS LINUX
platform_value() {
    case "$(uname -s)" in
        MINGW*|MSYS*|CYGWIN*) echo "$1" ;;
        Darwin) echo "$2" ;;
        *) echo "$3" ;;
    esac
}

winpath() {
    if command -v cygpath >/dev/null 2>&1; then
        cygpath -m "$1"
    else
        echo "$1"
    fi
}

reg_home="$(winpath "$work/cast-home")"

# Fixture writers. putf/addf take a printf format plus arguments.
putf() { file="$1"; shift; printf "$@" > "$file"; }
addf() { file="$1"; shift; printf "$@" >> "$file"; }
sed_file() { sed -i.bak "$2" "$1" && rm -f "$1.bak"; }
new_app() { "$cast_bin" new "$@" >"$log" 2>&1; }

# value_lib DIR NAME VALUE: DIR/NAME.h + DIR/NAME.c exporting
# int NAME_value(void) returning VALUE.
value_lib() {
    mkdir -p "$work/$1"
    putf "$work/$1/$2.h" '#pragma once\nint %s_value(void);\n' "$2"
    putf "$work/$1/$2.c" '#include "%s.h"\nint %s_value(void) { return %s; }\n' "$2" "$2" "$3"
}

# main_printing APP HEADER LABEL FUNC: APP/src/main.c prints
# "LABEL=<FUNC()>" including HEADER.
main_printing() {
    putf "$work/$1/src/main.c" '#include <stdio.h>\n#include "%s"\nint main(void) { printf("%s=%%d\\n", %s()); return 0; }\n' "$2" "$3" "$4"
}

# path_dep APP DEP DIR: append a path dependency on ../DIR.
path_dep() {
    addf "$work/$1/Cast.toml" '\n[dependencies]\n%s = "../%s"\n' "$2" "$3"
}

# git_recipe_dep APP DEP URL PIN-LINE SOURCE [EXTRA-TOML]
# Append a standard C99 staticlib git recipe dependency; PIN-LINE
# is a tag or rev line, EXTRA-TOML any further recipe sections as
# printf-escaped text (%b expands its \n sequences).
git_recipe_dep() {
    app="$1"; dep="$2"; url="$3"; pin="$4"; source="$5"; extra="${6:-}"
    addf "$work/$app/Cast.toml" '\n[dependencies.%s]\ngit = "%s"\n%s\nlang = "c"\nedition = "c99"\ntarget_type = "staticlib"\nsources = ["%s"]\ninclude_dirs = ["."]\n%b' \
        "$dep" "$url" "$pin" "$source" "$extra"
}

git_fixture_commit() {
    git -C "$1" add -A >"$log" 2>&1
    git -C "$1" -c user.name=Cast -c user.email=cast@example.com commit -q -m "$2" >"$log" 2>&1
}

# git_repo DIR MESSAGE TAG BARE: init, commit, tag (empty TAG
# skips tagging), and clone bare to BARE.
git_repo() {
    git init -q "$1"
    git_fixture_commit "$1" "$2"
    if [ -n "$3" ]; then git -C "$1" tag "$3"; fi
    git clone -q --bare "$1" "$4"
}

# index_fixture DIR NAME UPSTREAM GIT LINE...: a registry index
# repo holding index/NAME.toml with the given entry lines.
index_fixture() {
    fixture_dir="$1"; fixture_name="$2"; fixture_upstream="$3"; fixture_git="$4"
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

# std_entry VERSION SOURCE PIN-LINE...: the standard C99 staticlib
# [[versions]] entry; PIN-LINEs are tag/rev lines in file order.
std_entry() {
    entry_version="$1"; entry_source="$2"; shift 2
    printf '[[versions]]\nversion = "%s"\n' "$entry_version"
    for entry_pin in "$@"; do printf '%s\n' "$entry_pin"; done
    printf 'lang = "c"\nedition = "c99"\ntarget_type = "staticlib"\nsources = ["%s"]\ninclude_dirs = ["."]\n' "$entry_source"
}

# registry_app APP DEP VERSION REGISTRY INDEX MAIN-C
registry_app() {
    "$cast_bin" new "$1" --c >"$log" 2>&1
    printf '%s\n' "$6" > "$work/$1/src/main.c"
    printf '\n[registries]\n%s = "%s"\n\n[dependencies.%s]\nversion = "%s"\nregistry = "%s"\n' \
        "$4" "$(winpath "$5")" "$2" "$3" "$4" >> "$work/$1/Cast.toml"
}

rev_main='#include <stdio.h>
#include "rev.h"
int main(void) { printf("rev=%d\n", rev_value()); return 0; }'
bar_main='#include <stdio.h>
#include "bar.h"
int main(void) { printf("bar=%d\n", bar_value()); return 0; }'
nat_main='#include <stdio.h>
#include "natlib.h"
int main(void) { printf("nat=%d\n", nat_value()); return 0; }'
tag_main='#include <stdio.h>
#include "tag.h"
int main(void) { printf("tag=%d\n", tag_value()); return 0; }'
fetch_main='#include <stdio.h>
#include "fetch.h"
int main(void) { printf("fetch=%d\n", fetch_value()); return 0; }'

cd "$work"
