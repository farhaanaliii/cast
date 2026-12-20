#include "toml.h"
#include "depfile.h"
#include "registry_internal.h"
#include "process.h"
#include "manifest.h"
#include "compiler.h"
#include "fs.h"
#include "colors.h"
#include "download.h"
#include "self_internal.h"
#include "sha256.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int checks = 0;
static int failures = 0;

#define CHECK(cond, name) \
    do { \
        checks++; \
        if (!(cond)) { \
            failures++; \
            fprintf(stderr, "FAIL - %s (line %d)\n", name, __LINE__); \
        } \
    } while (0)

static bool toml_ok(const char *content) {
    TomlDoc doc;
    String err = string_create(NULL);
    bool ok = toml_parse(content, &doc, &err);
    if (ok) toml_free(&doc);
    string_free(&err);
    return ok;
}

static void test_toml(void) {
    CHECK(toml_ok("[package]\nname = \"app\"\nversion = \"1.0\"\n"), "toml basic");
    CHECK(toml_ok("[[versions]]\nversion = \"1.0\"\n[versions.generate]\nfile = \"x.h\"\n[[versions]]\nversion = \"2.0\"\n[versions.generate]\nfile = \"y.h\"\n"), "toml array tables with subtables");
    CHECK(!toml_ok("[package]\nname = \"a\"\nname = \"b\"\n"), "toml duplicate key rejected");
    CHECK(!toml_ok("[package]\nname = \"a\"\n[package]\nversion = \"1\"\n"), "toml duplicate section rejected");
    CHECK(toml_ok("[package]\nname = \"a # not comment\" # comment\n"), "toml comment in string");
    CHECK(toml_ok("[build]\nflags = [\n  \"-Wall\",\n  \"-Wextra\",\n]\n"), "toml multiline array");
    CHECK(!toml_ok("[build]\nflags = [\"-Wall\"\n"), "toml unclosed array rejected");
    CHECK(!toml_ok("[package]\nname = \"unclosed\n"), "toml unclosed string rejected");
    CHECK(!toml_ok("[package\nname = \"a\"\n"), "toml unclosed section rejected");
    CHECK(!toml_ok("[profile.debug]\nopt_level = 99999999999999999999999\n"), "toml integer overflow rejected");
    CHECK(toml_ok("[profile.debug]\ndebug_info = true\nopt_level = 2\n"), "toml bool and int");
    CHECK(!toml_ok("[package]\nname = \"a\" trailing\n"), "toml trailing text rejected");
    CHECK(!toml_ok("[package]\nname = \"bad \\q escape\"\n"), "toml bad escape rejected");
    CHECK(toml_ok("[package]\r\nname = \"a\"\r\n"), "toml CRLF");
    CHECK(!toml_ok("[bad section]\nname = \"a\"\n"), "toml bad section name rejected");
    CHECK(!toml_ok("[package]\nbad key = \"a\"\n"), "toml bad key rejected");
    CHECK(toml_ok(""), "toml empty is valid toml, semantic layers reject it");
    TomlDoc doc;
    String err = string_create(NULL);
    bool ok = toml_parse("[package]\nname = \"app\"\n[build]\nflags = [\"-Wall\", \"-O2\"]\n", &doc, &err);
    CHECK(ok, "toml parse for accessors");
    if (ok) {
        const TomlSection *pkg = toml_get_section(&doc, "package");
        CHECK(pkg && strcmp(toml_get_string(pkg, "name", ""), "app") == 0, "toml get string");
        CHECK(pkg && strcmp(toml_require_pair(pkg, "name")->s_val, "app") == 0, "toml require pair present");
        const TomlSection *bld = toml_get_section(&doc, "build");
        Array flags = toml_get_string_array(bld, "flags");
        CHECK(flags.len == 2, "toml get array");
        string_array_free(&flags);
        toml_free(&doc);
    }
    string_free(&err);
}

static bool depfile_has(const char *content, const char *want, size_t want_count) {
    Array deps = string_array_create();
    bool ok = cast_depfile_parse_text(content, &deps);
    bool found = false;
    for (size_t i = 0; i < deps.len; i++) {
        if (strcmp((const char *)array_get(&deps, i), want) == 0) found = true;
    }
    bool result = ok && found && deps.len == want_count;
    string_array_free(&deps);
    return result;
}

static bool depfile_rejected(const char *content) {
    Array deps = string_array_create();
    bool ok = cast_depfile_parse_text(content, &deps);
    string_array_free(&deps);
    return !ok;
}

