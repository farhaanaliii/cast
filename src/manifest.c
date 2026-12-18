#include "manifest.h"
#include "toml.h"
#include "fs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stddef.h>

static void platform_init(PlatformConfig *platform);
static void platform_free(PlatformConfig *platform);
static bool parse_platform_section(const TomlSection *sec, const char *context, bool allow_generate_lines, PlatformConfig *out_platform, String *out_error);
static bool platform_is_empty(const PlatformConfig *platform);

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
    m.build.extra_sources = string_array_create();
    m.build.generate_file = string_create(NULL);
    m.build.generate_lines = string_array_create();
    m.build.defines = string_array_create();
    m.build.public_defines = string_array_create();
    m.build.subsystem = string_create(NULL);
    m.build.resources = string_array_create();
    for (int i = 0; i < 3; i++) platform_init(&m.build.platforms[i]);
    m.dependencies = array_create(4);
    m.registries = array_create(2);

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

int recipe_current_platform(void) {
#if defined(_WIN32)
    return 0;
#elif defined(__APPLE__)
    return 2;
#else
    return 1;
#endif
}

const char *recipe_platform_name(int platform) {
    static const char *const names[] = { "windows", "linux", "macos" };
    return names[platform];
}

static void platform_init(PlatformConfig *platform) {
    platform->sources = string_array_create();
    platform->defines = string_array_create();
    platform->public_defines = string_array_create();
    platform->libs = string_array_create();
    platform->pkg_config = string_array_create();
    platform->flags = string_array_create();
    platform->ldflags = string_array_create();
    platform->include_dirs = string_array_create();
    platform->generate_lines = string_array_create();
    platform->resources = string_array_create();
    platform->subsystem = string_create(NULL);
}

static void platform_free(PlatformConfig *platform) {
    string_array_free(&platform->sources);
    string_array_free(&platform->defines);
    string_array_free(&platform->public_defines);
    string_array_free(&platform->libs);
    string_array_free(&platform->pkg_config);
    string_array_free(&platform->flags);
    string_array_free(&platform->ldflags);
    string_array_free(&platform->include_dirs);
    string_array_free(&platform->generate_lines);
    string_array_free(&platform->resources);
    string_free(&platform->subsystem);
}

static bool platform_is_empty(const PlatformConfig *platform) {
    return platform->sources.len == 0 && platform->defines.len == 0 && platform->public_defines.len == 0 &&
           platform->libs.len == 0 && platform->pkg_config.len == 0 && platform->flags.len == 0 &&
           platform->ldflags.len == 0 && platform->include_dirs.len == 0 && platform->generate_lines.len == 0 &&
           platform->resources.len == 0 && platform->subsystem.len == 0;
}

void recipe_init(Recipe *recipe) {
    recipe->present = false;
    recipe->lang = string_create(NULL);
    recipe->edition = string_create(NULL);
    recipe->target_type = string_create(NULL);
    recipe->sources = string_array_create();
    recipe->exclude = string_array_create();
    recipe->include_dirs = string_array_create();
    recipe->defines = string_array_create();
    recipe->flags = string_array_create();
    recipe->libs = string_array_create();
    recipe->pkg_config = string_array_create();
    recipe->depends = string_array_create();
    recipe->public_defines = string_array_create();
    recipe->ldflags = string_array_create();
    recipe->subsystem = string_create(NULL);
    recipe->resources = string_array_create();
    recipe->generate_file = string_create(NULL);
    recipe->generate_lines = string_array_create();
    for (int i = 0; i < 3; i++) platform_init(&recipe->platforms[i]);
}

void recipe_free(Recipe *recipe) {
    string_free(&recipe->lang);
    string_free(&recipe->edition);
    string_free(&recipe->target_type);
    string_array_free(&recipe->sources);
    string_array_free(&recipe->exclude);
    string_array_free(&recipe->include_dirs);
    string_array_free(&recipe->defines);
    string_array_free(&recipe->flags);
    string_array_free(&recipe->libs);
    string_array_free(&recipe->pkg_config);
    string_array_free(&recipe->depends);
    string_array_free(&recipe->public_defines);
    string_array_free(&recipe->ldflags);
    string_free(&recipe->subsystem);
    string_array_free(&recipe->resources);
    string_free(&recipe->generate_file);
    string_array_free(&recipe->generate_lines);
    for (int i = 0; i < 3; i++) platform_free(&recipe->platforms[i]);
}

static void clone_string_array(const Array *src, Array *dst) {
    *dst = string_array_create();
    for (size_t i = 0; i < src->len; i++) {
        string_array_push(dst, (const char *)array_get(src, i));
    }
}

static void platform_clone(const PlatformConfig *src, PlatformConfig *dst) {
    clone_string_array(&src->sources, &dst->sources);
    clone_string_array(&src->defines, &dst->defines);
    clone_string_array(&src->public_defines, &dst->public_defines);
    clone_string_array(&src->libs, &dst->libs);
    clone_string_array(&src->pkg_config, &dst->pkg_config);
    clone_string_array(&src->flags, &dst->flags);
    clone_string_array(&src->ldflags, &dst->ldflags);
    clone_string_array(&src->include_dirs, &dst->include_dirs);
    clone_string_array(&src->generate_lines, &dst->generate_lines);
    clone_string_array(&src->resources, &dst->resources);
    dst->subsystem = string_clone(&src->subsystem);
}

void recipe_clone(const Recipe *src, Recipe *dst) {
    dst->present = src->present;
    dst->lang = string_clone(&src->lang);
    dst->edition = string_clone(&src->edition);
    dst->target_type = string_clone(&src->target_type);
    clone_string_array(&src->sources, &dst->sources);
    clone_string_array(&src->exclude, &dst->exclude);
    clone_string_array(&src->include_dirs, &dst->include_dirs);
    clone_string_array(&src->defines, &dst->defines);
    clone_string_array(&src->flags, &dst->flags);
    clone_string_array(&src->libs, &dst->libs);
    clone_string_array(&src->pkg_config, &dst->pkg_config);
    clone_string_array(&src->depends, &dst->depends);
    clone_string_array(&src->public_defines, &dst->public_defines);
    clone_string_array(&src->ldflags, &dst->ldflags);
    dst->subsystem = string_clone(&src->subsystem);
    clone_string_array(&src->resources, &dst->resources);
    dst->generate_file = string_clone(&src->generate_file);
    clone_string_array(&src->generate_lines, &dst->generate_lines);
    for (int i = 0; i < 3; i++) platform_clone(&src->platforms[i], &dst->platforms[i]);
}

const Registry *manifest_find_registry(const Manifest *manifest, const char *name) {
    for (size_t i = 0; i < manifest->registries.len; i++) {
        const Registry *registry = (const Registry *)array_get(&manifest->registries, i);
        if (string_equals(&registry->name, name)) return registry;
    }
    return NULL;
}

bool cast_valid_remote(const char *url) {
    if (!url || url[0] == '\0' || url[0] == '-') return false;
    for (const char *p = url; *p; p++) {
        if (isspace((unsigned char)*p) || (unsigned char)*p < 0x20 || *p == '"' || *p == '\'') return false;
    }
    const char *scheme_end = strstr(url, "://");
    if (scheme_end) {
        if (scheme_end == url) return false;
        for (const char *p = url; p < scheme_end; p++) {
            if (!isalnum((unsigned char)*p) && *p != '+' && *p != '-' && *p != '.') return false;
        }
        const char *authority = scheme_end + 3;
        const char *slash = strchr(authority, '/');
        const char *at = strchr(authority, '@');
        if (at && (!slash || at < slash)) {
            /* Credentials in a URL would land in the lockfile and logs. */
            for (const char *p = authority; p < at; p++) {
                if (*p == ':') return false;
            }
        }
        if (authority[0] == '\0' || (slash && slash == authority)) return false;
    }
    return true;
}

