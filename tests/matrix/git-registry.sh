# Git and registry dependencies, local fixtures only

mkdir -p "$work/gitlib-src"
putf "$work/gitlib-src/libfoo.h" '#pragma once\nint foo_value(void);\n'
putf "$work/gitlib-src/foo.c" '#include "libfoo.h"\nint foo_value(void) { return 40 + FOO_BONUS; }\n'
putf "$work/gitlib-src/extra.c" 'this is not C at all ;;;\n'
git_repo "$work/gitlib-src" "foo v1" v1.0.0 "$work/gitlib.git"
putf "$work/gitlib-src/foo.c" '#include "libfoo.h"\nint foo_value(void) { return 41 + FOO_BONUS; }\n'
git_fixture_commit "$work/gitlib-src" "foo v2"
git -C "$work/gitlib-src" tag v1.1.0
git -C "$work/gitlib-src" push -q "$work/gitlib.git" HEAD v1.1.0
gitlib_rev1="$(git -C "$work/gitlib.git" rev-parse 'v1.0.0^{commit}')"
gitlib_rev2="$(git -C "$work/gitlib.git" rev-parse 'v1.1.0^{commit}')"

new_app gitapp --c
main_printing gitapp libfoo.h foo foo_value
git_recipe_dep gitapp gitlib "$(winpath "$work/gitlib.git")" 'tag = "v1.0.0"' foo.c 'defines = ["FOO_BONUS=2"]\n'
check_cmd_greps "git dependency recipe builds and runs with fetch progress" "foo=42" "Downloading packages ..." "Downloaded gitlib v1.0.0" "Locking 1 package" "^   Compiling gitlib v" --not "Compiling gitlib v.*checkouts" "Fetching" -- cast_home_in gitapp run
check_greps "lockfile pins git dependency rev" "$work/gitapp/Cast.lock" "rev = \"$gitlib_rev1\"" 'source = "git"'
cast_home_in gitapp build --offline >"$log" 2>&1 && ! grep -qE "Fetching|Updating|Downloading|Downloaded|Locking" "$log"
verdict "offline cache build shows no fetch progress" $?
cp "$work/gitapp/Cast.lock" "$work/gitapp.lock.bak"
sed_file "$work/gitapp/Cast.lock" 's/recipe_hash = "[0-9a-f]*"/recipe_hash = "0000000000000000"/'
check_cmd_greps "build auto-syncs recipe hash at same pin" "Locking 1 package" "foo=42" -- cast_home_in gitapp run
check_greps "auto-synced recipe hash rewritten in lock" "$work/gitapp/Cast.lock" --not 'recipe_hash = "0000000000000000"'
sed_file "$work/gitapp/Cast.lock" "s/rev = \"$gitlib_rev1\"/rev = \"0000000000000000000000000000000000000000\"/"
check_fails_greps "tampered lockfile rev rejected" "rev \`0000000000000000000000000000000000000000\` not found" -- cast_home_in gitapp build
cp "$work/gitapp.lock.bak" "$work/gitapp/Cast.lock"
check_out_home "update moves git dependency to newer tag" "Updating gitlib v1.0.0 -> v1.1.0" gitapp update
check_out_home "run after git update" "foo=43" gitapp run
check_greps "lockfile follows git update" "$work/gitapp/Cast.lock" "rev = \"$gitlib_rev2\""
check_out_home "update with nothing to do" "Finished all dependencies are up to date" gitapp update
check_fails_greps "offline missing cache fails plain" "gitlib" "not in the cache" -- cast_home_value_in "$(winpath "$work/empty-home")" gitapp build --offline

new_app missinggit --c
addf "$work/missinggit/Cast.toml" '\n[dependencies.nope]\ngit = "%s"\ntag = "v1.0.0"\nlang = "c"\nedition = "c99"\ntarget_type = "staticlib"\nsources = ["foo.c"]\n' "$(winpath "$work/no-such-repo.git")"
check_fails_greps "missing git repo fails plain" "nope" -- cast_home_in missinggit build

