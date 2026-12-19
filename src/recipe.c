#include "manifest.h"
#include "manifest_internal.h"
#include <string.h>
#include <ctype.h>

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
    string_array_append_all(dst, src);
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