static void test_depfile(void) {
    CHECK(depfile_has("main.o: src/main.c include/a.h\n", "include/a.h", 2), "depfile basic");
    CHECK(depfile_has("C:\\proj\\main.o: C:\\proj\\src\\main.c C:\\proj\\include\\a.h\n", "C:\\proj\\include\\a.h", 2), "depfile windows drive colon");
    CHECK(depfile_has("main.o: src/my\\ file.c include/a.h\n", "src/my file.c", 2), "depfile escaped space");
    CHECK(depfile_has("main.o: src/main.c \\\n  include/a.h \\\r\n  include/b.h\n", "include/b.h", 3), "depfile continuations");
    CHECK(depfile_has("main.o: src/main.c\ninclude/a.h:\n", "src/main.c", 1), "depfile phony target dropped");
    CHECK(depfile_has("main.o: src/$$file.c\n", "src/$file.c", 1), "depfile dollar escape");
    CHECK(depfile_rejected("no rule here\n"), "depfile no rule rejected");
    CHECK(depfile_rejected("main.o:\n"), "depfile empty deps rejected");
    CHECK(depfile_rejected(""), "depfile empty rejected");
    CHECK(depfile_rejected(NULL), "depfile null rejected");
}

static void test_version(void) {
    CHECK(cast_version_compare("1.0.0", "2.0.0") == -1, "version order");
    CHECK(cast_version_compare("v1.2", "1.2.0") == 0, "version padding and v prefix");
    CHECK(cast_version_compare("1.0.0-alpha", "1.0.0") == -1, "version prerelease before release");
    CHECK(cast_version_compare("1.0.0-alpha.1", "1.0.0-alpha.beta") == -1, "version numeric prerelease before alpha");
    CHECK(cast_version_compare("1.0.0+build1", "1.0.0+build2") == 0, "version build metadata ignored");
    CHECK(cast_version_compare("not-a-version", "1.0.0") == 2, "version unparseable");
    CHECK(cast_version_compare("1.0.0-99999999999999999999", "1.0.0-100000000000000000000") == -1, "version huge prerelease numeric");
    CHECK(!cast_version_parseable("1.0.0+bad..meta"), "version bad build metadata rejected");
    CHECK(!cast_version_parseable("1.0.0-"), "version empty prerelease rejected");
    CHECK(!cast_version_parseable(""), "version empty rejected");
    String prefix = string_create(NULL);
    String version = string_create(NULL);
    CHECK(cast_tag_version_parts("curl-8_24_0", &prefix, &version) == false, "tag non-version rejected");
    CHECK(cast_tag_version_parts("v1.7.19", &prefix, &version) && strcmp(prefix.data, "v") == 0 && strcmp(version.data, "1.7.19") == 0, "tag parts");
    string_free(&prefix);
    string_free(&version);
}

static void test_quoting(void) {
    Array args = string_array_create();
    string_array_push_many(&args, "plain", "a b", "", "refs/tags/v1.0.0^{commit}", "a\"b", "a b\\", NULL);
    String formatted = process_format_cmd("git", &args);
    CHECK(strcmp(formatted.data, "git plain \"a b\" \"\" \"refs/tags/v1.0.0^{commit}\" \"a\\\"b\" \"a b\\\\\"") == 0, "windows quoting golden");
    if (strcmp(formatted.data, "git plain \"a b\" \"\" \"refs/tags/v1.0.0^{commit}\" \"a\\\"b\" \"a b\\\\\"") != 0) {
        fprintf(stderr, "  got: %s\n", formatted.data);
    }
    string_free(&formatted);
    string_array_free(&args);
}

static void test_validators(void) {
    CHECK(cast_valid_remote("https://github.com/DaveGamble/cJSON"), "remote https ok");
    CHECK(!cast_valid_remote("https://user:secret@github.com/x/y"), "remote credentials rejected");
    CHECK(!cast_valid_remote("-upload-pack=touch"), "remote leading dash rejected");
    CHECK(cast_valid_tag("v1.0.0"), "tag ok");
    CHECK(!cast_valid_tag("v1..0"), "tag dotdot rejected");
    CHECK(!cast_valid_tag("-v1"), "tag leading dash rejected");
    CHECK(cast_valid_rev("c859b25da02955fef659d658b8f324b5cde87be3", true), "rev full ok");
    CHECK(!cast_valid_rev("abc", true), "rev short rejected as full");
    CHECK(!cast_valid_rev("zzzz", false), "rev non-hex rejected");
}