new_app revapp --c
main_printing revapp libfoo.h foo foo_value
addf "$work/revapp/Cast.toml" '\n[dependencies.gitlib]\ngit = "%s"\nrev = "%s"\nlang = "c"\nedition = "c99"\ntarget_type = "staticlib"\nsources = ["foo.c"]\ninclude_dirs = ["."]\ndefines = ["FOO_BONUS=2"]\n' "$(winpath "$work/gitlib.git")" "$gitlib_rev1"
check_out_home "git rev dependency builds and runs" "foo=42" revapp run
check_out_home "rev dependency never moves on update" "Finished all dependencies are up to date" revapp update

# Native Cast.toml inside a git dependency, no recipe
new_app natlib --c --lib
putf "$work/natlib/include/natlib.h" '#pragma once\nint nat_value(void);\n'
putf "$work/natlib/src/lib.c" '#include "natlib.h"\nint nat_value(void) { return 5; }\n'
git_repo "$work/natlib" "natlib" v0.1.0 "$work/natlib.git"
new_app natapp --c
main_printing natapp natlib.h nat nat_value
addf "$work/natapp/Cast.toml" '\n[dependencies.natlib]\ngit = "%s"\ntag = "v0.1.0"\n' "$(winpath "$work/natlib.git")"
check_out_home "native git dependency builds and runs" "nat=5" natapp run

# Registry dependency from a local index fixture
value_lib reglib-src bar 7
git_repo "$work/reglib-src" "bar v1" v2.0.0 "$work/reglib.git"
putf "$work/reglib-src/bar.c" '#include "bar.h"\nint bar_value(void) { return 8; }\n'
git_fixture_commit "$work/reglib-src" "bar v2"
git -C "$work/reglib-src" tag v2.1.0
git -C "$work/reglib-src" push -q "$work/reglib.git" HEAD v2.1.0
reglib_rev1="$(git -C "$work/reglib.git" rev-parse 'v2.0.0^{commit}')"
reglib_rev2="$(git -C "$work/reglib.git" rev-parse 'v2.1.0^{commit}')"
mkdir -p "$work/index-src/index"
putf "$work/index-src/index/reglib.toml" 'name = "reglib"\nupstream = "%s"\ngit = "%s"\n\n[[versions]]\nversion = "2.0.0"\ntag = "v2.0.0"\nrev = "%s"\nlang = "c"\nedition = "c99"\ntarget_type = "staticlib"\nsources = ["bar.c"]\ninclude_dirs = ["."]\n\n[[versions]]\nversion = "2.1.0"\ntag = "v2.1.0"\nrev = "%s"\nlang = "c"\nedition = "c99"\ntarget_type = "staticlib"\nsources = ["bar.c"]\ninclude_dirs = ["."]\n' "$(winpath "$work/reglib-src")" "$(winpath "$work/reglib.git")" "$reglib_rev1" "$reglib_rev2"
git init -q "$work/index-src"
git_fixture_commit "$work/index-src" "index"
new_app regapp --c
main_printing regapp bar.h bar bar_value
addf "$work/regapp/Cast.toml" '\n[registries]\nlocal = "%s"\n\n[dependencies.reglib]\nversion = "2.0.0"\nregistry = "local"\n' "$(winpath "$work/index-src")"
check_cmd_greps "registry dependency builds and runs with fetch progress" "bar=7" "Updating \`local\` index" "Downloading packages ..." "Downloaded reglib v2.0.0" "Locking 1 package" "^   Compiling reglib v2.0.0$" --not "Fetching" -- cast_home_in regapp run
cast_home_in regapp build >"$log" 2>&1 && ! grep -qE "Fetching|Updating|Downloading|Downloaded|Locking" "$log"
verdict "warm registry build shows no fetch progress" $?
check_greps "lockfile pins registry dependency" "$work/regapp/Cast.lock" 'source = "registry+local"' 'version = "2.0.0"'
shallow_bare="$(echo "$work"/cast-home/cache/git/reglib-*)"
[ "$(git -C "$shallow_bare" rev-parse --is-shallow-repository)" = "true" ]
verdict "dependency bare cache is shallow depth 1" $?
shallow_index="$(echo "$work"/cast-home/cache/index/local-*)"
[ "$(git -C "$shallow_index" rev-parse --is-shallow-repository)" = "true" ]
verdict "registry index cache is shallow depth 1" $?
check_cmd_greps "update moves registry dependency with fetch progress" "Updating reglib 2.0.0 -> 2.1.0" "Updating \`local\` index" "Downloading packages ..." "Downloaded reglib v2.1.0" --not "Fetching" -- cast_home_in regapp update reglib
check_out_home "run after registry update" "bar=8" regapp run

