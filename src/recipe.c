#include "manifest.h"
#include "manifest_internal.h"
#include "toml.h"
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stddef.h>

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

void cast_platform_init(PlatformConfig *platform) {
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
    platform->profile_debug_flags = string_array_create();
    platform->profile_debug_ldflags = string_array_create();
    platform->profile_release_flags = string_array_create();
    platform->profile_release_ldflags = string_array_create();
}

void cast_platform_free(PlatformConfig *platform) {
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
    string_array_free(&platform->profile_debug_flags);
    string_array_free(&platform->profile_debug_ldflags);
    string_array_free(&platform->profile_release_flags);
    string_array_free(&platform->profile_release_ldflags);
}

bool cast_platform_is_empty(const PlatformConfig *platform) {
    return platform->sources.len == 0 && platform->defines.len == 0 && platform->public_defines.len == 0 &&
           platform->libs.len == 0 && platform->pkg_config.len == 0 && platform->flags.len == 0 &&
           platform->ldflags.len == 0 && platform->include_dirs.len == 0 && platform->generate_lines.len == 0 &&
           platform->resources.len == 0 && platform->subsystem.len == 0 &&
           platform->profile_debug_flags.len == 0 && platform->profile_debug_ldflags.len == 0 &&
           platform->profile_release_flags.len == 0 && platform->profile_release_ldflags.len == 0;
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
    for (int i = 0; i < 3; i++) cast_platform_init(&recipe->platforms[i]);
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
    for (int i = 0; i < 3; i++) cast_platform_free(&recipe->platforms[i]);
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
    clone_string_array(&src->profile_debug_flags, &dst->profile_debug_flags);
    clone_string_array(&src->profile_debug_ldflags, &dst->profile_debug_ldflags);
    clone_string_array(&src->profile_release_flags, &dst->profile_release_flags);
    clone_string_array(&src->profile_release_ldflags, &dst->profile_release_ldflags);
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


const char *cast_toml_type_name(TomlType type) {
    switch (type) {
        case TOML_STRING: return "a string";
        case TOML_NUMBER: return "an integer";
        case TOML_BOOL: return "a boolean";
        case TOML_ARRAY: return "an array of strings";
    }
    return "a value";
}

bool cast_value_in(const char *value, const char *const *options, size_t count) {
    for (size_t i = 0; i < count; i++) {
        if (strcmp(value, options[i]) == 0) return true;
    }
    return false;
}

bool cast_valid_lang_edition_target(const char *lang, const char *edition, const char *target_type,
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
    bool edition_ok = is_c ? cast_value_in(edition, c_editions, sizeof(c_editions) / sizeof(c_editions[0]))
                           : cast_value_in(edition, cpp_editions, sizeof(cpp_editions) / sizeof(cpp_editions[0]));
    if (!edition_ok) {
        string_append_fmt(out_error, "%s: line %d: key `edition` in %s is not a supported %s edition, got \"%s\"", context, edition_line, where, is_c ? "C" : "C++", edition);
        return false;
    }
    static const char *const target_types[] = { "bin", "staticlib", "dylib", "sharedlib", "cdylib", "dll" };
    if (!cast_value_in(target_type, target_types, sizeof(target_types) / sizeof(target_types[0]))) {
        string_append_fmt(out_error, "%s: line %d: key `target_type` in %s must be \"bin\", \"staticlib\", or \"dylib\", got \"%s\"", context, target_line, where, target_type);
        return false;
    }
    return true;
}

bool cast_recipe_relative_path(const char *entry) {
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

bool cast_valid_subsystem(const char *value) {
    return strcmp(value, "gui") == 0 || strcmp(value, "console") == 0;
}

bool cast_valid_resource_path(const char *entry) {
    size_t len = strlen(entry);
    return cast_recipe_relative_path(entry) && len > 3 &&
           (strcmp(entry + len - 3, ".rc") == 0 || strcmp(entry + len - 3, ".RC") == 0);
}

/* A pkg_config entry is a package name, optionally followed by
 * "|<install hint>" shown when the package is missing. */
bool cast_valid_pkg_config_entry(const char *entry) {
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
            string_append_fmt(out_error, "%s: line %d: key `%s` in %s must be %s", context, pair->line, specs[i].key, where.data, cast_toml_type_name(specs[i].type));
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
                if (strcmp(specs[i].key, "resources") == 0 && !cast_valid_resource_path(entry)) {
                    string_append_fmt(out_error, "%s: line %d: invalid `resources` entry `%s` in %s: expected a relative .rc path inside the dependency, without `..`", context, pair->line, entry, where.data);
                    string_free(&where);
                    recipe_free(out_recipe);
                    return false;
                }
                if (strcmp(specs[i].key, "pkg_config") == 0 && !cast_valid_pkg_config_entry(entry)) {
                    string_append_fmt(out_error, "%s: line %d: invalid `pkg_config` entry `%s` in %s: expected a package name, optionally followed by `|<install hint>`", context, pair->line, entry, where.data);
                    string_free(&where);
                    recipe_free(out_recipe);
                    return false;
                }
                if ((strcmp(specs[i].key, "sources") == 0 || strcmp(specs[i].key, "exclude") == 0 ||
                     strcmp(specs[i].key, "include_dirs") == 0) && !cast_recipe_relative_path(entry)) {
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
    if (subsystem_pair && !cast_valid_subsystem(subsystem_pair->s_val)) {
        string_append_fmt(out_error, "%s: line %d: key `subsystem` in %s must be \"gui\" or \"console\", got \"%s\"", context, subsystem_pair->line, where.data, subsystem_pair->s_val);
        string_free(&where);
        recipe_free(out_recipe);
        return false;
    }
    bool ok = cast_valid_lang_edition_target(out_recipe->lang.data, out_recipe->edition.data, out_recipe->target_type.data,
                                        context, toml_require_pair(sec, "lang")->line, toml_require_pair(sec, "edition")->line,
                                        toml_require_pair(sec, "target_type")->line, where.data, out_error);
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
        if (relative_paths && !cast_recipe_relative_path(entry)) {
            string_append_fmt(out_error, "%s: line %d: invalid `%s` entry `%s` in [%s]: expected a relative path inside the dependency, without `..`", context, pair->line, pair->key, entry, sec->name);
            return false;
        }
        if (defines && entry[0] == '-') {
            string_append_fmt(out_error, "%s: line %d: invalid `defines` entry `%s` in [%s]: write the macro without `-D`", context, pair->line, entry, sec->name);
            return false;
        }
        if (strcmp(pair->key, "resources") == 0 && !cast_valid_resource_path(entry)) {
            string_append_fmt(out_error, "%s: line %d: invalid `resources` entry `%s` in [%s]: expected a relative .rc path without `..`", context, pair->line, entry, sec->name);
            return false;
        }
        if (strcmp(pair->key, "pkg_config") == 0 && !cast_valid_pkg_config_entry(entry)) {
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
bool cast_parse_platform_section(const TomlSection *sec, const char *context, bool allow_generate_lines, PlatformConfig *out_platform, String *out_error) {
    cast_platform_init(out_platform);
    if (sec->pairs.len == 0) {
        string_append_fmt(out_error, "%s: line %d: [%s] must not be empty", context, sec->line, sec->name);
        cast_platform_free(out_platform);
        return false;
    }
    for (size_t i = 0; i < sec->pairs.len; i++) {
        const TomlPair *pair = (const TomlPair *)array_get(&sec->pairs, i);
        if (strcmp(pair->key, "subsystem") == 0) {
            if (pair->type != TOML_STRING || !cast_valid_subsystem(pair->s_val)) {
                string_append_fmt(out_error, "%s: line %d: key `subsystem` in [%s] must be \"gui\" or \"console\"", context, pair->line, sec->name);
                cast_platform_free(out_platform);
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
            cast_platform_free(out_platform);
            return false;
        }
        if (!parse_append_array(sec, pair, context, dst, relative_paths, defines, out_error)) {
            cast_platform_free(out_platform);
            return false;
        }
    }
    return true;
}

bool cast_parse_platform_profile_section(const TomlSection *sec, const char *context, Array *out_flags, Array *out_ldflags, String *out_error) {
    if (sec->pairs.len == 0) {
        string_append_fmt(out_error, "%s: line %d: [%s] must not be empty", context, sec->line, sec->name);
        return false;
    }
    for (size_t i = 0; i < sec->pairs.len; i++) {
        const TomlPair *pair = (const TomlPair *)array_get(&sec->pairs, i);
        Array *dst = NULL;
        if (strcmp(pair->key, "flags") == 0) dst = out_flags;
        else if (strcmp(pair->key, "ldflags") == 0) dst = out_ldflags;
        else {
            string_append_fmt(out_error, "%s: line %d: unknown key `%s` in [%s], platform profile sections only append flags or ldflags", context, pair->line, pair->key, sec->name);
            return false;
        }
        if (!parse_append_array(sec, pair, context, dst, false, false, out_error)) return false;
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
                if (!cast_recipe_relative_path(pair->s_val)) {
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
        const char *platform_rest = rest + 10;
        int platform = -1;
        size_t platform_len = 0;
        for (int i = 0; i < 3; i++) {
            const char *name = recipe_platform_name(i);
            size_t len = strlen(name);
            if (strncmp(platform_rest, name, len) == 0 && (platform_rest[len] == '\0' || platform_rest[len] == '.')) {
                platform = i;
                platform_len = len;
            }
        }
        if (platform < 0) {
            string_append_fmt(out_error, "%s: line %d: unknown platform in [%s], expected windows, linux, or macos", context, sec->line, sec->name);
            return false;
        }
        const char *suffix = platform_rest + platform_len;
        PlatformConfig *target = &recipe->platforms[platform];
        if (suffix[0] == '\0') {
            PlatformConfig parsed;
            if (!cast_parse_platform_section(sec, context, true, &parsed, out_error)) return false;
            /* Profile subsections may have been parsed first; keep them. */
            parsed.profile_debug_flags = target->profile_debug_flags;
            parsed.profile_debug_ldflags = target->profile_debug_ldflags;
            parsed.profile_release_flags = target->profile_release_flags;
            parsed.profile_release_ldflags = target->profile_release_ldflags;
            target->profile_debug_flags = string_array_create();
            target->profile_debug_ldflags = string_array_create();
            target->profile_release_flags = string_array_create();
            target->profile_release_ldflags = string_array_create();
            cast_platform_free(target);
            *target = parsed;
            return true;
        }
        if (strcmp(suffix, ".profile.debug") == 0) {
            return cast_parse_platform_profile_section(sec, context, &target->profile_debug_flags, &target->profile_debug_ldflags, out_error);
        }
        if (strcmp(suffix, ".profile.release") == 0) {
            return cast_parse_platform_profile_section(sec, context, &target->profile_release_flags, &target->profile_release_ldflags, out_error);
        }
        string_append_fmt(out_error, "%s: line %d: unknown section [%s], expected [%s.platforms.windows|linux|macos] or a .profile.debug/.profile.release subsection", context, sec->line, sec->name, prefix);
        return false;
    }
    string_append_fmt(out_error, "%s: line %d: unknown section [%s], expected [%s.generate], [%s.platforms.windows|linux|macos], or a platform profile subsection", context, sec->line, sec->name, prefix, prefix);
    return false;
}

bool recipe_validate_complete(const Recipe *recipe, const char *context, const char *where, int line, String *out_error) {
    bool has_subsection = recipe->generate_file.len > 0;
    for (int i = 0; i < 3; i++) {
        const PlatformConfig *append = &recipe->platforms[i];
        if (!cast_platform_is_empty(append)) has_subsection = true;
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