static void set_env(const char *name, const char *value) {
#ifdef _WIN32
    _putenv_s(name, value ? value : "");
#else
    if (value) setenv(name, value, 1);
    else unsetenv(name);
#endif
}

static void test_compiler_env(void) {
    Manifest manifest = manifest_create_default("app", false, "bin");
    Compiler compiler;
    String err = string_create(NULL);
    set_env("CC", "cl");
    CHECK(!compiler_discover(&manifest, &compiler, &err), "CC=cl rejected");
    CHECK(strstr(err.data, "MSVC") != NULL, "CC=cl error names MSVC");
    compiler_free(&compiler);
    string_clear(&err);
    set_env("CC", "gcc -x c");
    bool ok = compiler_discover(&manifest, &compiler, &err);
    CHECK(ok, "CC prefix command accepted");
    if (ok) {
        CHECK(compiler.prefix_args.len == 2, "CC prefix args split");
    }
    compiler_free(&compiler);
    string_clear(&err);
    set_env("CC", "");
#ifdef _WIN32
    /* _putenv_s with empty deletes on Windows; empty-env rejection
     * is POSIX-only in this test. */
#else
    CHECK(!compiler_discover(&manifest, &compiler, &err), "CC empty rejected");
    compiler_free(&compiler);
#endif
    set_env("CC", NULL);
    string_free(&err);
    manifest_free(&manifest);
}

static void test_atomic_write(void) {
    const char *path = "cast-unit-atomic.txt";
    CHECK(fs_write_file(path, "first\n"), "atomic write first");
    CHECK(fs_write_file(path, "second\n"), "atomic write replace");
    String content = string_create(NULL);
    CHECK(fs_read_file(path, &content) && strcmp(content.data, "second\n") == 0, "atomic write content");
    string_free(&content);
    CHECK(fs_remove_file(path), "atomic cleanup");
}

static bool relative_is(const char *base, const char *path, const char *want) {
    String out = fs_path_relative_to(base, path);
    bool ok = strcmp(out.data, want) == 0;
    if (!ok) fprintf(stderr, "  relative_to(%s, %s) = %s, want %s\n", base, path, out.data, want);
    string_free(&out);
    return ok;
}

static void test_relative_path(void) {
    CHECK(relative_is("/home/u/proj", "/home/u/proj/src/main.c", "src/main.c"), "relative child");
    CHECK(relative_is("/home/u/proj", "/home/u/dep/include", "../dep/include"), "relative sibling dependency");
    CHECK(relative_is("/tmp/ünïcode-プロジェクト", "/tmp/ünïcode-プロジェクト/target/debug/deps/src_main.c-03f7e0a4.o",
                      "target/debug/deps/src_main.c-03f7e0a4.o"),
          "relative drops unicode project dir");
    CHECK(relative_is("/home/u/proj", "/home/u/proj", "."), "relative equal is dot");
    CHECK(relative_is("/home/u/proj", "/home/u", ".."), "relative parent");
    CHECK(relative_is("/", "/a/b.c", "a/b.c"), "relative from root");
    CHECK(relative_is("/home/u/proj", "src/main.c", "src/main.c"), "relative input unchanged");
    CHECK(relative_is("/home/u/proj", "/home/u/proj/-weird/x.c", "./-weird/x.c"), "relative leading dash guarded");
    CHECK(relative_is("/home/u/proj/", "/home/u/proj/./src/../src/main.c", "src/main.c"), "relative dot segments resolved");
    CHECK(relative_is("C:\\work\\proj", "C:\\work\\proj\\src\\main.c", "src/main.c"), "relative windows drive backslashes");
    CHECK(relative_is("C:/work/proj", "D:/work/proj/src/main.c", "D:/work/proj/src/main.c"), "relative other drive unchanged");
    CHECK(relative_is("//server/share/proj", "//server/share/proj/src/main.c", "src/main.c"), "relative unc same share");
    CHECK(relative_is("//server/share/proj", "//server/other/proj/src/main.c", "//server/other/proj/src/main.c"), "relative unc other share unchanged");
}