# Default cast registry, shorthand, add/remove/tree/search. The
# declared cast registry overrides the builtin URL with the local
# index fixture, the same override a private mirror would use.
new_app addapp --c
main_printing addapp bar.h bar bar_value
addf "$work/addapp/Cast.toml" '\n# keep this comment\n[registries]\ncast = "%s"\n' "$(winpath "$work/index-src")"
check_cmd_greps "search finds package in default registry" 'reglib = "2.1.0"' -- cast_home_in addapp search reg
check_cmd_greps "add newest writes shorthand and lock" "Adding reglib v2.1.0 to dependencies" -- cast_home_in addapp add reglib
check_greps "add preserves manifest text and shorthand" "$work/addapp/Cast.toml" '# keep this comment' '^reglib = "2.1.0"$'
check_greps "add lock pins default registry" "$work/addapp/Cast.lock" 'source = "registry+cast"' 'version = "2.1.0"'
check_out_home "run after add newest" "bar=8" addapp run
check_cmd_greps "tree shows resolved dependency" 'addapp v0.1.0' 'reglib v2.1.0' -- cast_home_in addapp tree
check_cmd_greps "add exact version downgrades lock" "Adding reglib v2.0.0 to dependencies" "Updating reglib 2.1.0 -> 2.0.0" -- cast_home_in addapp add reglib@2.0.0
check_out_home "run after add exact" "bar=7" addapp run
check_fails_greps "add missing package fails plain" "not in the registry index" -- cast_home_in addapp add nope
check_greps "failed add leaves manifest unchanged" "$work/addapp/Cast.toml" '^reglib = "2.0.0"$' --not 'nope'
check_cmd_greps "remove deletes dependency and lock" "Removing reglib v2.0.0 from dependencies" -- cast_home_in addapp remove reglib
check_greps "remove leaves no dependency" "$work/addapp/Cast.toml" '# keep this comment' --not 'reglib'
[ ! -f "$work/addapp/Cast.lock" ]
verdict "remove deletes stale lockfile" $?
check_fails_greps "remove missing dependency fails plain" "is not in Cast.toml" -- cast_home_in addapp remove reglib

# Section form with version only also means the default registry.
new_app shorthandapp --c
main_printing shorthandapp bar.h bar bar_value
addf "$work/shorthandapp/Cast.toml" '\n[registries]\ncast = "%s"\n\n[dependencies.reglib]\nversion = "2.0.0"\n' "$(winpath "$work/index-src")"
check_out_home "version without registry uses default" "bar=7" shorthandapp run
check_greps "version-only lock source is default registry" "$work/shorthandapp/Cast.lock" 'source = "registry+cast"'

# Old index mirror field is rejected strict, no dual-key fallback
mkdir -p "$work/index-old/index"
putf "$work/index-old/index/reglib.toml" 'name = "reglib"\nupstream = "%s"\nmirror = "%s"\n\n[[versions]]\nversion = "2.0.0"\ntag = "v2.0.0"\nrev = "%s"\nlang = "c"\nedition = "c99"\ntarget_type = "staticlib"\nsources = ["bar.c"]\ninclude_dirs = ["."]\n' "$(winpath "$work/reglib-src")" "$(winpath "$work/reglib.git")" "$reglib_rev1"
git init -q "$work/index-old"
git_fixture_commit "$work/index-old" "old index"
new_app oldapp --c
addf "$work/oldapp/Cast.toml" '\n[registries]\nold = "%s"\n\n[dependencies.reglib]\nversion = "2.0.0"\nregistry = "old"\n' "$(winpath "$work/index-old")"
check_fails_greps "old index mirror field rejected" 'unknown key `mirror`' -- cast_home_in oldapp build

