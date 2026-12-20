#include "manifest.h"
#include "manifest_internal.h"
#include "toml.h"
#include <string.h>
#include <ctype.h>
#include <stddef.h>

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

bool cast_version_shorthand(const char *value) {
    if (!value || !isdigit((unsigned char)value[0])) return false;
    bool dot = false;
    for (const char *p = value; *p; p++) {
        if (*p == '-' || *p == '+') break;
        if (*p == '.') dot = true;
        if (!isdigit((unsigned char)*p) && *p != '.') return false;
    }
    return dot && value[strlen(value) - 1] != '.';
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
    { "profile.debug", "ldflags", TOML_ARRAY },
    { "profile.release", "opt_level", TOML_NUMBER },
    { "profile.release", "debug_info", TOML_BOOL },
    { "profile.release", "flags", TOML_ARRAY },
    { "profile.release", "ldflags", TOML_ARRAY },
};

const char *cast_manifest_dependency_section_name(const TomlSection *sec) {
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
        bool is_string = cast_value_in(pair->key, string_keys, sizeof(string_keys) / sizeof(string_keys[0]));
        bool is_array = cast_value_in(pair->key, array_keys, sizeof(array_keys) / sizeof(array_keys[0]));
        if (!is_string && !is_array) {
            string_append_fmt(out_error, "%s: line %d: unknown key `%s` in [%s]", context, pair->line, pair->key, sec->name);
            return false;
        }
        TomlType expected = is_string ? TOML_STRING : TOML_ARRAY;
        if (pair->type != expected) {
            string_append_fmt(out_error, "%s: line %d: key `%s` in [%s] must be %s", context, pair->line, pair->key, sec->name, cast_toml_type_name(expected));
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
    const char *name = cast_manifest_dependency_section_name(sec);
    if (git && version) {
        string_append_fmt(out_error, "%s: line %d: dependency `%s` has both `git` and `version`, expected exactly one source", context, version->line, name);
        return false;
    }
    if (!git && !version) {
        string_append_fmt(out_error, "%s: line %d: dependency `%s` in [%s] needs `git` with `tag` or `rev`, or `version`", context, sec->line, name, sec->name);
        return false;
    }
    if (git) {
        if (has_depends) {
            string_append_fmt(out_error, "%s: line %d: dependency `%s` with `git` must not set `depends`, recipe dependencies resolve from a registry", context, toml_require_pair(sec, "depends")->line, name);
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
        const TomlSection *registries = toml_get_section(doc, "registries");
        if (registry && strcmp(registry->s_val, CAST_DEFAULT_REGISTRY_NAME) != 0 &&
            (!registries || !toml_find_pair(registries, registry->s_val))) {
            string_append_fmt(out_error, "%s: line %d: dependency `%s` uses registry `%s`, which is not declared in [registries]", context, registry->line, name, registry->s_val);
            return false;
        }
    }
    return true;
}

bool cast_manifest_validate(const TomlDoc *doc, const char *path, String *out_error) {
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
            const char *platform_rest = sec->name + 10;
            bool known_platform = false;
            size_t platform_len = 0;
            for (int p = 0; p < 3; p++) {
                const char *name = recipe_platform_name(p);
                size_t len = strlen(name);
                if (strncmp(platform_rest, name, len) == 0 && (platform_rest[len] == '\0' || platform_rest[len] == '.')) {
                    known_platform = true;
                    platform_len = len;
                }
            }
            if (!known_platform) {
                string_append_fmt(out_error, "%s: line %d: unknown platform in [%s], expected windows, linux, or macos", context.data, sec->line, sec->name);
                string_free(&context);
                return false;
            }
            const char *suffix = platform_rest + platform_len;
            if (suffix[0] == '\0') {
                PlatformConfig parsed;
                if (!cast_parse_platform_section(sec, context.data, false, &parsed, out_error)) {
                    string_free(&context);
                    return false;
                }
                cast_platform_free(&parsed);
            } else if (strcmp(suffix, ".profile.debug") == 0 || strcmp(suffix, ".profile.release") == 0) {
                Array flags = string_array_create();
                Array ldflags = string_array_create();
                bool ok = cast_parse_platform_profile_section(sec, context.data, &flags, &ldflags, out_error);
                string_array_free(&flags);
                string_array_free(&ldflags);
                if (!ok) {
                    string_free(&context);
                    return false;
                }
            } else {
                string_append_fmt(out_error, "%s: line %d: unknown section [%s], expected [platforms.windows|linux|macos] or a .profile.debug/.profile.release subsection", context.data, sec->line, sec->name);
                string_free(&context);
                return false;
            }
            continue;
        }
        bool is_dep_section = cast_manifest_dependency_section_name(sec) != NULL;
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
        if (!is_dep_section && !is_dep_subsection && !cast_value_in(sec->name, sections, sizeof(sections) / sizeof(sections[0]))) {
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
                string_append_fmt(out_error, "%s: line %d: key `%s` in [%s] must be %s", context.data, pair->line, pair->key, sec->name, cast_toml_type_name(expected));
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
        const char *name = cast_manifest_dependency_section_name(sec);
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
    if (!cast_valid_lang_edition_target(toml_require_pair(pkg_sec, "lang")->s_val, toml_require_pair(pkg_sec, "edition")->s_val,
                                        toml_require_pair(pkg_sec, "target_type")->s_val, context.data,
                                        toml_require_pair(pkg_sec, "lang")->line, toml_require_pair(pkg_sec, "edition")->line,
                                        toml_require_pair(pkg_sec, "target_type")->line, "[package]", out_error)) {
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
        if (subsystem_pair && !cast_valid_subsystem(subsystem_pair->s_val)) {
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
                if (!cast_valid_resource_path(entry)) {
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
                if (!cast_valid_pkg_config_entry(entry)) {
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