bool cast_valid_tag(const char *tag) {
    if (!tag || tag[0] == '\0' || tag[0] == '-' || tag[0] == '.' || tag[0] == '/') return false;
    if (strstr(tag, "..") || strstr(tag, "@{")) return false;
    size_t len = strlen(tag);
    if (tag[len - 1] == '/' || tag[len - 1] == '.') return false;
    for (const char *p = tag; *p; p++) {
        if (isspace((unsigned char)*p) || (unsigned char)*p < 0x20) return false;
        if (strchr("~^:?*[\\", *p)) return false;
    }
    return true;
}

bool cast_valid_rev(const char *rev, bool full) {
    if (!rev) return false;
    size_t len = strlen(rev);
    if (full) {
        if (len != 40 && len != 64) return false;
    } else if (len < 4 || len > 64) {
        return false;
    }
    for (size_t i = 0; i < len; i++) {
        if (!isxdigit((unsigned char)rev[i])) return false;
    }
    return true;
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
    { "build", "defines", TOML_ARRAY },
    { "build", "public_defines", TOML_ARRAY },
    { "build", "subsystem", TOML_STRING },
    { "build", "resources", TOML_ARRAY },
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

static bool valid_lang_edition_target(const char *lang, const char *edition, const char *target_type,
                                      const char *context, int lang_line, int edition_line, int target_line,
                                      const char *where, String *out_error) {
    bool is_c = strcmp(lang, "c") == 0 || strcmp(lang, "C") == 0;
    bool is_cpp = strcmp(lang, "cpp") == 0 || strcmp(lang, "CPP") == 0;
    if (!is_c && !is_cpp) {
        string_append_fmt(out_error, "%s: line %d: key `lang` in %s must be \"c\" or \"cpp\", got \"%s\"", context, lang_line, where, lang);
        return false;
    }
    static const char *const c_editions[] = { "c89", "c90", "c99", "c11", "c17", "c23", "gnu89", "gnu90", "gnu99", "gnu11", "gnu17", "gnu23" };
    static const char *const cpp_editions[] = { "c++98", "c++03", "c++11", "c++14", "c++17", "c++20", "c++23", "c++26", "gnu++98", "gnu++03", "gnu++11", "gnu++14", "gnu++17", "gnu++20", "gnu++23", "gnu++26" };
    bool edition_ok = is_c ? value_in(edition, c_editions, sizeof(c_editions) / sizeof(c_editions[0]))
                           : value_in(edition, cpp_editions, sizeof(cpp_editions) / sizeof(cpp_editions[0]));
    if (!edition_ok) {
        string_append_fmt(out_error, "%s: line %d: key `edition` in %s is not a supported %s edition, got \"%s\"", context, edition_line, where, is_c ? "C" : "C++", edition);
        return false;
    }
    static const char *const target_types[] = { "bin", "staticlib", "dylib", "sharedlib", "cdylib", "dll" };
    if (!value_in(target_type, target_types, sizeof(target_types) / sizeof(target_types[0]))) {
        string_append_fmt(out_error, "%s: line %d: key `target_type` in %s must be \"bin\", \"staticlib\", or \"dylib\", got \"%s\"", context, target_line, where, target_type);
        return false;
    }
    return true;
}

static bool recipe_relative_path(const char *entry) {
    if (!entry || entry[0] == '\0') return false;
    if (entry[0] == '/' || entry[0] == '\\') return false;
    if (isalpha((unsigned char)entry[0]) && entry[1] == ':') return false;
    const char *p = entry;
    while (*p) {
        while (*p == '/' || *p == '\\') p++;
        if (!*p) break;
        const char *start = p;
        while (*p && *p != '/' && *p != '\\') p++;
        if ((size_t)(p - start) == 2 && start[0] == '.' && start[1] == '.') return false;
    }
    return true;
}

static bool valid_subsystem(const char *value) {
    return strcmp(value, "gui") == 0 || strcmp(value, "console") == 0;
}

static bool valid_resource_path(const char *entry) {
    size_t len = strlen(entry);
    return recipe_relative_path(entry) && len > 3 &&
           (strcmp(entry + len - 3, ".rc") == 0 || strcmp(entry + len - 3, ".RC") == 0);
}

/* A pkg_config entry is a package name, optionally followed by
 * "|<install hint>" shown when the package is missing. */
static bool valid_pkg_config_entry(const char *entry) {
    const char *bar = strchr(entry, '|');
    size_t name_len = bar ? (size_t)(bar - entry) : strlen(entry);
    if (name_len == 0) return false;
    if (bar && bar[1] == '\0') return false;
    for (size_t i = 0; i < name_len; i++) {
        char c = entry[i];
        if (!isalnum((unsigned char)c) && c != '.' && c != '_' && c != '+' && c != '-') return false;
    }
    return true;
}

typedef struct {
    const char *key;
    TomlType type;
    size_t offset;
} RecipeKeySpec;

bool recipe_parse_section(const TomlSection *sec, const char *context, Recipe *out_recipe, String *out_error) {
    recipe_init(out_recipe);
    static const RecipeKeySpec specs[] = {
        { "lang", TOML_STRING, offsetof(Recipe, lang) },
        { "edition", TOML_STRING, offsetof(Recipe, edition) },
        { "target_type", TOML_STRING, offsetof(Recipe, target_type) },
        { "sources", TOML_ARRAY, offsetof(Recipe, sources) },
        { "exclude", TOML_ARRAY, offsetof(Recipe, exclude) },
        { "include_dirs", TOML_ARRAY, offsetof(Recipe, include_dirs) },
        { "defines", TOML_ARRAY, offsetof(Recipe, defines) },
        { "flags", TOML_ARRAY, offsetof(Recipe, flags) },
        { "libs", TOML_ARRAY, offsetof(Recipe, libs) },
        { "pkg_config", TOML_ARRAY, offsetof(Recipe, pkg_config) },
        { "depends", TOML_ARRAY, offsetof(Recipe, depends) },
        { "public_defines", TOML_ARRAY, offsetof(Recipe, public_defines) },
        { "ldflags", TOML_ARRAY, offsetof(Recipe, ldflags) },
        { "subsystem", TOML_STRING, offsetof(Recipe, subsystem) },
        { "resources", TOML_ARRAY, offsetof(Recipe, resources) },
    };
    String where = string_create(NULL);
    string_append_fmt(&where, "[%s]", sec->name);
    bool any = false;
    for (size_t i = 0; i < sizeof(specs) / sizeof(specs[0]); i++) {
        const TomlPair *pair = toml_find_pair(sec, specs[i].key);
        if (!pair) continue;
        any = true;
        if (pair->type != specs[i].type) {
            string_append_fmt(out_error, "%s: line %d: key `%s` in %s must be %s", context, pair->line, specs[i].key, where.data, type_name(specs[i].type));
            string_free(&where);
            recipe_free(out_recipe);
            return false;
        }
        if (specs[i].type == TOML_STRING) {
            if (pair->s_val[0] == '\0') {
                string_append_fmt(out_error, "%s: line %d: key `%s` in %s must not be empty", context, pair->line, specs[i].key, where.data);
                string_free(&where);
                recipe_free(out_recipe);
                return false;
            }
            char *field = (char *)out_recipe + specs[i].offset;
            String *dst;
            memcpy(&dst, &field, sizeof(dst));
            string_free(dst);
            *dst = string_create(pair->s_val);
        } else {
            char *field = (char *)out_recipe + specs[i].offset;
            Array *dst;
            memcpy(&dst, &field, sizeof(dst));
            for (size_t j = 0; j < pair->a_val.len; j++) {
                const char *entry = (const char *)array_get(&pair->a_val, j);
                if (entry[0] == '\0') {
                    string_append_fmt(out_error, "%s: line %d: key `%s` in %s must not contain empty entries", context, pair->line, specs[i].key, where.data);
                    string_free(&where);
                    recipe_free(out_recipe);
                    return false;
                }
                if (strcmp(specs[i].key, "resources") == 0 && !valid_resource_path(entry)) {
                    string_append_fmt(out_error, "%s: line %d: invalid `resources` entry `%s` in %s: expected a relative .rc path inside the dependency, without `..`", context, pair->line, entry, where.data);
                    string_free(&where);
                    recipe_free(out_recipe);
                    return false;
                }
                if (strcmp(specs[i].key, "pkg_config") == 0 && !valid_pkg_config_entry(entry)) {
                    string_append_fmt(out_error, "%s: line %d: invalid `pkg_config` entry `%s` in %s: expected a package name, optionally followed by `|<install hint>`", context, pair->line, entry, where.data);
                    string_free(&where);
                    recipe_free(out_recipe);
                    return false;
                }
                if ((strcmp(specs[i].key, "sources") == 0 || strcmp(specs[i].key, "exclude") == 0 ||
                     strcmp(specs[i].key, "include_dirs") == 0) && !recipe_relative_path(entry)) {
                    string_append_fmt(out_error, "%s: line %d: invalid `%s` entry `%s` in %s: expected a relative path inside the dependency, without `..`", context, pair->line, specs[i].key, entry, where.data);
                    string_free(&where);
                    recipe_free(out_recipe);
                    return false;
                }
                if ((strcmp(specs[i].key, "defines") == 0 || strcmp(specs[i].key, "public_defines") == 0) && entry[0] == '-') {
                    string_append_fmt(out_error, "%s: line %d: invalid `defines` entry `%s` in %s: write the macro without `-D`", context, pair->line, entry, where.data);
                    string_free(&where);
                    recipe_free(out_recipe);
                    return false;
                }
                if (strcmp(specs[i].key, "depends") == 0) {
                    bool valid_name = true;
                    for (const char *q = entry; *q; q++) {
                        if (!isalnum((unsigned char)*q) && *q != '-' && *q != '_') valid_name = false;
                    }
                    if (!valid_name || string_array_contains(dst, entry)) {
                        string_append_fmt(out_error, "%s: line %d: invalid `depends` entry `%s` in %s: expected a unique package name", context, pair->line, entry, where.data);
                        string_free(&where);
                        recipe_free(out_recipe);
                        return false;
                    }
                }
                string_array_push(dst, entry);
            }
        }
    }
    if (!any) {
        string_free(&where);
        return true;
    }
    out_recipe->present = true;
    static const char *const required[] = { "lang", "edition", "target_type" };
    for (size_t i = 0; i < sizeof(required) / sizeof(required[0]); i++) {
        if (!toml_find_pair(sec, required[i])) {
            string_append_fmt(out_error, "%s: line %d: partial recipe in %s: key `%s` is required when any recipe field is present", context, sec->line, where.data, required[i]);
            string_free(&where);
            recipe_free(out_recipe);
            return false;
        }
    }
    const TomlPair *sources_pair = toml_find_pair(sec, "sources");
    const TomlPair *exclude_pair = toml_find_pair(sec, "exclude");
    if (sources_pair && exclude_pair) {
        string_append_fmt(out_error, "%s: line %d: `sources` and `exclude` in %s cannot be used together, an exact source list needs no exclude", context, exclude_pair->line, where.data);
        string_free(&where);
        recipe_free(out_recipe);
        return false;
    }
    if (sources_pair && sources_pair->a_val.len == 0) {
        string_append_fmt(out_error, "%s: line %d: `sources` in %s must not be empty", context, sources_pair->line, where.data);
        string_free(&where);
        recipe_free(out_recipe);
        return false;
    }
    if (exclude_pair && exclude_pair->a_val.len == 0) {
        string_append_fmt(out_error, "%s: line %d: `exclude` in %s must not be empty", context, exclude_pair->line, where.data);
        string_free(&where);
        recipe_free(out_recipe);
        return false;
    }
    const TomlPair *depends_pair = toml_find_pair(sec, "depends");
    if (depends_pair && depends_pair->a_val.len == 0) {
        string_append_fmt(out_error, "%s: line %d: `depends` in %s must not be empty", context, depends_pair->line, where.data);
        string_free(&where);
        recipe_free(out_recipe);
        return false;
    }
    const TomlPair *subsystem_pair = toml_find_pair(sec, "subsystem");
    if (subsystem_pair && !valid_subsystem(subsystem_pair->s_val)) {
        string_append_fmt(out_error, "%s: line %d: key `subsystem` in %s must be \"gui\" or \"console\", got \"%s\"", context, subsystem_pair->line, where.data, subsystem_pair->s_val);
        string_free(&where);
        recipe_free(out_recipe);
        return false;
    }
    bool ok = valid_lang_edition_target(out_recipe->lang.data, out_recipe->edition.data, out_recipe->target_type.data,
                                        context, toml_find_pair(sec, "lang")->line, toml_find_pair(sec, "edition")->line,
                                        toml_find_pair(sec, "target_type")->line, where.data, out_error);
    string_free(&where);
    if (!ok) recipe_free(out_recipe);
    return ok;
}

static bool parse_append_array(const TomlSection *sec, const TomlPair *pair, const char *context, Array *dst, bool relative_paths, bool defines, String *out_error) {
    if (pair->type != TOML_ARRAY) {
        string_append_fmt(out_error, "%s: line %d: key `%s` in [%s] must be an array of strings", context, pair->line, pair->key, sec->name);
        return false;
    }
    if (pair->a_val.len == 0) {
        string_append_fmt(out_error, "%s: line %d: key `%s` in [%s] must not be empty", context, pair->line, pair->key, sec->name);
        return false;
    }
    for (size_t i = 0; i < pair->a_val.len; i++) {
        const char *entry = (const char *)array_get(&pair->a_val, i);
        if (entry[0] == '\0' && strcmp(pair->key, "lines") != 0 && strcmp(pair->key, "generate_lines") != 0) {
            string_append_fmt(out_error, "%s: line %d: key `%s` in [%s] must not contain empty entries", context, pair->line, pair->key, sec->name);
            return false;
        }
        if (relative_paths && !recipe_relative_path(entry)) {
            string_append_fmt(out_error, "%s: line %d: invalid `%s` entry `%s` in [%s]: expected a relative path inside the dependency, without `..`", context, pair->line, pair->key, entry, sec->name);
            return false;
        }
        if (defines && entry[0] == '-') {
            string_append_fmt(out_error, "%s: line %d: invalid `defines` entry `%s` in [%s]: write the macro without `-D`", context, pair->line, entry, sec->name);
            return false;
        }
        if (strcmp(pair->key, "resources") == 0 && !valid_resource_path(entry)) {
            string_append_fmt(out_error, "%s: line %d: invalid `resources` entry `%s` in [%s]: expected a relative .rc path without `..`", context, pair->line, entry, sec->name);
            return false;
        }
        if (strcmp(pair->key, "pkg_config") == 0 && !valid_pkg_config_entry(entry)) {
            string_append_fmt(out_error, "%s: line %d: invalid `pkg_config` entry `%s` in [%s]: expected a package name, optionally followed by `|<install hint>`", context, pair->line, entry, sec->name);
            return false;
        }
        string_array_push(dst, entry);
    }
    return true;
}

/* Shared append-only platform section parser for native manifests
 * and recipes. Native sections have no generated file, so
 * generate_lines is recipe-only. */
static bool parse_platform_section(const TomlSection *sec, const char *context, bool allow_generate_lines, PlatformConfig *out_platform, String *out_error) {
    platform_init(out_platform);
    if (sec->pairs.len == 0) {
        string_append_fmt(out_error, "%s: line %d: [%s] must not be empty", context, sec->line, sec->name);
        platform_free(out_platform);
        return false;
    }
    for (size_t i = 0; i < sec->pairs.len; i++) {
        const TomlPair *pair = (const TomlPair *)array_get(&sec->pairs, i);
        if (strcmp(pair->key, "subsystem") == 0) {
            if (pair->type != TOML_STRING || !valid_subsystem(pair->s_val)) {
                string_append_fmt(out_error, "%s: line %d: key `subsystem` in [%s] must be \"gui\" or \"console\"", context, pair->line, sec->name);
                platform_free(out_platform);
                return false;
            }
            string_free(&out_platform->subsystem);
            out_platform->subsystem = string_create(pair->s_val);
            continue;
        }
        Array *dst = NULL;
        bool relative_paths = false;
        bool defines = false;
        if (strcmp(pair->key, "sources") == 0) { dst = &out_platform->sources; relative_paths = true; }
        else if (strcmp(pair->key, "defines") == 0) { dst = &out_platform->defines; defines = true; }
        else if (strcmp(pair->key, "public_defines") == 0) { dst = &out_platform->public_defines; defines = true; }
        else if (strcmp(pair->key, "libs") == 0) { dst = &out_platform->libs; }
        else if (strcmp(pair->key, "pkg_config") == 0) { dst = &out_platform->pkg_config; }
        else if (strcmp(pair->key, "flags") == 0) { dst = &out_platform->flags; }
        else if (strcmp(pair->key, "ldflags") == 0) { dst = &out_platform->ldflags; }
        else if (strcmp(pair->key, "include_dirs") == 0) { dst = &out_platform->include_dirs; relative_paths = true; }
        else if (strcmp(pair->key, "resources") == 0) { dst = &out_platform->resources; }
        else if (allow_generate_lines && strcmp(pair->key, "generate_lines") == 0) { dst = &out_platform->generate_lines; }
        else {
            string_append_fmt(out_error, "%s: line %d: unknown key `%s` in [%s], platform sections only append sources, defines, public_defines, libs, pkg_config, flags, ldflags, include_dirs, resources, or subsystem%s", context, pair->line, pair->key, sec->name, allow_generate_lines ? ", or generate_lines" : "");
            platform_free(out_platform);
            return false;
        }
        if (!parse_append_array(sec, pair, context, dst, relative_paths, defines, out_error)) {
            platform_free(out_platform);
            return false;
        }
    }
    return true;
}

bool recipe_parse_subsection(const TomlSection *sec, const char *prefix, const char *context, Recipe *recipe, String *out_error) {
    size_t prefix_len = strlen(prefix);
    if (strncmp(sec->name, prefix, prefix_len) != 0 || sec->name[prefix_len] != '.') {
        string_append_fmt(out_error, "%s: line %d: unknown section [%s]", context, sec->line, sec->name);
        return false;
    }
    const char *rest = sec->name + prefix_len + 1;
    if (strcmp(rest, "generate") == 0) {
        if (recipe->generate_file.len > 0) {
            string_append_fmt(out_error, "%s: line %d: duplicate [%s] section for one recipe", context, sec->line, sec->name);
            return false;
        }
        for (size_t i = 0; i < sec->pairs.len; i++) {
            const TomlPair *pair = (const TomlPair *)array_get(&sec->pairs, i);
            if (strcmp(pair->key, "file") == 0) {
                if (pair->type != TOML_STRING || pair->s_val[0] == '\0') {
                    string_append_fmt(out_error, "%s: line %d: key `file` in [%s] must be a non-empty string", context, pair->line, sec->name);
                    return false;
                }
                if (!recipe_relative_path(pair->s_val)) {
                    string_append_fmt(out_error, "%s: line %d: invalid `file` entry `%s` in [%s]: expected a safe relative path without `..`", context, pair->line, pair->s_val, sec->name);
                    return false;
                }
                string_free(&recipe->generate_file);
                recipe->generate_file = string_create(pair->s_val);
            } else if (strcmp(pair->key, "lines") == 0) {
                if (!parse_append_array(sec, pair, context, &recipe->generate_lines, false, false, out_error)) return false;
            } else {
                string_append_fmt(out_error, "%s: line %d: unknown key `%s` in [%s], expected `file` or `lines`", context, pair->line, pair->key, sec->name);
                return false;
            }
        }
        if (recipe->generate_file.len == 0 || recipe->generate_lines.len == 0) {
            string_append_fmt(out_error, "%s: line %d: [%s] needs both `file` and `lines`", context, sec->line, sec->name);
            return false;
        }
        return true;
    }
    if (strncmp(rest, "platforms.", 10) == 0) {
        const char *platform_name = rest + 10;
        int platform = -1;
        for (int i = 0; i < 3; i++) {
            if (strcmp(platform_name, recipe_platform_name(i)) == 0) platform = i;
        }
        if (platform < 0) {
            string_append_fmt(out_error, "%s: line %d: unknown platform `%s` in [%s], expected windows, linux, or macos", context, sec->line, platform_name, sec->name);
            return false;
        }
        if (!platform_is_empty(&recipe->platforms[platform])) {
            string_append_fmt(out_error, "%s: line %d: duplicate [%s] section for one recipe", context, sec->line, sec->name);
            return false;
        }
        PlatformConfig parsed;
        if (!parse_platform_section(sec, context, true, &parsed, out_error)) return false;
        platform_free(&recipe->platforms[platform]);
        recipe->platforms[platform] = parsed;
        return true;
    }
    string_append_fmt(out_error, "%s: line %d: unknown section [%s], expected [%s.generate] or [%s.platforms.windows|linux|macos]", context, sec->line, sec->name, prefix, prefix);
    return false;
}

bool recipe_validate_complete(const Recipe *recipe, const char *context, const char *where, int line, String *out_error) {
    bool has_subsection = recipe->generate_file.len > 0;
    for (int i = 0; i < 3; i++) {
        const PlatformConfig *append = &recipe->platforms[i];
        if (!platform_is_empty(append)) has_subsection = true;
        if (append->generate_lines.len > 0 && recipe->generate_file.len == 0) {
            string_append_fmt(out_error, "%s: line %d: platform generate_lines in %s need a generate section with `file` and `lines`", context, line, where);
            return false;
        }
    }
    if (has_subsection && !recipe->present) {
        string_append_fmt(out_error, "%s: line %d: partial recipe in %s: lang, edition, and target_type are required when a generate or platform section is present", context, line, where);
        return false;
    }
    return true;
}

static const char *dependency_section_name(const TomlSection *sec) {
    const char *prefix = "dependencies.";
    if (strncmp(sec->name, prefix, strlen(prefix)) != 0) return NULL;
    const char *name = sec->name + strlen(prefix);
    if (name[0] == '\0' || strchr(name, '.')) return NULL;
    return name;
}

static bool validate_dependency_section(const TomlDoc *doc, const TomlSection *sec, const char *context, String *out_error) {
    static const char *const string_keys[] = { "git", "tag", "rev", "version", "registry", "lang", "edition", "target_type", "subsystem" };
    static const char *const array_keys[] = { "sources", "exclude", "include_dirs", "defines", "flags", "libs", "pkg_config", "depends", "public_defines", "ldflags", "resources" };
    for (size_t j = 0; j < sec->pairs.len; j++) {
        const TomlPair *pair = (const TomlPair *)array_get(&sec->pairs, j);
        bool is_string = value_in(pair->key, string_keys, sizeof(string_keys) / sizeof(string_keys[0]));
        bool is_array = value_in(pair->key, array_keys, sizeof(array_keys) / sizeof(array_keys[0]));
        if (!is_string && !is_array) {
            string_append_fmt(out_error, "%s: line %d: unknown key `%s` in [%s]", context, pair->line, pair->key, sec->name);
            return false;
        }
        TomlType expected = is_string ? TOML_STRING : TOML_ARRAY;
        if (pair->type != expected) {
            string_append_fmt(out_error, "%s: line %d: key `%s` in [%s] must be %s", context, pair->line, pair->key, sec->name, type_name(expected));
            return false;
        }
        if (is_string && pair->s_val[0] == '\0') {
            string_append_fmt(out_error, "%s: line %d: key `%s` in [%s] must not be empty", context, pair->line, pair->key, sec->name);
            return false;
        }
    }

    Recipe recipe;
    if (!recipe_parse_section(sec, context, &recipe, out_error)) return false;
    for (size_t i = 0; i < doc->sections.len; i++) {
        const TomlSection *sub = (const TomlSection *)array_get(&doc->sections, i);
        size_t sec_len = strlen(sec->name);
        if (strncmp(sub->name, sec->name, sec_len) == 0 && sub->name[sec_len] == '.') {
            if (!recipe_parse_subsection(sub, sec->name, context, &recipe, out_error)) {
                recipe_free(&recipe);
                return false;
            }
        }
    }
    String where = string_create(NULL);
    string_append_fmt(&where, "[%s]", sec->name);
    bool complete = recipe_validate_complete(&recipe, context, where.data, sec->line, out_error);
    string_free(&where);
    bool has_depends = recipe.depends.len > 0;
    recipe_free(&recipe);
    if (!complete) return false;

    const TomlPair *git = toml_find_pair(sec, "git");
    const TomlPair *tag = toml_find_pair(sec, "tag");
    const TomlPair *rev = toml_find_pair(sec, "rev");
    const TomlPair *version = toml_find_pair(sec, "version");
    const TomlPair *registry = toml_find_pair(sec, "registry");
    const char *name = dependency_section_name(sec);
    if (git && version) {
        string_append_fmt(out_error, "%s: line %d: dependency `%s` has both `git` and `version`, expected exactly one source", context, version->line, name);
        return false;
    }
    if (!git && !version) {
        string_append_fmt(out_error, "%s: line %d: dependency `%s` in [%s] needs `git` with `tag` or `rev`, or `version` with `registry`", context, sec->line, name, sec->name);
        return false;
    }
    if (git) {
        if (has_depends) {
            string_append_fmt(out_error, "%s: line %d: dependency `%s` with `git` must not set `depends`, recipe dependencies resolve from a registry", context, toml_find_pair(sec, "depends")->line, name);
            return false;
        }
        if (!cast_valid_remote(git->s_val)) {
            string_append_fmt(out_error, "%s: line %d: key `git` in [%s] is not a valid git URL or path, and must not contain credentials", context, git->line, sec->name);
            return false;
        }
        if (registry) {
            string_append_fmt(out_error, "%s: line %d: dependency `%s` has both `git` and `registry`, expected exactly one source", context, registry->line, name);
            return false;
        }
        if (tag && rev) {
            string_append_fmt(out_error, "%s: line %d: dependency `%s` has both `tag` and `rev`, expected exactly one", context, rev->line, name);
            return false;
        }
        if (!tag && !rev) {
            string_append_fmt(out_error, "%s: line %d: dependency `%s` with `git` needs exactly one of `tag` or `rev`", context, sec->line, name);
            return false;
        }
        if (tag && !cast_valid_tag(tag->s_val)) {
            string_append_fmt(out_error, "%s: line %d: key `tag` in [%s] is not a valid git tag name", context, tag->line, sec->name);
            return false;
        }
        if (rev && !cast_valid_rev(rev->s_val, false)) {
            string_append_fmt(out_error, "%s: line %d: key `rev` in [%s] must be a commit hash of 4 to 64 hex characters", context, rev->line, sec->name);
            return false;
        }
    } else {
        if (tag || rev) {
            const TomlPair *bad = tag ? tag : rev;
            string_append_fmt(out_error, "%s: line %d: dependency `%s` with `version` must not set `%s`", context, bad->line, name, bad->key);
            return false;
        }
        if (!registry) {
            string_append_fmt(out_error, "%s: line %d: dependency `%s` has `version` but no `registry`, add `registry = \"<name>\"` and a [registries] entry", context, version->line, name);
            return false;
        }
        const TomlSection *registries = toml_get_section(doc, "registries");
        if (!registries || !toml_find_pair(registries, registry->s_val)) {
            string_append_fmt(out_error, "%s: line %d: dependency `%s` uses registry `%s`, which is not declared in [registries]", context, registry->line, name, registry->s_val);
            return false;
        }
    }
    return true;
}

static bool validate_manifest(const TomlDoc *doc, const char *path, String *out_error) {
    String context = string_create(NULL);
    string_append_fmt(&context, "invalid manifest in `%s`", path);
    static const char *const sections[] = { "package", "build", "profile.debug", "profile.release", "dependencies", "registries" };
    for (size_t i = 0; i < doc->sections.len; i++) {
        const TomlSection *sec = (const TomlSection *)array_get(&doc->sections, i);
        if (sec->name[0] == '\0') {
            if (sec->pairs.len > 0) {
                const TomlPair *pair = (const TomlPair *)array_get(&sec->pairs, 0);
                string_append_fmt(out_error, "%s: line %d: key `%s` is outside any section, expected [package], [build], [profile.debug], [profile.release], [dependencies], [dependencies.<name>], or [registries]", context.data, pair->line, pair->key);
                string_free(&context);
                return false;
            }
            continue;
        }
        if (sec->array_table) {
            string_append_fmt(out_error, "%s: line %d: array-of-tables section [[%s]] is not allowed in Cast.toml", context.data, sec->line, sec->name);
            string_free(&context);
            return false;
        }
        if (strncmp(sec->name, "platforms.", 10) == 0) {
            const char *platform_name = sec->name + 10;
            bool known_platform = false;
            for (int p = 0; p < 3; p++) {
                if (strcmp(platform_name, recipe_platform_name(p)) == 0) known_platform = true;
            }
            if (!known_platform) {
                string_append_fmt(out_error, "%s: line %d: unknown platform `%s` in [%s], expected windows, linux, or macos", context.data, sec->line, platform_name, sec->name);
                string_free(&context);
                return false;
            }
            PlatformConfig parsed;
            if (!parse_platform_section(sec, context.data, false, &parsed, out_error)) {
                string_free(&context);
                return false;
            }
            platform_free(&parsed);
            continue;
        }
        bool is_dep_section = dependency_section_name(sec) != NULL;
        bool is_dep_subsection = false;
        if (!is_dep_section && strncmp(sec->name, "dependencies.", 13) == 0) {
            const char *rest = sec->name + 13;
            const char *dot = strchr(rest, '.');
            if (dot && dot != rest) {
                String base_name = string_create(NULL);
                string_append_fmt(&base_name, "dependencies.%.*s", (int)(dot - rest), rest);
                is_dep_subsection = toml_get_section(doc, base_name.data) != NULL;
                if (!is_dep_subsection) {
                    string_append_fmt(out_error, "%s: line %d: section [%s] has no [%s] dependency section", context.data, sec->line, sec->name, base_name.data);
                    string_free(&base_name);
                    string_free(&context);
                    return false;
                }
                string_free(&base_name);
            }
        }
        if (!is_dep_section && !is_dep_subsection && !value_in(sec->name, sections, sizeof(sections) / sizeof(sections[0]))) {
            string_append_fmt(out_error, "%s: line %d: unknown section [%s]", context.data, sec->line, sec->name);
            string_free(&context);
            return false;
        }
        if (is_dep_subsection) continue;
        if (is_dep_section) {
            if (!validate_dependency_section(doc, sec, context.data, out_error)) {
                string_free(&context);
                return false;
            }
            continue;
        }
        bool is_dependencies = strcmp(sec->name, "dependencies") == 0;
        bool is_registries = strcmp(sec->name, "registries") == 0;
        for (size_t j = 0; j < sec->pairs.len; j++) {
            const TomlPair *pair = (const TomlPair *)array_get(&sec->pairs, j);
            TomlType expected = TOML_STRING;
            bool known = is_dependencies || is_registries;
            for (size_t k = 0; !known && k < sizeof(key_specs) / sizeof(key_specs[0]); k++) {
                if (strcmp(key_specs[k].section, sec->name) == 0 && strcmp(key_specs[k].key, pair->key) == 0) {
                    expected = key_specs[k].type;
                    known = true;
                }
            }
            if (!known) {
                string_append_fmt(out_error, "%s: line %d: unknown key `%s` in [%s]", context.data, pair->line, pair->key, sec->name);
                string_free(&context);
                return false;
            }
            if (pair->type != expected) {
                string_append_fmt(out_error, "%s: line %d: key `%s` in [%s] must be %s", context.data, pair->line, pair->key, sec->name, type_name(expected));
                string_free(&context);
                return false;
            }
            if (expected == TOML_STRING && pair->s_val[0] == '\0') {
                string_append_fmt(out_error, "%s: line %d: key `%s` in [%s] must not be empty", context.data, pair->line, pair->key, sec->name);
                string_free(&context);
                return false;
            }
            if (is_registries && !cast_valid_remote(pair->s_val)) {
                string_append_fmt(out_error, "%s: line %d: registry `%s` in [registries] is not a valid git URL or path, and must not contain credentials", context.data, pair->line, pair->key);
                string_free(&context);
                return false;
            }
            if (strcmp(pair->key, "opt_level") == 0 && (pair->n_val < 0 || pair->n_val > 3)) {
                string_append_fmt(out_error, "%s: line %d: key `opt_level` in [%s] must be between 0 and 3, got %ld", context.data, pair->line, sec->name, pair->n_val);
                string_free(&context);
                return false;
            }
        }
    }

    const TomlSection *deps_sec = toml_get_section(doc, "dependencies");
    for (size_t i = 0; i < doc->sections.len; i++) {
        const TomlSection *sec = (const TomlSection *)array_get(&doc->sections, i);
        const char *name = dependency_section_name(sec);
        if (!name) continue;
        if (deps_sec && toml_find_pair(deps_sec, name)) {
            string_append_fmt(out_error, "%s: line %d: dependency `%s` is declared both in [dependencies] and [%s], expected exactly one source", context.data, sec->line, name, sec->name);
            string_free(&context);
            return false;
        }
    }

    const TomlSection *pkg_sec = toml_get_section(doc, "package");
    if (!pkg_sec) {
        string_append_fmt(out_error, "%s: missing required section [package]", context.data);
        string_free(&context);
        return false;
    }
    static const char *const required[] = { "name", "version", "lang", "edition", "target_type" };
    for (size_t i = 0; i < sizeof(required) / sizeof(required[0]); i++) {
        if (!toml_find_pair(pkg_sec, required[i])) {
            string_append_fmt(out_error, "%s: missing required key `%s` in [package]", context.data, required[i]);
            string_free(&context);
            return false;
        }
    }
    if (!valid_lang_edition_target(toml_find_pair(pkg_sec, "lang")->s_val, toml_find_pair(pkg_sec, "edition")->s_val,
                                   toml_find_pair(pkg_sec, "target_type")->s_val, context.data,
                                   toml_find_pair(pkg_sec, "lang")->line, toml_find_pair(pkg_sec, "edition")->line,
                                   toml_find_pair(pkg_sec, "target_type")->line, "[package]", out_error)) {
        string_free(&context);
        return false;
    }
    const TomlSection *bld_sec = toml_get_section(doc, "build");
    const TomlPair *sources_pair = bld_sec ? toml_find_pair(bld_sec, "sources") : NULL;
    const TomlPair *exclude_pair = bld_sec ? toml_find_pair(bld_sec, "exclude") : NULL;
    if (sources_pair && exclude_pair) {
        string_append_fmt(out_error, "%s: line %d: `sources` and `exclude` in [build] cannot be used together, an exact source list needs no exclude", context.data, exclude_pair->line);
        string_free(&context);
        return false;
    }
    if (sources_pair && sources_pair->a_val.len == 0) {
        string_append_fmt(out_error, "%s: line %d: `sources` in [build] must not be empty", context.data, sources_pair->line);
        string_free(&context);
        return false;
    }
    if (exclude_pair && exclude_pair->a_val.len == 0) {
        string_append_fmt(out_error, "%s: line %d: `exclude` in [build] must not be empty", context.data, exclude_pair->line);
        string_free(&context);
        return false;
    }
    if (bld_sec) {
        const TomlPair *subsystem_pair = toml_find_pair(bld_sec, "subsystem");
        if (subsystem_pair && !valid_subsystem(subsystem_pair->s_val)) {
            string_append_fmt(out_error, "%s: line %d: key `subsystem` in [build] must be \"gui\" or \"console\", got \"%s\"", context.data, subsystem_pair->line, subsystem_pair->s_val);
            string_free(&context);
            return false;
        }
        static const char *const define_keys[] = { "defines", "public_defines" };
        for (size_t k = 0; k < 2; k++) {
            const TomlPair *pair = toml_find_pair(bld_sec, define_keys[k]);
            if (!pair) continue;
            for (size_t i = 0; i < pair->a_val.len; i++) {
                const char *entry = (const char *)array_get(&pair->a_val, i);
                if (entry[0] == '\0' || entry[0] == '-') {
                    string_append_fmt(out_error, "%s: line %d: invalid `%s` entry `%s` in [build]: write the macro without `-D`", context.data, pair->line, define_keys[k], entry);
                    string_free(&context);
                    return false;
                }
            }
        }
        const TomlPair *resources_pair = toml_find_pair(bld_sec, "resources");
        if (resources_pair) {
            for (size_t i = 0; i < resources_pair->a_val.len; i++) {
                const char *entry = (const char *)array_get(&resources_pair->a_val, i);
                if (!valid_resource_path(entry)) {
                    string_append_fmt(out_error, "%s: line %d: invalid `resources` entry `%s` in [build]: expected a relative .rc path without `..`", context.data, resources_pair->line, entry);
                    string_free(&context);
                    return false;
                }
            }
        }
        const TomlPair *pkg_pair = toml_find_pair(bld_sec, "pkg_config");
        if (pkg_pair) {
            for (size_t i = 0; i < pkg_pair->a_val.len; i++) {
                const char *entry = (const char *)array_get(&pkg_pair->a_val, i);
                if (!valid_pkg_config_entry(entry)) {
                    string_append_fmt(out_error, "%s: line %d: invalid `pkg_config` entry `%s` in [build]: expected a package name, optionally followed by `|<install hint>`", context.data, pkg_pair->line, entry);
                    string_free(&context);
                    return false;
                }
            }
        }
    }
    string_free(&context);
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
    m.build.extra_sources = string_array_create();
    m.build.generate_file = string_create(NULL);
    m.build.generate_lines = string_array_create();
    m.build.defines = toml_get_string_array(bld_sec, "defines");
    m.build.public_defines = toml_get_string_array(bld_sec, "public_defines");
    m.build.subsystem = string_create(toml_get_string(bld_sec, "subsystem", ""));
    m.build.resources = toml_get_string_array(bld_sec, "resources");
    for (int i = 0; i < 3; i++) {
        platform_init(&m.build.platforms[i]);
        String section_name = string_create(NULL);
        string_append_fmt(&section_name, "platforms.%s", recipe_platform_name(i));
        const TomlSection *platform_sec = toml_get_section(&doc, section_name.data);
        string_free(&section_name);
        if (platform_sec) {
            String platform_error = string_create(NULL);
            PlatformConfig platform_parsed;
            if (parse_platform_section(platform_sec, "invalid manifest", false, &platform_parsed, &platform_error)) {
                platform_free(&m.build.platforms[i]);
                m.build.platforms[i] = platform_parsed;
            }
            string_free(&platform_error);
        }
    }
    /* Apply the current platform appends to the effective build
     * config, the same shape recipe synthesis produces. Other
     * platforms stay stored for inspection and writing. */
    {
        const PlatformConfig *append = &m.build.platforms[recipe_current_platform()];
        for (size_t i = 0; i < append->sources.len; i++) string_array_push(&m.build.extra_sources, (const char *)array_get(&append->sources, i));
        for (size_t i = 0; i < append->defines.len; i++) string_array_push(&m.build.defines, (const char *)array_get(&append->defines, i));
        for (size_t i = 0; i < append->public_defines.len; i++) string_array_push(&m.build.public_defines, (const char *)array_get(&append->public_defines, i));
        for (size_t i = 0; i < append->libs.len; i++) string_array_push(&m.build.libs, (const char *)array_get(&append->libs, i));
        for (size_t i = 0; i < append->pkg_config.len; i++) string_array_push(&m.build.pkg_config, (const char *)array_get(&append->pkg_config, i));
        for (size_t i = 0; i < append->flags.len; i++) string_array_push(&m.build.flags, (const char *)array_get(&append->flags, i));
        for (size_t i = 0; i < append->ldflags.len; i++) string_array_push(&m.build.ldflags, (const char *)array_get(&append->ldflags, i));
        for (size_t i = 0; i < append->include_dirs.len; i++) string_array_push(&m.build.include_dirs, (const char *)array_get(&append->include_dirs, i));
        for (size_t i = 0; i < append->resources.len; i++) string_array_push(&m.build.resources, (const char *)array_get(&append->resources, i));
        if (append->subsystem.len > 0) {
            string_free(&m.build.subsystem);
            m.build.subsystem = string_clone(&append->subsystem);
        }
    }
    m.dependencies = array_create(4);
    m.registries = array_create(2);

    m.profile_debug.opt_level = (int)toml_get_number(dbg_sec, "opt_level", 0);
    m.profile_debug.debug_info = toml_get_bool(dbg_sec, "debug_info", true);
    m.profile_debug.flags = toml_get_string_array(dbg_sec, "flags");

    m.profile_release.opt_level = (int)toml_get_number(rel_sec, "opt_level", 3);
    m.profile_release.debug_info = toml_get_bool(rel_sec, "debug_info", false);
    m.profile_release.flags = toml_get_string_array(rel_sec, "flags");

    const TomlSection *registries_sec = toml_get_section(&doc, "registries");
    if (registries_sec) {
        for (size_t i = 0; i < registries_sec->pairs.len; i++) {
            const TomlPair *pair = (const TomlPair *)array_get(&registries_sec->pairs, i);
            Registry *registry = malloc(sizeof(Registry));
            registry->name = string_create(pair->key);
            registry->url = string_create(pair->s_val);
            array_push(&m.registries, registry);
        }
    }

    const TomlSection *deps_sec = toml_get_section(&doc, "dependencies");
    if (deps_sec) {
        for (size_t i = 0; i < deps_sec->pairs.len; i++) {
            const TomlPair *pair = (const TomlPair *)array_get(&deps_sec->pairs, i);
            Dependency *dependency = malloc(sizeof(Dependency));
            dependency->name = string_create(pair->key);
            dependency->kind = DEP_PATH;
            dependency->path = string_create(pair->s_val);
            dependency->git = string_create(NULL);
            dependency->tag = string_create(NULL);
            dependency->rev = string_create(NULL);
            dependency->version = string_create(NULL);
            dependency->registry = string_create(NULL);
            recipe_init(&dependency->recipe);
            array_push(&m.dependencies, dependency);
        }
    }
    for (size_t i = 0; i < doc.sections.len; i++) {
        const TomlSection *sec = (const TomlSection *)array_get(&doc.sections, i);
        const char *name = dependency_section_name(sec);
        if (!name) continue;
        Dependency *dependency = malloc(sizeof(Dependency));
        dependency->name = string_create(name);
        dependency->path = string_create(NULL);
        dependency->git = string_create(toml_get_string(sec, "git", ""));
        dependency->tag = string_create(toml_get_string(sec, "tag", ""));
        dependency->rev = string_create(toml_get_string(sec, "rev", ""));
        dependency->version = string_create(toml_get_string(sec, "version", ""));
        dependency->registry = string_create(toml_get_string(sec, "registry", ""));
        dependency->kind = dependency->git.len > 0 ? DEP_GIT : DEP_REGISTRY;
        String recipe_error = string_create(NULL);
        recipe_parse_section(sec, "invalid manifest", &dependency->recipe, &recipe_error);
        for (size_t j = 0; j < doc.sections.len; j++) {
            const TomlSection *sub = (const TomlSection *)array_get(&doc.sections, j);
            size_t sec_len = strlen(sec->name);
            if (strncmp(sub->name, sec->name, sec_len) == 0 && sub->name[sec_len] == '.') {
                recipe_parse_subsection(sub, sec->name, "invalid manifest", &dependency->recipe, &recipe_error);
            }
        }
        string_free(&recipe_error);
        array_push(&m.dependencies, dependency);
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

static void append_escaped_array_toml(String *out, const char *key, const Array *arr) {
    string_append_fmt(out, "%s = [", key);
    for (size_t i = 0; i < arr->len; i++) {
        const char *val = (const char *)array_get(arr, i);
        string_append_char(out, '"');
        for (const char *q = val; *q; q++) {
            if (*q == '"' || *q == '\\') string_append_char(out, '\\');
            string_append_char(out, *q);
        }
        string_append_fmt(out, "\"%s", (i + 1 < arr->len) ? ", " : "");
    }
    string_append_str(out, "]\n");
}

static void append_platform_toml(String *out, const char *section, const PlatformConfig *platform) {
    if (platform_is_empty(platform)) return;
    string_append_fmt(out, "\n[%s]\n", section);
    if (platform->sources.len > 0) append_array_toml(out, "sources", &platform->sources);
    if (platform->defines.len > 0) append_array_toml(out, "defines", &platform->defines);
    if (platform->public_defines.len > 0) append_array_toml(out, "public_defines", &platform->public_defines);
    if (platform->libs.len > 0) append_array_toml(out, "libs", &platform->libs);
    if (platform->pkg_config.len > 0) append_array_toml(out, "pkg_config", &platform->pkg_config);
    if (platform->flags.len > 0) append_array_toml(out, "flags", &platform->flags);
    if (platform->ldflags.len > 0) append_array_toml(out, "ldflags", &platform->ldflags);
    if (platform->include_dirs.len > 0) append_array_toml(out, "include_dirs", &platform->include_dirs);
    if (platform->resources.len > 0) append_array_toml(out, "resources", &platform->resources);
    if (platform->subsystem.len > 0) string_append_fmt(out, "subsystem = \"%s\"\n", platform->subsystem.data);
    if (platform->generate_lines.len > 0) append_escaped_array_toml(out, "generate_lines", &platform->generate_lines);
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
    if (manifest->build.defines.len > 0) append_array_toml(&out, "defines", &manifest->build.defines);
    if (manifest->build.public_defines.len > 0) append_array_toml(&out, "public_defines", &manifest->build.public_defines);
    if (manifest->build.subsystem.len > 0) string_append_fmt(&out, "subsystem = \"%s\"\n", manifest->build.subsystem.data);
    if (manifest->build.resources.len > 0) append_array_toml(&out, "resources", &manifest->build.resources);
    for (int i = 0; i < 3; i++) {
        String section = string_create(NULL);
        string_append_fmt(&section, "platforms.%s", recipe_platform_name(i));
        append_platform_toml(&out, section.data, &manifest->build.platforms[i]);
        string_free(&section);
    }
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

    if (manifest->registries.len > 0) {
        string_append_str(&out, "\n[registries]\n");
        for (size_t i = 0; i < manifest->registries.len; i++) {
            const Registry *registry = (const Registry *)array_get(&manifest->registries, i);
            string_append_fmt(&out, "%s = \"%s\"\n", registry->name.data, registry->url.data);
        }
    }

    bool wrote_path_deps = false;
    for (size_t i = 0; i < manifest->dependencies.len; i++) {
        const Dependency *dependency = (const Dependency *)array_get(&manifest->dependencies, i);
        if (dependency->kind != DEP_PATH) continue;
        if (!wrote_path_deps) {
            string_append_str(&out, "\n[dependencies]\n");
            wrote_path_deps = true;
        }
        string_append_fmt(&out, "%s = \"%s\"\n", dependency->name.data, dependency->path.data);
    }
    for (size_t i = 0; i < manifest->dependencies.len; i++) {
        const Dependency *dependency = (const Dependency *)array_get(&manifest->dependencies, i);
        if (dependency->kind == DEP_PATH) continue;
        string_append_fmt(&out, "\n[dependencies.%s]\n", dependency->name.data);
        if (dependency->kind == DEP_GIT) {
            string_append_fmt(&out, "git = \"%s\"\n", dependency->git.data);
            if (dependency->tag.len > 0) string_append_fmt(&out, "tag = \"%s\"\n", dependency->tag.data);
            if (dependency->rev.len > 0) string_append_fmt(&out, "rev = \"%s\"\n", dependency->rev.data);
        } else {
            string_append_fmt(&out, "version = \"%s\"\n", dependency->version.data);
            string_append_fmt(&out, "registry = \"%s\"\n", dependency->registry.data);
        }
        const Recipe *recipe = &dependency->recipe;
        if (recipe->present) {
            string_append_fmt(&out, "lang = \"%s\"\n", recipe->lang.data);
            string_append_fmt(&out, "edition = \"%s\"\n", recipe->edition.data);
            string_append_fmt(&out, "target_type = \"%s\"\n", recipe->target_type.data);
            if (recipe->sources.len > 0) append_array_toml(&out, "sources", &recipe->sources);
            if (recipe->exclude.len > 0) append_array_toml(&out, "exclude", &recipe->exclude);
            if (recipe->include_dirs.len > 0) append_array_toml(&out, "include_dirs", &recipe->include_dirs);
            if (recipe->defines.len > 0) append_array_toml(&out, "defines", &recipe->defines);
            if (recipe->flags.len > 0) append_array_toml(&out, "flags", &recipe->flags);
            if (recipe->libs.len > 0) append_array_toml(&out, "libs", &recipe->libs);
            if (recipe->pkg_config.len > 0) append_array_toml(&out, "pkg_config", &recipe->pkg_config);
            if (recipe->depends.len > 0) append_array_toml(&out, "depends", &recipe->depends);
            if (recipe->public_defines.len > 0) append_array_toml(&out, "public_defines", &recipe->public_defines);
            if (recipe->ldflags.len > 0) append_array_toml(&out, "ldflags", &recipe->ldflags);
            if (recipe->subsystem.len > 0) string_append_fmt(&out, "subsystem = \"%s\"\n", recipe->subsystem.data);
            if (recipe->resources.len > 0) append_array_toml(&out, "resources", &recipe->resources);
            if (recipe->generate_file.len > 0) {
                string_append_fmt(&out, "\n[dependencies.%s.generate]\n", dependency->name.data);
                string_append_fmt(&out, "file = \"%s\"\n", recipe->generate_file.data);
                append_escaped_array_toml(&out, "lines", &recipe->generate_lines);
            }
            for (int platform = 0; platform < 3; platform++) {
                String section = string_create(NULL);
                string_append_fmt(&section, "dependencies.%s.platforms.%s", dependency->name.data, recipe_platform_name(platform));
                append_platform_toml(&out, section.data, &recipe->platforms[platform]);
                string_free(&section);
            }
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
    string_array_free(&manifest->build.extra_sources);
    string_free(&manifest->build.generate_file);
    string_array_free(&manifest->build.generate_lines);
    string_array_free(&manifest->build.defines);
    string_array_free(&manifest->build.public_defines);
    string_free(&manifest->build.subsystem);
    string_array_free(&manifest->build.resources);
    for (int i = 0; i < 3; i++) platform_free(&manifest->build.platforms[i]);

    for (size_t i = 0; i < manifest->dependencies.len; i++) {
        Dependency *dependency = (Dependency *)array_get(&manifest->dependencies, i);
        string_free(&dependency->name);
        string_free(&dependency->path);
        string_free(&dependency->git);
        string_free(&dependency->tag);
        string_free(&dependency->rev);
        string_free(&dependency->version);
        string_free(&dependency->registry);
        recipe_free(&dependency->recipe);
        free(dependency);
    }
    array_free(&manifest->dependencies);

    for (size_t i = 0; i < manifest->registries.len; i++) {
        Registry *registry = (Registry *)array_get(&manifest->registries, i);
        string_free(&registry->name);
        string_free(&registry->url);
        free(registry);
    }
    array_free(&manifest->registries);

    string_array_free(&manifest->profile_debug.flags);
    string_array_free(&manifest->profile_release.flags);
}
