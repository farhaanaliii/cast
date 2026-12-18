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
    m.build.sources = string_array_create();
    m.build.exclude = string_array_create();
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

typedef struct {
    const char *section;
    const char *key;
    TomlType type;
} KeySpec;

static const KeySpec key_specs[] = {
    { "package", "name", TOML_STRING },
    { "package", "version", TOML_STRING },
    { "package", "lang", TOML_STRING },
    { "package", "edition", TOML_STRING },
    { "package", "target_type", TOML_STRING },
    { "build", "compiler", TOML_STRING },
    { "build", "flags", TOML_ARRAY },
    { "build", "cflags", TOML_ARRAY },
    { "build", "cxxflags", TOML_ARRAY },
    { "build", "ldflags", TOML_ARRAY },
    { "build", "include_dirs", TOML_ARRAY },
    { "build", "src_dir", TOML_STRING },
    { "build", "target_dir", TOML_STRING },
    { "build", "libs", TOML_ARRAY },
    { "build", "pkg_config", TOML_ARRAY },
    { "build", "sources", TOML_ARRAY },
    { "build", "exclude", TOML_ARRAY },
    { "profile.debug", "opt_level", TOML_NUMBER },
    { "profile.debug", "debug_info", TOML_BOOL },
    { "profile.debug", "flags", TOML_ARRAY },
    { "profile.release", "opt_level", TOML_NUMBER },
    { "profile.release", "debug_info", TOML_BOOL },
    { "profile.release", "flags", TOML_ARRAY },
};

static const char *type_name(TomlType type) {
    switch (type) {
        case TOML_STRING: return "a string";
        case TOML_NUMBER: return "an integer";
        case TOML_BOOL: return "a boolean";
        case TOML_ARRAY: return "an array of strings";
    }
    return "a value";
}

static bool value_in(const char *value, const char *const *options, size_t count) {
    for (size_t i = 0; i < count; i++) {
        if (strcmp(value, options[i]) == 0) return true;
    }
    return false;
}

