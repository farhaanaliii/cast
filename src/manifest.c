#include "manifest.h"
#include "toml.h"
#include "fs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

Manifest manifest_create_default(const char *name, bool is_cpp, const char *target_type) {
    Manifest m;
    m.package.name = string_create(name);
    m.package.version = string_create("0.1.0");
    m.package.lang = string_create(is_cpp ? "cpp" : "c");
    m.package.edition = string_create(is_cpp ? "c++20" : "c17");
    m.package.target_type = string_create(target_type ? target_type : "bin");

    m.build.compiler = string_create("auto");
    m.build.flags = string_array_create();
    string_array_push(&m.build.flags, "-Wall");
    string_array_push(&m.build.flags, "-Wextra");
    string_array_push(&m.build.flags, "-Wpedantic");
    string_array_push(&m.build.flags, "-Wshadow");
    string_array_push(&m.build.flags, "-Wconversion");
    string_array_push(&m.build.flags, "-Wdouble-promotion");
    string_array_push(&m.build.flags, "-Wformat=2");
    string_array_push(&m.build.flags, "-Wundef");
    string_array_push(&m.build.flags, "-Wuninitialized");

    m.build.cflags = string_array_create();

    m.build.cxxflags = string_array_create();
    string_array_push(&m.build.cxxflags, "-Wold-style-cast");

    m.build.ldflags = string_array_create();
    m.build.include_dirs = string_array_create();
    string_array_push(&m.build.include_dirs, "include");

    m.build.src_dir = string_create("src");
    m.build.target_dir = string_create("target");
    m.build.libs = string_array_create();
    m.build.pkg_config = string_array_create();
    m.dependencies = array_create(4);

    m.profile_debug.opt_level = 0;
    m.profile_debug.debug_info = true;
    m.profile_debug.flags = string_array_create();
    string_array_push(&m.profile_debug.flags, "-g");
    string_array_push(&m.profile_debug.flags, "-Og");
    string_array_push(&m.profile_debug.flags, "-D_GLIBCXX_DEBUG");
    string_array_push(&m.profile_debug.flags, "-fno-omit-frame-pointer");
    string_array_push(&m.profile_debug.flags, "-fstack-protector-strong");

    m.profile_release.opt_level = 3;
    m.profile_release.debug_info = false;
    m.profile_release.flags = string_array_create();
    string_array_push(&m.profile_release.flags, "-O3");
    string_array_push(&m.profile_release.flags, "-DNDEBUG");
    string_array_push(&m.profile_release.flags, "-fstack-protector-strong");

    return m;
}

bool manifest_load_from_dir(const char *dir_path, Manifest *out_manifest, String *out_path, String *out_error) {
    fs_path_join(dir_path, "Cast.toml", out_path);
    if (!fs_exists(out_path->data)) {
        string_append_fmt(out_error, "could not find `Cast.toml` in `%s`", dir_path);
        return false;
    }

    String content = string_create(NULL);
    if (!fs_read_file(out_path->data, &content)) {
        string_append_fmt(out_error, "could not read `Cast.toml` in `%s`", dir_path);
        string_free(&content);
        return false;
    }

    TomlDoc doc = toml_parse(content.data);
    string_free(&content);

    const TomlSection *pkg_sec = toml_get_section(&doc, "package");
    const TomlSection *bld_sec = toml_get_section(&doc, "build");
    const TomlSection *dbg_sec = toml_get_section(&doc, "profile.debug");
    const TomlSection *rel_sec = toml_get_section(&doc, "profile.release");

    Manifest m;
    m.package.name = string_create(toml_get_string(pkg_sec, "name", "app"));
    m.package.version = string_create(toml_get_string(pkg_sec, "version", "0.1.0"));
    m.package.lang = string_create(toml_get_string(pkg_sec, "lang", "cpp"));
    m.package.edition = string_create(toml_get_string(pkg_sec, "edition", "c++20"));
    m.package.target_type = string_create(toml_get_string(pkg_sec, "target_type", "bin"));

    m.build.compiler = string_create(toml_get_string(bld_sec, "compiler", "auto"));
    m.build.flags = toml_get_string_array(bld_sec, "flags");
    m.build.cflags = toml_get_string_array(bld_sec, "cflags");
    m.build.cxxflags = toml_get_string_array(bld_sec, "cxxflags");
    m.build.ldflags = toml_get_string_array(bld_sec, "ldflags");

    m.build.include_dirs = toml_get_string_array(bld_sec, "include_dirs");
    if (m.build.include_dirs.len == 0) {
        string_array_push(&m.build.include_dirs, "include");
    }

    m.build.src_dir = string_create(toml_get_string(bld_sec, "src_dir", "src"));
    m.build.target_dir = string_create(toml_get_string(bld_sec, "target_dir", "target"));
    m.build.libs = toml_get_string_array(bld_sec, "libs");
    m.build.pkg_config = toml_get_string_array(bld_sec, "pkg_config");
    m.dependencies = array_create(4);

    m.profile_debug.opt_level = (int)toml_get_number(dbg_sec, "opt_level", 0);
    m.profile_debug.debug_info = toml_get_bool(dbg_sec, "debug_info", true);
    m.profile_debug.flags = toml_get_string_array(dbg_sec, "flags");

    m.profile_release.opt_level = (int)toml_get_number(rel_sec, "opt_level", 3);
    m.profile_release.debug_info = toml_get_bool(rel_sec, "debug_info", false);
    m.profile_release.flags = toml_get_string_array(rel_sec, "flags");

    const TomlSection *deps_sec = toml_get_section(&doc, "dependencies");
    if (deps_sec) {
        for (size_t i = 0; i < deps_sec->pairs.len; i++) {
            const TomlPair *pair = (const TomlPair *)array_get(&deps_sec->pairs, i);
            if (pair->type != TOML_STRING || pair->key[0] == '\0' || pair->s_val[0] == '\0') {
                string_append_fmt(out_error, "invalid dependency `%s` in `%s`: expected a local path string, for example %s = \"../%s\"", pair->key, out_path->data, pair->key, pair->key);
                toml_free(&doc);
                manifest_free(&m);
                return false;
            }
            bool duplicate = false;
            for (size_t j = 0; j < m.dependencies.len; j++) {
                const PathDependency *existing = (const PathDependency *)array_get(&m.dependencies, j);
                if (string_equals(&existing->name, pair->key)) duplicate = true;
            }
            if (duplicate) {
                string_append_fmt(out_error, "duplicate dependency `%s` in `%s`", pair->key, out_path->data);
                toml_free(&doc);
                manifest_free(&m);
                return false;
            }
            PathDependency *dependency = malloc(sizeof(PathDependency));
            dependency->name = string_create(pair->key);
            dependency->path = string_create(pair->s_val);
            array_push(&m.dependencies, dependency);
        }
    }

    toml_free(&doc);
    *out_manifest = m;
    return true;
}