value_lib revlib-src rev 11
git_repo "$work/revlib-src" "rev v1" "" "$work/revlib.git"
putf "$work/revlib-src/rev.c" '#include "rev.h"\nint rev_value(void) { return 12; }\n'
git_fixture_commit "$work/revlib-src" "rev v2"
git -C "$work/revlib-src" push -q "$work/revlib.git" HEAD
revlib_rev1="$(git -C "$work/revlib.git" rev-parse 'HEAD~1')"
revlib_rev2="$(git -C "$work/revlib.git" rev-parse 'HEAD')"
[ -z "$(git -C "$work/revlib.git" tag --list)" ]
verdict "rev-only fixture upstream has no tags" $?

index_fixture "$work/index-revonly" revlib "$work/revlib-src" "$work/revlib.git" \
    "$(std_entry "0.1.0-beta.1" "rev.c" "rev = \"$revlib_rev1\"")"
registry_app revonlyapp revlib "0.1.0-beta.1" revonly "$work/index-revonly" "$rev_main"
check_out_home "rev-only beta registry entry builds and runs" "rev=11" revonlyapp run
check_greps "lockfile records rev-only entry rev with no tag" "$work/revonlyapp/Cast.lock" 'source = "registry+revonly"' 'version = "0.1.0-beta.1"' "rev = \"$revlib_rev1\"" --not '^tag ='
check_home "rev-only clean before offline rebuild" revonlyapp clean
check_out_home "rev-only offline rebuild uses cache" "rev=11" revonlyapp run --offline
check_fails_greps "rev-only offline missing cache fails plain" "revlib" "not in the cache" -- cast_home_value_in "$(winpath "$work/empty-home-rev")" revonlyapp build --offline
addf "$work/index-revonly/index/revlib.toml" '\n[[versions]]\nversion = "0.1.0"\nrev = "%s"\nlang = "c"\nedition = "c99"\ntarget_type = "staticlib"\nsources = ["rev.c"]\ninclude_dirs = ["."]\n' "$revlib_rev2"
git_fixture_commit "$work/index-revonly" "index rev 0.1.0"
check_out_home "update moves rev-only beta entry to release" "Updating revlib 0.1.0-beta.1 -> 0.1.0" revonlyapp update revlib
check_out_home "run after rev-only update" "rev=12" revonlyapp run
check_greps "lockfile follows rev-only update with no tag" "$work/revonlyapp/Cast.lock" "rev = \"$revlib_rev2\"" --not '^tag ='
cp "$work/revonlyapp/Cast.lock" "$work/revonlyapp.lock.bak"
sed -i.bak "s/rev = \"$revlib_rev2\"/rev = \"$revlib_rev1\"/" "$work/revonlyapp/Cast.lock" && rm -f "$work/revonlyapp/Cast.lock.bak"
check_cmd_greps "same version index rev change auto-syncs lock" "Locking 1 package" -- cast_home_in revonlyapp build
check_greps "auto-synced rev rewritten in lock" "$work/revonlyapp/Cast.lock" "rev = \"$revlib_rev2\""
cast_home_in revonlyapp update >"$log" 2>&1 && grep -q "Finished all dependencies are up to date" "$log" && ! grep -qE "Updating .* -> |Downloading" "$log"
verdict "update unchanged prints no same-version lines" $?