static void test_mkdir_p(void) {
    /* Root prefixes mkdir -p must never create. The first case is
     * the reported bug: "C:\Users\ifarh/.cast" truncated at the
     * first separator tried to create "C:" itself. */
    CHECK(fs_path_root_prefix_len("C:\\Users\\ifarh/.cast") == 3, "mkdir prefix drive backslash mixed");
    CHECK(fs_path_root_prefix_len("C:/Users/ifarh/.cast") == 3, "mkdir prefix drive slash");
    CHECK(fs_path_root_prefix_len("C:foo\\bar") == 2, "mkdir prefix drive relative");
    CHECK(fs_path_root_prefix_len("C:") == 2, "mkdir prefix drive only");
    CHECK(fs_path_root_prefix_len("\\foo\\bar") == 1, "mkdir prefix rooted backslash");
    CHECK(fs_path_root_prefix_len("/foo/bar") == 1, "mkdir prefix rooted slash");
    CHECK(fs_path_root_prefix_len("\\\\server\\share\\dir") == 14, "mkdir prefix unc");
    CHECK(fs_path_root_prefix_len("//server/share/dir") == 14, "mkdir prefix unc slashes");
    CHECK(fs_path_root_prefix_len("\\\\?\\C:\\dir") == 7, "mkdir prefix extended drive");
    CHECK(fs_path_root_prefix_len("\\\\?\\UNC\\server\\share\\dir") == 20, "mkdir prefix extended unc");
    CHECK(fs_path_root_prefix_len("\\\\?\\Volume{1234}\\dir") == 16, "mkdir prefix extended volume");
    CHECK(fs_path_root_prefix_len("a/b") == 0, "mkdir prefix relative");
    CHECK(fs_path_root_prefix_len("./a") == 0, "mkdir prefix dot relative");
    CHECK(fs_path_root_prefix_len("\\\\server") == strlen("\\\\server"), "mkdir prefix incomplete unc is whole path");

    const char *tree = "cast-unit-mkdir";
    fs_remove_all(tree);
    String err = string_create(NULL);
    CHECK(fs_mkdir_p_error("cast-unit-mkdir/a/b/", &err), "mkdir nested trailing slash");
    CHECK(fs_is_dir("cast-unit-mkdir/a/b"), "mkdir nested exists");
    CHECK(fs_mkdir_p("cast-unit-mkdir/a/b"), "mkdir idempotent");
    CHECK(fs_mkdir_p("/"), "mkdir root slash ok");
    string_clear(&err);
    CHECK(!fs_mkdir_p_error("\\\\server", &err), "mkdir incomplete unc rejected");
    CHECK(strstr(err.data, "incomplete UNC") != NULL, "mkdir incomplete unc reason");
    CHECK(fs_write_file("cast-unit-mkdir/file", "x\n"), "mkdir file fixture");
    string_clear(&err);
    CHECK(!fs_mkdir_p_error("cast-unit-mkdir/file/sub", &err), "mkdir under file rejected");
    CHECK(strstr(err.data, "not a directory") != NULL, "mkdir under file reason");
    string_free(&err);
    fs_remove_all(tree);

    /* Lock directory creation creates missing parents. */
    fs_remove_all("cast-unit-lock");
    FsLock lock;
    String lock_err = string_create(NULL);
    bool locked = fs_lock_acquire("cast-unit-lock/a/b/.cast.lock", &lock, &lock_err);
    CHECK(locked, "lock creates parent directories");
    if (locked) fs_lock_release(&lock);
    string_free(&lock_err);
    fs_remove_all("cast-unit-lock");

#ifdef _WIN32
    /* Exact reported shape: USERPROFILE with backslashes joined to
     * ".cast" with a forward slash. */
    const char *profile = getenv("USERPROFILE");
    if (profile && profile[0]) {
        String home = fs_path_join(profile, ".cast-unit-test");
        String win_err = string_create(NULL);
        bool ok = fs_mkdir_p_error(home.data, &win_err);
        if (!ok) fprintf(stderr, "  mkdir %s: %s\n", home.data, win_err.data);
        CHECK(ok, "mkdir windows profile mixed slash");
        CHECK(fs_is_dir(home.data), "mkdir windows profile exists");
        fs_remove_all(home.data);
        string_free(&win_err);
        string_free(&home);
    }
#endif
}