static void append_array_toml(String *out, const char *key, const Array *arr) {
    string_append_fmt(out, "%s = [", key);
    for (size_t i = 0; i < arr->len; i++) {
        const char *val = (const char *)array_get(arr, i);
        string_append_fmt(out, "\"%s\"%s", val, (i + 1 < arr->len) ? ", " : "");
    }
    string_append_str(out, "]\n");
}

bool manifest_write_to_file(const Manifest *manifest, const char *filepath) {
    String out = string_create(NULL);

    string_append_str(&out, "[package]\n");
    string_append_fmt(&out, "name = \"%s\"\n", manifest->package.name.data);
    string_append_fmt(&out, "version = \"%s\"\n", manifest->package.version.data);
    string_append_fmt(&out, "lang = \"%s\"\n", manifest->package.lang.data);
    string_append_fmt(&out, "edition = \"%s\"\n", manifest->package.edition.data);
    string_append_fmt(&out, "target_type = \"%s\"\n\n", manifest->package.target_type.data);

    string_append_str(&out, "[build]\n");
    string_append_fmt(&out, "compiler = \"%s\"\n", manifest->build.compiler.data);
    append_array_toml(&out, "flags", &manifest->build.flags);
    append_array_toml(&out, "cflags", &manifest->build.cflags);
    append_array_toml(&out, "cxxflags", &manifest->build.cxxflags);
    append_array_toml(&out, "ldflags", &manifest->build.ldflags);
    append_array_toml(&out, "include_dirs", &manifest->build.include_dirs);
    string_append_fmt(&out, "src_dir = \"%s\"\n", manifest->build.src_dir.data);
    string_append_fmt(&out, "target_dir = \"%s\"\n", manifest->build.target_dir.data);
    append_array_toml(&out, "libs", &manifest->build.libs);
    append_array_toml(&out, "pkg_config", &manifest->build.pkg_config);
    string_append_str(&out, "\n");

    string_append_str(&out, "[profile.debug]\n");
    string_append_fmt(&out, "opt_level = %d\n", manifest->profile_debug.opt_level);
    string_append_fmt(&out, "debug_info = %s\n", manifest->profile_debug.debug_info ? "true" : "false");
    append_array_toml(&out, "flags", &manifest->profile_debug.flags);
    string_append_str(&out, "\n");

    string_append_str(&out, "[profile.release]\n");
    string_append_fmt(&out, "opt_level = %d\n", manifest->profile_release.opt_level);
    string_append_fmt(&out, "debug_info = %s\n", manifest->profile_release.debug_info ? "true" : "false");
    append_array_toml(&out, "flags", &manifest->profile_release.flags);

    if (manifest->dependencies.len > 0) {
        string_append_str(&out, "\n[dependencies]\n");
        for (size_t i = 0; i < manifest->dependencies.len; i++) {
            const PathDependency *dependency = (const PathDependency *)array_get(&manifest->dependencies, i);
            string_append_fmt(&out, "%s = \"%s\"\n", dependency->name.data, dependency->path.data);
        }
    }

    bool res = fs_write_file(filepath, out.data);
    string_free(&out);
    return res;
}

void manifest_free(Manifest *manifest) {
    string_free(&manifest->package.name);
    string_free(&manifest->package.version);
    string_free(&manifest->package.lang);
    string_free(&manifest->package.edition);
    string_free(&manifest->package.target_type);

    string_free(&manifest->build.compiler);
    string_array_free(&manifest->build.flags);
    string_array_free(&manifest->build.cflags);
    string_array_free(&manifest->build.cxxflags);
    string_array_free(&manifest->build.ldflags);
    string_array_free(&manifest->build.include_dirs);
    string_free(&manifest->build.src_dir);
    string_free(&manifest->build.target_dir);
    string_array_free(&manifest->build.libs);
    string_array_free(&manifest->build.pkg_config);

    for (size_t i = 0; i < manifest->dependencies.len; i++) {
        PathDependency *dependency = (PathDependency *)array_get(&manifest->dependencies, i);
        string_free(&dependency->name);
        string_free(&dependency->path);
        free(dependency);
    }
    array_free(&manifest->dependencies);

    string_array_free(&manifest->profile_debug.flags);
    string_array_free(&manifest->profile_release.flags);
}