static bool validate_manifest(const TomlDoc *doc, const char *path, String *out_error) {
    static const char *const sections[] = { "package", "build", "profile.debug", "profile.release", "dependencies" };
    for (size_t i = 0; i < doc->sections.len; i++) {
        const TomlSection *sec = (const TomlSection *)array_get(&doc->sections, i);
        if (sec->name[0] == '\0') {
            if (sec->pairs.len > 0) {
                const TomlPair *pair = (const TomlPair *)array_get(&sec->pairs, 0);
                string_append_fmt(out_error, "invalid manifest in `%s`: line %d: key `%s` is outside any section, expected [package], [build], [profile.debug], [profile.release], or [dependencies]", path, pair->line, pair->key);
                return false;
            }
            continue;
        }
        if (!value_in(sec->name, sections, sizeof(sections) / sizeof(sections[0]))) {
            string_append_fmt(out_error, "invalid manifest in `%s`: line %d: unknown section [%s]", path, sec->line, sec->name);
            return false;
        }
        bool is_dependencies = strcmp(sec->name, "dependencies") == 0;
        for (size_t j = 0; j < sec->pairs.len; j++) {
            const TomlPair *pair = (const TomlPair *)array_get(&sec->pairs, j);
            TomlType expected = TOML_STRING;
            bool known = is_dependencies;
            for (size_t k = 0; !known && k < sizeof(key_specs) / sizeof(key_specs[0]); k++) {
                if (strcmp(key_specs[k].section, sec->name) == 0 && strcmp(key_specs[k].key, pair->key) == 0) {
                    expected = key_specs[k].type;
                    known = true;
                }
            }
            if (!known) {
                string_append_fmt(out_error, "invalid manifest in `%s`: line %d: unknown key `%s` in [%s]", path, pair->line, pair->key, sec->name);
                return false;
            }
            if (pair->type != expected) {
                string_append_fmt(out_error, "invalid manifest in `%s`: line %d: key `%s` in [%s] must be %s", path, pair->line, pair->key, sec->name, type_name(expected));
                return false;
            }
            if (expected == TOML_STRING && pair->s_val[0] == '\0') {
                string_append_fmt(out_error, "invalid manifest in `%s`: line %d: key `%s` in [%s] must not be empty", path, pair->line, pair->key, sec->name);
                return false;
            }
            if (strcmp(pair->key, "opt_level") == 0 && (pair->n_val < 0 || pair->n_val > 3)) {
                string_append_fmt(out_error, "invalid manifest in `%s`: line %d: key `opt_level` in [%s] must be between 0 and 3, got %ld", path, pair->line, sec->name, pair->n_val);
                return false;
            }
        }
    }

    const TomlSection *pkg_sec = toml_get_section(doc, "package");
    if (!pkg_sec) {
        string_append_fmt(out_error, "invalid manifest in `%s`: missing required section [package]", path);
        return false;
    }
    static const char *const required[] = { "name", "version", "lang", "edition", "target_type" };
    for (size_t i = 0; i < sizeof(required) / sizeof(required[0]); i++) {
        if (!toml_find_pair(pkg_sec, required[i])) {
            string_append_fmt(out_error, "invalid manifest in `%s`: missing required key `%s` in [package]", path, required[i]);
            return false;
        }
    }

    const char *lang = toml_find_pair(pkg_sec, "lang")->s_val;
    bool is_c = strcmp(lang, "c") == 0 || strcmp(lang, "C") == 0;
    bool is_cpp = strcmp(lang, "cpp") == 0 || strcmp(lang, "CPP") == 0;
    if (!is_c && !is_cpp) {
        string_append_fmt(out_error, "invalid manifest in `%s`: key `lang` in [package] must be \"c\" or \"cpp\", got \"%s\"", path, lang);
        return false;
    }
    static const char *const c_editions[] = { "c89", "c90", "c99", "c11", "c17", "c23", "gnu89", "gnu90", "gnu99", "gnu11", "gnu17", "gnu23" };
    static const char *const cpp_editions[] = { "c++98", "c++03", "c++11", "c++14", "c++17", "c++20", "c++23", "c++26", "gnu++98", "gnu++03", "gnu++11", "gnu++14", "gnu++17", "gnu++20", "gnu++23", "gnu++26" };
    const char *edition = toml_find_pair(pkg_sec, "edition")->s_val;
    bool edition_ok = is_c ? value_in(edition, c_editions, sizeof(c_editions) / sizeof(c_editions[0]))
                           : value_in(edition, cpp_editions, sizeof(cpp_editions) / sizeof(cpp_editions[0]));
    if (!edition_ok) {
        string_append_fmt(out_error, "invalid manifest in `%s`: key `edition` in [package] is not a supported %s edition, got \"%s\"", path, is_c ? "C" : "C++", edition);
        return false;
    }
    const TomlSection *bld_sec = toml_get_section(doc, "build");
    const TomlPair *sources_pair = bld_sec ? toml_find_pair(bld_sec, "sources") : NULL;
    const TomlPair *exclude_pair = bld_sec ? toml_find_pair(bld_sec, "exclude") : NULL;
    if (sources_pair && exclude_pair) {
        string_append_fmt(out_error, "invalid manifest in `%s`: line %d: `sources` and `exclude` in [build] cannot be used together, an exact source list needs no exclude", path, exclude_pair->line);
        return false;
    }
    if (sources_pair && sources_pair->a_val.len == 0) {
        string_append_fmt(out_error, "invalid manifest in `%s`: line %d: `sources` in [build] must not be empty", path, sources_pair->line);
        return false;
    }
    if (exclude_pair && exclude_pair->a_val.len == 0) {
        string_append_fmt(out_error, "invalid manifest in `%s`: line %d: `exclude` in [build] must not be empty", path, exclude_pair->line);
        return false;
    }

    static const char *const target_types[] = { "bin", "staticlib", "dylib", "sharedlib", "cdylib", "dll" };
    const char *target_type = toml_find_pair(pkg_sec, "target_type")->s_val;
    if (!value_in(target_type, target_types, sizeof(target_types) / sizeof(target_types[0]))) {
        string_append_fmt(out_error, "invalid manifest in `%s`: key `target_type` in [package] must be \"bin\", \"staticlib\", or \"dylib\", got \"%s\"", path, target_type);
        return false;
    }
    return true;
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

    TomlDoc doc;
    String parse_error = string_create(NULL);
    bool parsed = toml_parse(content.data, &doc, &parse_error);
    string_free(&content);
    if (!parsed) {
        string_append_fmt(out_error, "invalid manifest in `%s`: %s", out_path->data, parse_error.data);
        string_free(&parse_error);
        return false;
    }
    string_free(&parse_error);

    if (!validate_manifest(&doc, out_path->data, out_error)) {
        toml_free(&doc);
        return false;
    }

    const TomlSection *pkg_sec = toml_get_section(&doc, "package");
    const TomlSection *bld_sec = toml_get_section(&doc, "build");
    const TomlSection *dbg_sec = toml_get_section(&doc, "profile.debug");
    const TomlSection *rel_sec = toml_get_section(&doc, "profile.release");

    Manifest m;
    m.package.name = string_create(toml_find_pair(pkg_sec, "name")->s_val);
    m.package.version = string_create(toml_find_pair(pkg_sec, "version")->s_val);
    m.package.lang = string_create(toml_find_pair(pkg_sec, "lang")->s_val);
    m.package.edition = string_create(toml_find_pair(pkg_sec, "edition")->s_val);
    m.package.target_type = string_create(toml_find_pair(pkg_sec, "target_type")->s_val);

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
    m.build.sources = toml_get_string_array(bld_sec, "sources");
    m.build.exclude = toml_get_string_array(bld_sec, "exclude");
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
    if (manifest->build.sources.len > 0) append_array_toml(&out, "sources", &manifest->build.sources);
    if (manifest->build.exclude.len > 0) append_array_toml(&out, "exclude", &manifest->build.exclude);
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
    string_array_free(&manifest->build.sources);
    string_array_free(&manifest->build.exclude);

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
