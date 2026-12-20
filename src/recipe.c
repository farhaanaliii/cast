#include "manifest.h"
#include "manifest_internal.h"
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

int cast_platform_prefix(const char *rest, const char **out_suffix) {
    for (int i = 0; i < 3; i++) {
        const char *name = recipe_platform_name(i);
        size_t len = strlen(name);
        if (strncmp(rest, name, len) == 0 && (rest[len] == '\0' || rest[len] == '.')) {
            *out_suffix = rest + len;
            return i;
        }
    }
    return -1;
}

/* The string-array fields of PlatformConfig and Recipe, listed once
 * for init, free, clone, and emptiness instead of four copies. */
static const size_t platform_array_offsets[] = {
    offsetof(PlatformConfig, sources),
    offsetof(PlatformConfig, defines),
    offsetof(PlatformConfig, public_defines),
    offsetof(PlatformConfig, libs),
    offsetof(PlatformConfig, pkg_config),
    offsetof(PlatformConfig, flags),
    offsetof(PlatformConfig, ldflags),
    offsetof(PlatformConfig, include_dirs),
    offsetof(PlatformConfig, generate_lines),
    offsetof(PlatformConfig, resources),
    offsetof(PlatformConfig, profile_debug_flags),
    offsetof(PlatformConfig, profile_debug_ldflags),
    offsetof(PlatformConfig, profile_release_flags),
    offsetof(PlatformConfig, profile_release_ldflags),
};
static const size_t recipe_array_offsets[] = {
    offsetof(Recipe, sources),
    offsetof(Recipe, exclude),
    offsetof(Recipe, include_dirs),
    offsetof(Recipe, defines),
    offsetof(Recipe, flags),
    offsetof(Recipe, libs),
    offsetof(Recipe, pkg_config),
    offsetof(Recipe, depends),
    offsetof(Recipe, public_defines),
    offsetof(Recipe, ldflags),
    offsetof(Recipe, resources),
    offsetof(Recipe, generate_lines),
};
static const size_t recipe_string_offsets[] = {
    offsetof(Recipe, lang),
    offsetof(Recipe, edition),
    offsetof(Recipe, target_type),
    offsetof(Recipe, subsystem),
    offsetof(Recipe, generate_file),
};

static const Array *array_field(const void *base, size_t offset) {
    return (const Array *)((const char *)base + offset);
}

static Array *array_field_mut(void *base, size_t offset) {
    return (Array *)((char *)base + offset);
}

static const String *string_field(const void *base, size_t offset) {
    return (const String *)((const char *)base + offset);
}

static String *string_field_mut(void *base, size_t offset) {
    return (String *)((char *)base + offset);
}

void cast_platform_init(PlatformConfig *platform) {
    for (size_t i = 0; i < sizeof(platform_array_offsets) / sizeof(platform_array_offsets[0]); i++) {
        *array_field_mut(platform, platform_array_offsets[i]) = string_array_create();
    }
    platform->subsystem = string_create(NULL);
}

void cast_platform_free(PlatformConfig *platform) {
    for (size_t i = 0; i < sizeof(platform_array_offsets) / sizeof(platform_array_offsets[0]); i++) {
        string_array_free(array_field_mut(platform, platform_array_offsets[i]));
    }
    string_free(&platform->subsystem);
}

bool cast_platform_is_empty(const PlatformConfig *platform) {
    if (platform->subsystem.len != 0) return false;
    for (size_t i = 0; i < sizeof(platform_array_offsets) / sizeof(platform_array_offsets[0]); i++) {
        if (array_field(platform, platform_array_offsets[i])->len != 0) return false;
    }
    return true;
}

void recipe_init(Recipe *recipe) {
    recipe->present = false;
    for (size_t i = 0; i < sizeof(recipe_string_offsets) / sizeof(recipe_string_offsets[0]); i++) {
        *string_field_mut(recipe, recipe_string_offsets[i]) = string_create(NULL);
    }
    for (size_t i = 0; i < sizeof(recipe_array_offsets) / sizeof(recipe_array_offsets[0]); i++) {
        *array_field_mut(recipe, recipe_array_offsets[i]) = string_array_create();
    }
    for (int i = 0; i < 3; i++) cast_platform_init(&recipe->platforms[i]);
}

void recipe_free(Recipe *recipe) {
    for (size_t i = 0; i < sizeof(recipe_string_offsets) / sizeof(recipe_string_offsets[0]); i++) {
        string_free(string_field_mut(recipe, recipe_string_offsets[i]));
    }
    for (size_t i = 0; i < sizeof(recipe_array_offsets) / sizeof(recipe_array_offsets[0]); i++) {
        string_array_free(array_field_mut(recipe, recipe_array_offsets[i]));
    }
    for (int i = 0; i < 3; i++) cast_platform_free(&recipe->platforms[i]);
}

static void clone_string_array(const Array *src, Array *dst) {
    *dst = string_array_create();
    string_array_append_all(dst, src);
}

static void platform_clone(const PlatformConfig *src, PlatformConfig *dst) {
    for (size_t i = 0; i < sizeof(platform_array_offsets) / sizeof(platform_array_offsets[0]); i++) {
        clone_string_array(array_field(src, platform_array_offsets[i]),
                           array_field_mut(dst, platform_array_offsets[i]));
    }
    dst->subsystem = string_clone(&src->subsystem);
}

void recipe_clone(const Recipe *src, Recipe *dst) {
    dst->present = src->present;
    for (size_t i = 0; i < sizeof(recipe_string_offsets) / sizeof(recipe_string_offsets[0]); i++) {
        *string_field_mut(dst, recipe_string_offsets[i]) =
            string_clone(string_field(src, recipe_string_offsets[i]));
    }
    for (size_t i = 0; i < sizeof(recipe_array_offsets) / sizeof(recipe_array_offsets[0]); i++) {
        clone_string_array(array_field(src, recipe_array_offsets[i]),
                           array_field_mut(dst, recipe_array_offsets[i]));
    }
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
    bool edition_ok = is_c ? CAST_VALUE_IN(edition, "c89", "c90", "c99", "c11", "c17", "c23", "gnu89", "gnu90", "gnu99", "gnu11", "gnu17", "gnu23")
                           : CAST_VALUE_IN(edition, "c++98", "c++03", "c++11", "c++14", "c++17", "c++20", "c++23", "c++26", "gnu++98", "gnu++03", "gnu++11", "gnu++14", "gnu++17", "gnu++20", "gnu++23", "gnu++26");
    if (!edition_ok) {
        string_append_fmt(out_error, "%s: line %d: key `edition` in %s is not a supported %s edition, got \"%s\"", context, edition_line, where, is_c ? "C" : "C++", edition);
        return false;
    }
    if (!CAST_VALUE_IN(target_type, "bin", "staticlib", "dylib", "sharedlib", "cdylib", "dll")) {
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