# Manual manifest edits sync the lock on build, Cargo style: new
# git and registry dependencies are pinned, existing pins do not
# move, and removed dependencies are pruned.
new_app lockapp --c
main_printing lockapp bar.h bar bar_value
lockapp_manifest() {
    putf "$work/lockapp/Cast.toml" '[package]\nname = "lockapp"\nversion = "0.1.0"\nlang = "c"\nedition = "c17"\ntarget_type = "bin"\n\n[registries]\nlocal = "%s"\nrevonly = "%s"\n\n[dependencies.reglib]\nversion = "2.0.0"\nregistry = "local"\n%b' \
        "$(winpath "$work/index-src")" "$(winpath "$work/index-revonly")" "$1"
}
lockapp_manifest ''
check_out_home "lock sync fixture first run" "bar=7" lockapp run
putf "$work/lockapp/src/main.c" '#include <stdio.h>\n#include "bar.h"\n#include "libfoo.h"\n#include "rev.h"\nint main(void) { printf("sum=%%d\\n", bar_value() + foo_value() + rev_value()); return 0; }\n'
lockapp_manifest '\n[dependencies.gitlib]\ngit = "'$(winpath "$work/gitlib.git")'"\ntag = "v1.1.0"\nlang = "c"\nedition = "c99"\ntarget_type = "staticlib"\nsources = ["foo.c"]\ninclude_dirs = ["."]\ndefines = ["FOO_BONUS=2"]\n\n[dependencies.revlib]\nversion = "0.1.0-beta.1"\nregistry = "revonly"\n'
check_cmd_greps "check auto-locks missing lock entries" "Locking 2 packages" "Updating \`revonly\` index" -- cast_home_in lockapp check
check_greps "auto-lock pins new entries and keeps existing pin" "$work/lockapp/Cast.lock" \
    'name = "reglib"' 'version = "2.0.0"' "rev = \"$reglib_rev1\"" \
    'name = "gitlib"' "rev = \"$gitlib_rev2\"" \
    'name = "revlib"' "rev = \"$revlib_rev1\""
check_out_home "run after auto-lock" "sum=61" lockapp run
cast_home_in lockapp build >"$log" 2>&1 && ! grep -qE "Fetching|Updating|Downloading|Downloaded|Locking" "$log"
verdict "warm build after auto-lock shows no lock progress" $?
main_printing lockapp bar.h bar bar_value
lockapp_manifest ''
check_home "build prunes removed lock entries" lockapp build
check_greps "pruned lock keeps only current dependency" "$work/lockapp/Cast.lock" \
    'name = "reglib"' 'version = "2.0.0"' --not 'name = "gitlib"' 'name = "revlib"'
check_out_home "run after lock prune" "bar=7" lockapp run

# Native Cast.toml package through a rev-only entry, no recipe
natlib_rev="$(git -C "$work/natlib.git" rev-parse 'HEAD')"
index_fixture "$work/index-natrev" natlib "$work/natlib" "$work/natlib.git" \
    '[[versions]]' \
    'version = "0.1.0"' \
    "rev = \"$natlib_rev\""
registry_app natrevapp natlib "0.1.0" natrev "$work/index-natrev" "$nat_main"
check_out_home "native rev-only registry entry builds and runs" "nat=5" natrevapp run
check_output_contains "native rev-only offline rebuild uses cache" "nat=5" sh -c "cd '$work/natrevapp' && CAST_HOME='$reg_home' '$cast_bin' clean >/dev/null && CAST_HOME='$reg_home' '$cast_bin' run --offline"

# Uppercase full hash is the same rev, lock records it lowercase
revlib_rev1_upper="$(printf '%s' "$revlib_rev1" | tr 'a-f' 'A-F')"
index_fixture "$work/index-upper" revlib "$work/revlib-src" "$work/revlib.git" \
    "$(std_entry "0.1.0-beta.1" "rev.c" "rev = \"$revlib_rev1_upper\"")"
registry_app upperapp revlib "0.1.0-beta.1" upper "$work/index-upper" "$rev_main"
check_out_home "uppercase rev-only entry builds and runs" "rev=11" upperapp run
check_greps "lockfile records uppercase rev lowercase" "$work/upperapp/Cast.lock" "rev = \"$revlib_rev1\""

# Tag-only entry resolves the tag and locks the resolved rev
index_fixture "$work/index-tagonly" reglib "$work/reglib-src" "$work/reglib.git" \
    "$(std_entry "2.0.0" "bar.c" 'tag = "v2.0.0"')"
registry_app tagonlyapp reglib "2.0.0" tagonly "$work/index-tagonly" "$bar_main"
check_out_home "tag-only registry entry builds and runs" "bar=7" tagonlyapp run
check_greps "lockfile records tag-only entry tag and resolved rev" "$work/tagonlyapp/Cast.lock" 'tag = "v2.0.0"' "rev = \"$reglib_rev1\""
check_out_home "tag-only rebuild with lock runs" "bar=7" tagonlyapp run
check_output_contains "tag-only offline rebuild uses cache" "bar=7" sh -c "cd '$work/tagonlyapp' && CAST_HOME='$reg_home' '$cast_bin' clean >/dev/null && CAST_HOME='$reg_home' '$cast_bin' run --offline"