static void test_self_update(void) {
    String hex = cast_sha256_hex((const unsigned char *)"", 0);
    CHECK(strcmp(hex.data, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855") == 0, "sha256 empty");
    string_replace(&hex, cast_sha256_hex((const unsigned char *)"abc", 3));
    CHECK(strcmp(hex.data, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad") == 0, "sha256 abc");
    char long_input[1000];
    memset(long_input, 'a', sizeof(long_input));
    string_replace(&hex, cast_sha256_hex((const unsigned char *)long_input, sizeof(long_input)));
    CHECK(strcmp(hex.data, "41edece42d63e8d9bf515a9ba6932e1c20cbc9f5a5d134645adb5db1b9737ea3") == 0, "sha256 multi-block");
    string_free(&hex);

    const char *tags =
        "aaaa\trefs/tags/v0.1.0-beta.2\n"
        "bbbb\trefs/tags/v0.1.0\n"
        "cccc\trefs/tags/v0.2.0-beta.1\n"
        "dddd\trefs/tags/v0.2.0-beta.1^{}\n"
        "eeee\trefs/tags/nightly\n";
    String tag = string_create(NULL);
    CHECK(cast_self_select_tag(tags, "0.1.0-beta.1", &tag) &&
              strcmp(tag.data, "v0.2.0-beta.1") == 0,
          "self update beta channel takes newest prerelease tag");
    CHECK(cast_self_select_tag(tags, "0.1.0", &tag) &&
              strcmp(tag.data, "v0.1.0") == 0,
          "self update stable channel skips prerelease tags");
    CHECK(!cast_self_select_tag("", "0.1.0-beta.1", &tag), "self update empty tag list");
    CHECK(!cast_self_select_tag("aaaa\trefs/tags/nightly\n", "0.1.0-beta.1", &tag),
          "self update unparseable tag skipped");
    string_free(&tag);

    Array args = string_array_create();
    String err = string_create(NULL);
    CHECK(cast_download_args("https://example.com/a[1].zip", "out.zip", 1024, &args, &err),
          "download https args built");
    const char *want[] = { "--disable", "--globoff", "--proto", "=https", "--proto-redir",
                           "--tlsv1.2", "--connect-timeout", "--max-time", "--max-filesize", "--" };
    for (size_t i = 0; i < sizeof(want) / sizeof(want[0]); i++) {
        bool found = false;
        for (size_t j = 0; j < args.len; j++) {
            if (strcmp(string_array_get(&args, j), want[i]) == 0) found = true;
        }
        CHECK(found, "download hardened flag present");
    }
    string_array_free(&args);
    args = string_array_create();
    CHECK(!cast_download_args("http://example.com/a.zip", "out.zip", 1024, &args, &err),
          "download http rejected");
    CHECK(!cast_download_args("https://user:pass@example.com/a.zip", "out.zip", 1024, &args, &err),
          "download embedded credentials rejected");
    CHECK(cast_download_args("file:///tmp/a.zip", "out.zip", 1024, &args, &err),
          "download file test override allowed");
    string_array_free(&args);
    string_free(&err);
}

int main(void) {
    test_toml();
    test_depfile();
    test_version();
    test_self_update();
    test_quoting();
    test_validators();
    test_compiler_env();
    test_atomic_write();
    test_relative_path();
    test_mkdir_p();
    {
#ifdef _WIN32
        _putenv_s("CAST_BUILD_COMMIT", "0123456789abcdef0123456789abcdef01234567");
#else
        setenv("CAST_BUILD_COMMIT", "0123456789abcdef0123456789abcdef01234567", 1);
#endif
        String commit = compiler_build_commit();
        CHECK(strcmp(commit.data, "0123456789abcdef0123456789abcdef01234567") == 0, "build commit from env");
#ifdef _WIN32
        _putenv_s("CAST_BUILD_COMMIT", "not-a-hash!");
#else
        setenv("CAST_BUILD_COMMIT", "not-a-hash!", 1);
#endif
        string_replace(&commit, compiler_build_commit());
        CHECK(strcmp(commit.data, "unknown") == 0, "build commit invalid env falls back unknown");
#ifdef _WIN32
        _putenv_s("CAST_BUILD_COMMIT", "");
#else
        unsetenv("CAST_BUILD_COMMIT");
#endif
        string_free(&commit);
    }
    CHECK(colors_env_allows(NULL, "xterm-256color"), "color allowed on terminal");
    CHECK(!colors_env_allows("", "xterm-256color"), "NO_COLOR empty disables color");
    CHECK(!colors_env_allows("1", NULL), "NO_COLOR disables color");
    CHECK(!colors_env_allows(NULL, "dumb"), "TERM dumb disables color");
    CHECK(colors_env_allows(NULL, NULL), "color allowed without TERM");
    printf("unit: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
