# Self update against a fake local release, plus cache cleaning.
check_out "help self" "Usage: cast self update" help self
check_out "self update --help" "Usage: cast self update" self update --help
check_fails_cast "self without subcommand rejected" self
check_fails_cast "self unknown subcommand rejected" self frobnicate
check_fails_cast "self update extra argument rejected" self update extra
check_fails_in "clean cache and all conflict rejected" styleapp clean --cache --all

mkdir -p "$work/cleanhome/cache/index" "$work/styleapp/target"
putf "$work/cleanhome/cache/index/entry" 'cached\n'
# Git pack files are read-only; Windows refuses to delete them
# until the read-only bit is cleared.
chmod 444 "$work/cleanhome/cache/index/entry"
putf "$work/cleanhome/keep.txt" 'keep\n'
putf "$work/styleapp/target/artifact" 'built\n'
check_output_contains "clean --cache removes cache only" "from cache" sh -c "cd '$work' && CAST_HOME='$(winpath "$work/cleanhome")' '$cast_bin' clean --cache"
[ ! -e "$work/cleanhome/cache" ] && [ -f "$work/cleanhome/keep.txt" ] && [ -f "$work/styleapp/target/artifact" ]
verdict "clean --cache leaves project target and CAST_HOME files" $?
mkdir -p "$work/cleanhome/cache/git"
putf "$work/cleanhome/cache/git/entry" 'cached\n'
(cd "$work/styleapp" && CAST_HOME="$(winpath "$work/cleanhome")" "$cast_bin" clean --all) >"$log" 2>&1
[ ! -e "$work/cleanhome/cache" ] && [ ! -e "$work/styleapp/target" ] && grep -q 'from cache' "$log"
verdict "clean --all removes target and cache" $?

self_exe="$(exe_name cast)"
mkdir -p "$work/selfbase/v0.1.0-beta.3" "$work/selfstage" "$work/selfbin"
putf "$work/selfstage/fake.c" '#include <stdio.h>\nint main(void) { printf("cast 0.1.0-beta.3\\ncommit: fake\\nhost: fake\\nprofile: release\\n"); return 0; }\n'
"${CC:-gcc}" "$work/selfstage/fake.c" -o "$work/selfstage/$self_exe" >"$log" 2>&1
putf "$work/selfstage/README.md" 'fake readme\n'
putf "$work/selfstage/LICENSE" 'fake license\n'
case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*)
        self_asset="cast-x86_64-pc-windows-gnu.zip"
        make_zip_archive "$work/selfbase/v0.1.0-beta.3/$self_asset" "$work/selfstage" "$self_exe" README.md LICENSE >"$log" 2>&1 || { cat "$log"; exit 1; }
        ;;
    *)
        self_asset="cast-x86_64-unknown-linux-gnu.tar.gz"
        tar -czf "$work/selfbase/v0.1.0-beta.3/$self_asset" -C "$work/selfstage" "$self_exe" README.md LICENSE
        ;;
esac
self_sum="$(sha256_of "$work/selfbase/v0.1.0-beta.3/$self_asset")"
putf "$work/selfbase/v0.1.0-beta.3/SHA256SUMS.txt" '%s  %s\n' "$self_sum" "$self_asset"
printf 'aaaa\trefs/tags/v0.1.0-beta.3\nbbbb\trefs/tags/v0.1.0-beta.2\ncccc\trefs/tags/nightly\n' > "$work/selfbase/tags.txt"
self_base_url="$(file_url "$(winpath "$work/selfbase")")"
cp "$cast_bin" "$work/selfbin/$self_exe"
check_output_contains "self update --check reports available" "Available cast v0.1.0-beta.3" sh -c "CAST_SELF_UPDATE_BASE='$self_base_url' '$work/selfbin/$self_exe' self update --check"
"$work/selfbin/$self_exe" --version | grep -q 'cast 0.1.0-beta.2'
verdict "self update --check leaves binary alone" $?
mkdir -p "$work/selfbad/v0.1.0-beta.3"
cp "$work/selfbase/tags.txt" "$work/selfbad/tags.txt"
cp "$work/selfbase/v0.1.0-beta.3/$self_asset" "$work/selfbad/v0.1.0-beta.3/$self_asset"
putf "$work/selfbad/v0.1.0-beta.3/SHA256SUMS.txt" '%064d  %s\n' 0 "$self_asset"
self_bad_url="$(file_url "$(winpath "$work/selfbad")")"
if CAST_SELF_UPDATE_BASE="$self_bad_url" "$work/selfbin/$self_exe" self update >"$log" 2>&1; then
    fail "self update checksum mismatch refused (expected failure, got success)"
elif grep -q 'checksum mismatch' "$log" && "$work/selfbin/$self_exe" --version | grep -q 'cast 0.1.0-beta.2'; then
    pass "self update checksum mismatch refused"
else
    fail "self update checksum mismatch refused"
fi
CAST_SELF_UPDATE_BASE="$self_base_url" "$work/selfbin/$self_exe" self update >"$log" 2>&1
grep -q 'Checking for updates' "$log" && grep -q 'Downloading cast v0.1.0-beta.3' "$log" && grep -q 'Installing cast v0.1.0-beta.3' "$log" && grep -q 'Finished cast updated to v0.1.0-beta.3' "$log" && "$work/selfbin/$self_exe" --version | grep -q 'cast 0.1.0-beta.3'
verdict "self update replaces binary from fake release" $?
case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*)
        # The fake binary has no cleanup; the .old file proves the
        # rename-aside happened. Real cast removes it next run.
        [ -f "$work/selfbin/$self_exe.old" ]
        verdict "self update renames running exe aside on Windows" $?
        ;;
esac
printf 'bbbb\trefs/tags/v0.1.0-beta.2\n' > "$work/selfbase/tags.txt"
check_fails_greps "self update http base rejected" "only https URLs are allowed" -- sh -c "CAST_SELF_UPDATE_BASE='http://example.com/releases' '$cast_bin' self update --check"
check_output_contains "self update up to date" "cast is up to date" sh -c "CAST_SELF_UPDATE_BASE='$self_base_url' '$cast_bin' self update --check"

# Ctrl+C during parallel compile: children die, partial objects are
# removed, exit code is 130. POSIX signal delivery only; the Windows
# console handler is cross-compiled but needs a real console.
case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*|Darwin)
        skip "ctrl+c interrupts parallel build" "signal delivery needs POSIX shell"
        ;;
    *)
        new_app sigapp --c
        for i in 1 2 3 4; do
            putf "$work/sigapp/src/sig$i.c" 'int sig_%s(void) { return %s; }\n' "$i" "$i"
        done
        putf "$work/slow-gcc.sh" '#!/bin/sh\nfor a in "$@"; do if [ "$a" = "-c" ]; then sleep 5; fi; done\nexec gcc "$@"\n'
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
        ! find "$work/sigapp/target" -name "*.o" 2>/dev/null | grep -q .
        verdict "partial objects removed after interrupt" $?
        ;;
esac