# Tag and rev together, agreeing, exactly as before
index_fixture "$work/index-both" reglib "$work/reglib-src" "$work/reglib.git" \
    "$(std_entry "2.1.0" "bar.c" 'tag = "v2.1.0"' "rev = \"$reglib_rev2\"")"
registry_app bothapp reglib "2.1.0" both "$work/index-both" "$bar_main"
check_out_home "tag and rev agreeing entry builds and runs" "bar=8" bothapp run
check_greps "lockfile records agreeing tag and rev" "$work/bothapp/Cast.lock" 'tag = "v2.1.0"' "rev = \"$reglib_rev2\""

# An entry gaining or dropping its tag is accepted by explicit update
sed -i.bak "s/^tag = \"v2.0.0\"/tag = \"v2.0.0\"\\
rev = \"$reglib_rev1\"/" "$work/index-tagonly/index/reglib.toml" && rm -f "$work/index-tagonly/index/reglib.toml.bak"
git_fixture_commit "$work/index-tagonly" "index tag and rev"
check_home "update accepts tag-only entry gaining rev" tagonlyapp update reglib
check_out_home "run after tag-only entry gains rev" "bar=7" tagonlyapp run
sed_file "$work/index-both/index/reglib.toml" '/^tag = "v2.1.0"$/d'
git_fixture_commit "$work/index-both" "index rev only"
check_home "update accepts entry dropping tag" bothapp update reglib
check_out_home "run after entry drops tag" "bar=8" bothapp run
check_greps "lockfile drops tag after entry drops tag" "$work/bothapp/Cast.lock" "rev = \"$reglib_rev2\"" --not '^tag ='

# A moved tag is fetched and accepted only by explicit update
value_lib taglib-src tag 31
git_repo "$work/taglib-src" "tag v1" v1.0.0 "$work/taglib.git"
index_fixture "$work/index-tagmove" taglib "$work/taglib-src" "$work/taglib.git" \
    "$(std_entry "1.0.0" "tag.c" 'tag = "v1.0.0"')"
registry_app tagmoveapp taglib "1.0.0" tagmove "$work/index-tagmove" "$tag_main"
check_out_home "tag-only entry before tag moves" "tag=31" tagmoveapp run
putf "$work/taglib-src/tag.c" '#include "tag.h"\nint tag_value(void) { return 32; }\n'
git_fixture_commit "$work/taglib-src" "tag v1 moved"
git -C "$work/taglib-src" tag -f v1.0.0
git -C "$work/taglib-src" push -q --force "$work/taglib.git" HEAD refs/tags/v1.0.0
taglib_rev2="$(git -C "$work/taglib.git" rev-parse 'v1.0.0^{commit}')"
check_home "update fetches and accepts moved tag" tagmoveapp update taglib
check_out_home "run after moved tag update" "tag=32" tagmoveapp run
check_greps "lockfile follows moved tag rev" "$work/tagmoveapp/Cast.lock" "rev = \"$taglib_rev2\""

putf "$work/taglib-src/tag.c" '#include "tag.h"\nint tag_value(void) { return 33; }\n'
git_fixture_commit "$work/taglib-src" "tag v1 moved again"
git -C "$work/taglib-src" tag -f v1.0.0
git -C "$work/taglib-src" push -q --force "$work/taglib.git" HEAD refs/tags/v1.0.0
registry_app tagmoveapp2 taglib "1.0.0" tagmove "$work/index-tagmove" "$tag_main"
check "second app update refreshes moved tag cache" sh -c "cd '$work/tagmoveapp2' && CAST_HOME='$reg_home' '$cast_bin' run >/dev/null && CAST_HOME='$reg_home' '$cast_bin' update taglib"
check_cmd_greps "build auto-syncs tag moved past lock" "Locking 1 package" -- cast_home_in tagmoveapp build
check_out_home "run after moved tag auto-sync" "tag=33" tagmoveapp run

# Strict entry failures, each with its plain error and no lockfile
index_fixture "$work/index-disagree" reglib "$work/reglib-src" "$work/reglib.git" \
    "$(std_entry "2.0.0" "bar.c" 'tag = "v2.0.0"' "rev = \"$reglib_rev2\"")"
registry_app disagreeapp reglib "2.0.0" disagree "$work/index-disagree" "$bar_main"
check_fails_greps "tag and rev disagreeing rejected with no lockfile" --nofile "$work/disagreeapp/Cast.lock" "index pins rev $reglib_rev2" -- cast_home_in disagreeapp build

index_fixture "$work/index-neither" revlib "$work/revlib-src" "$work/revlib.git" \
    "$(std_entry "1.0.0" "rev.c" )"
registry_app neitherapp revlib "1.0.0" neither "$work/index-neither" "$rev_main"
check_fails_greps "entry with neither tag nor rev rejected with no lockfile" --nofile "$work/neitherapp/Cast.lock" 'must set `tag`, `rev`, or both' -- cast_home_in neitherapp build

index_fixture "$work/index-shortrev" revlib "$work/revlib-src" "$work/revlib.git" \
    "$(std_entry "1.0.0" "rev.c" "rev = \"${revlib_rev1%?????????????????????????????????}\"")"
registry_app shortrevapp revlib "1.0.0" shortrev "$work/index-shortrev" "$rev_main"
check_fails_greps "short rev rejected with no lockfile" --nofile "$work/shortrevapp/Cast.lock" 'key `rev` in \[\[versions\]\] must be a full commit hash' -- cast_home_in shortrevapp build

index_fixture "$work/index-badrev" revlib "$work/revlib-src" "$work/revlib.git" \
    "$(std_entry "1.0.0" "rev.c" 'rev = "gggggggggggggggggggggggggggggggggggggggg"')"
registry_app badrevapp revlib "1.0.0" badrev "$work/index-badrev" "$rev_main"
check_fails_greps "non-hex rev rejected" 'must be a full commit hash' -- cast_home_in badrevapp build

index_fixture "$work/index-missingrev" revlib "$work/revlib-src" "$work/revlib.git" \
    "$(std_entry "1.0.0" "rev.c" 'rev = "0000000000000000000000000000000000000000"')"
registry_app missingrevapp revlib "1.0.0" missingrev "$work/index-missingrev" "$rev_main"
check_fails_greps "rev missing upstream rejected with no lockfile" --nofile "$work/missingrevapp/Cast.lock" 'rev `0000000000000000000000000000000000000000` not found' -- cast_home_in missingrevapp build

index_fixture "$work/index-missingtag" reglib "$work/reglib-src" "$work/reglib.git" \
    "$(std_entry "9.9.9" "bar.c" 'tag = "v9.9.9"')"
registry_app missingtagapp reglib "9.9.9" missingtag "$work/index-missingtag" "$bar_main"
check_fails_greps "tag missing upstream rejected" 'tag `v9.9.9` not found' -- cast_home_in missingtagapp build

index_fixture "$work/index-emptytag" revlib "$work/revlib-src" "$work/revlib.git" \
    "$(std_entry "1.0.0" "rev.c" 'tag = ""' "rev = \"$revlib_rev1\"")"
registry_app emptytagapp revlib "1.0.0" emptytag "$work/index-emptytag" "$rev_main"
check_fails_greps "empty tag rejected" 'key `tag` in \[\[versions\]\] must be a non-empty string' -- cast_home_in emptytagapp build

index_fixture "$work/index-noversion" revlib "$work/revlib-src" "$work/revlib.git" \
    '[[versions]]' \
    "rev = \"$revlib_rev1\"" \
    'lang = "c"' \
    'edition = "c99"' \
    'target_type = "staticlib"' \
    'sources = ["rev.c"]' \
    'include_dirs = ["."]'
registry_app noversionapp revlib "1.0.0" noversion "$work/index-noversion" "$rev_main"
check_fails_greps "entry without version rejected" 'missing required key `version`' -- cast_home_in noversionapp build

# A rev that lands upstream after the cache was primed is fetched
value_lib fetchlib-src fetch 21
git_repo "$work/fetchlib-src" "fetch v1" "" "$work/fetchlib.git"
fetchlib_rev1="$(git -C "$work/fetchlib.git" rev-parse 'HEAD')"
index_fixture "$work/index-fetch" fetchlib "$work/fetchlib-src" "$work/fetchlib.git" \
    "$(std_entry "1.0.0" "fetch.c" "rev = \"$fetchlib_rev1\"")"
registry_app fetchapp fetchlib "1.0.0" fetch "$work/index-fetch" "$fetch_main"
check_out_home "rev-only entry primes cache" "fetch=21" fetchapp run
putf "$work/fetchlib-src/fetch.c" '#include "fetch.h"\nint fetch_value(void) { return 22; }\n'
git_fixture_commit "$work/fetchlib-src" "fetch v2"
git -C "$work/fetchlib-src" push -q "$work/fetchlib.git" HEAD
fetchlib_rev2="$(git -C "$work/fetchlib.git" rev-parse 'HEAD')"
addf "$work/index-fetch/index/fetchlib.toml" '\n[[versions]]\nversion = "2.0.0"\nrev = "%s"\nlang = "c"\nedition = "c99"\ntarget_type = "staticlib"\nsources = ["fetch.c"]\ninclude_dirs = ["."]\n' "$fetchlib_rev2"
git_fixture_commit "$work/index-fetch" "index fetch 2.0.0"
check_out_home "update fetches rev landed after cache primed" "Updating fetchlib 1.0.0 -> 2.0.0" fetchapp update fetchlib
check_out_home "run after fetched rev update" "fetch=22" fetchapp run
check_output_contains "fetched rev offline rebuild uses cache" "fetch=22" sh -c "cd '$work/fetchapp' && CAST_HOME='$reg_home' '$cast_bin' clean >/dev/null && CAST_HOME='$reg_home' '$cast_bin' run --offline"

# Same name at two revs in one graph is a conflict
new_app midlib --c --lib
git_recipe_dep midlib gitlib "$(winpath "$work/gitlib.git")" 'tag = "v1.1.0"' foo.c 'defines = ["FOO_BONUS=2"]\n'
new_app conflictapp --c
addf "$work/conflictapp/Cast.toml" '\n[dependencies]\nmidlib = "../midlib"\n\n[dependencies.gitlib]\ngit = "%s"\ntag = "v1.0.0"\nlang = "c"\nedition = "c99"\ntarget_type = "staticlib"\nsources = ["foo.c"]\ninclude_dirs = ["."]\ndefines = ["FOO_BONUS=2"]\n' "$(winpath "$work/gitlib.git")"
check_fails_greps "dependency conflict rejected naming both" "conflict" "v1.0.0" "v1.1.0" -- cast_home_in conflictapp build

# Strict dependency manifest rules
new_app depstrict --c
depstrict_manifest() {
    putf "$work/depstrict/Cast.toml" '[package]\nname = "depstrict"\nversion = "0.1.0"\nlang = "c"\nedition = "c17"\ntarget_type = "bin"\n%s\n' "$1"
}
depstrict_manifest '[dependencies.foo]
version = "1.0.0"'
check_fails_in "version without registry rejected" depstrict build
depstrict_manifest '[dependencies.foo]
git = "https://example.invalid/foo"
tag = "v1.0.0"
rev = "0123456789abcdef0123456789abcdef01234567"'
check_fails_in "both tag and rev rejected" depstrict build
depstrict_manifest '[dependencies.foo]
git = "https://example.invalid/foo"
tag = "v1.0.0"
sources = ["foo.c"]'
check_fails_in "partial recipe rejected" depstrict build

# Update CLI
check_out "help update" "Usage: cast update" help update
check_out "update --help" "Usage: cast update" update --help
check_fails_cast "update unknown flag rejected" update --bogus-flag
check_fails_cast "update extra positional rejected" update one two
check_out "build help shows offline" "offline Use only" help build

