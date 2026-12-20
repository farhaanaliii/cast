#include "manifest.h"
#include "manifest_internal.h"
#include "fs.h"
#include <string.h>

/* Generated lines carry quotes and backslashes, so only they are
 * written escaped; every other array goes out exactly as stored. */
static void append_array_toml(String *out, const char *key, const Array *arr, bool escape) {
    string_append_fmt(out, "%s = [", key);
    for (size_t i = 0; i < arr->len; i++) {
        const char *val = (const char *)array_get(arr, i);
        string_append_char(out, '"');
        if (escape) {
            for (const char *q = val; *q; q++) {
                if (*q == '"' || *q == '\\') string_append_char(out, '\\');
                string_append_char(out, *q);
            }
        } else {
            string_append_str(out, val);
        }
        string_append_fmt(out, "\"%s", (i + 1 < arr->len) ? ", " : "");
    }
    string_append_str(out, "]\n");
}

static void append_array_if_present(String *out, const char *key, const Array *arr) {
    if (arr->len > 0) append_array_toml(out, key, arr, false);
}

static void append_platform_toml(String *out, const char *section, const PlatformConfig *platform) {
    if (cast_platform_is_empty(platform)) return;
    bool has_base = platform->sources.len > 0 || platform->defines.len > 0 || platform->public_defines.len > 0 ||
                    platform->libs.len > 0 || platform->pkg_config.len > 0 || platform->flags.len > 0 ||
                    platform->ldflags.len > 0 || platform->include_dirs.len > 0 || platform->resources.len > 0 ||
                    platform->subsystem.len > 0 || platform->generate_lines.len > 0;
    if (has_base) string_append_fmt(out, "\n[%s]\n", section);
    append_array_if_present(out, "sources", &platform->sources);
    append_array_if_present(out, "defines", &platform->defines);
    append_array_if_present(out, "public_defines", &platform->public_defines);
    append_array_if_present(out, "libs", &platform->libs);
    append_array_if_present(out, "pkg_config", &platform->pkg_config);
    append_array_if_present(out, "flags", &platform->flags);
    append_array_if_present(out, "ldflags", &platform->ldflags);
    append_array_if_present(out, "include_dirs", &platform->include_dirs);
    append_array_if_present(out, "resources", &platform->resources);
    if (platform->subsystem.len > 0) string_append_fmt(out, "subsystem = \"%s\"\n", platform->subsystem.data);
    if (platform->generate_lines.len > 0) append_array_toml(out, "generate_lines", &platform->generate_lines, true);
    if (platform->profile_debug_flags.len > 0 || platform->profile_debug_ldflags.len > 0) {
        string_append_fmt(out, "\n[%s.profile.debug]\n", section);
        append_array_if_present(out, "flags", &platform->profile_debug_flags);
        append_array_if_present(out, "ldflags", &platform->profile_debug_ldflags);
    }
    if (platform->profile_release_flags.len > 0 || platform->profile_release_ldflags.len > 0) {
        string_append_fmt(out, "\n[%s.profile.release]\n", section);
        append_array_if_present(out, "flags", &platform->profile_release_flags);
        append_array_if_present(out, "ldflags", &platform->profile_release_ldflags);
    }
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
    append_array_toml(&out, "flags", &manifest->build.flags, false);
    append_array_toml(&out, "cflags", &manifest->build.cflags, false);
    append_array_toml(&out, "cxxflags", &manifest->build.cxxflags, false);
    append_array_toml(&out, "ldflags", &manifest->build.ldflags, false);
    append_array_toml(&out, "include_dirs", &manifest->build.include_dirs, false);
    string_append_fmt(&out, "src_dir = \"%s\"\n", manifest->build.src_dir.data);
    string_append_fmt(&out, "target_dir = \"%s\"\n", manifest->build.target_dir.data);
    append_array_toml(&out, "libs", &manifest->build.libs, false);
    append_array_toml(&out, "pkg_config", &manifest->build.pkg_config, false);
    append_array_if_present(&out, "sources", &manifest->build.sources);
    append_array_if_present(&out, "exclude", &manifest->build.exclude);
    append_array_if_present(&out, "defines", &manifest->build.defines);
    append_array_if_present(&out, "public_defines", &manifest->build.public_defines);
    if (manifest->build.subsystem.len > 0) string_append_fmt(&out, "subsystem = \"%s\"\n", manifest->build.subsystem.data);
    append_array_if_present(&out, "resources", &manifest->build.resources);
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
    append_array_toml(&out, "flags", &manifest->profile_debug.flags, false);
    append_array_if_present(&out, "ldflags", &manifest->profile_debug.ldflags);
    string_append_str(&out, "\n");

    string_append_str(&out, "[profile.release]\n");
    string_append_fmt(&out, "opt_level = %d\n", manifest->profile_release.opt_level);
    string_append_fmt(&out, "debug_info = %s\n", manifest->profile_release.debug_info ? "true" : "false");
    append_array_toml(&out, "flags", &manifest->profile_release.flags, false);
    append_array_if_present(&out, "ldflags", &manifest->profile_release.ldflags);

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
        if (dependency->kind != DEP_PATH && !dependency->shorthand) continue;
        if (!wrote_path_deps) {
            string_append_str(&out, "\n[dependencies]\n");
            wrote_path_deps = true;
        }
        string_append_fmt(&out, "%s = \"%s\"\n", dependency->name.data,
                          dependency->kind == DEP_PATH ? dependency->path.data : dependency->version.data);
    }
    for (size_t i = 0; i < manifest->dependencies.len; i++) {
        const Dependency *dependency = (const Dependency *)array_get(&manifest->dependencies, i);
        if (dependency->kind == DEP_PATH || dependency->shorthand) continue;
        string_append_fmt(&out, "\n[dependencies.%s]\n", dependency->name.data);
        if (dependency->kind == DEP_GIT) {
            string_append_fmt(&out, "git = \"%s\"\n", dependency->git.data);
            if (dependency->tag.len > 0) string_append_fmt(&out, "tag = \"%s\"\n", dependency->tag.data);
            if (dependency->rev.len > 0) string_append_fmt(&out, "rev = \"%s\"\n", dependency->rev.data);
        } else {
            string_append_fmt(&out, "version = \"%s\"\n", dependency->version.data);
            if (strcmp(dependency->registry.data, CAST_DEFAULT_REGISTRY_NAME) != 0) {
                string_append_fmt(&out, "registry = \"%s\"\n", dependency->registry.data);
            }
        }
        const Recipe *recipe = &dependency->recipe;
        if (recipe->present) {
            string_append_fmt(&out, "lang = \"%s\"\n", recipe->lang.data);
            string_append_fmt(&out, "edition = \"%s\"\n", recipe->edition.data);
            string_append_fmt(&out, "target_type = \"%s\"\n", recipe->target_type.data);
            append_array_if_present(&out, "sources", &recipe->sources);
            append_array_if_present(&out, "exclude", &recipe->exclude);
            append_array_if_present(&out, "include_dirs", &recipe->include_dirs);
            append_array_if_present(&out, "defines", &recipe->defines);
            append_array_if_present(&out, "flags", &recipe->flags);
            append_array_if_present(&out, "libs", &recipe->libs);
            append_array_if_present(&out, "pkg_config", &recipe->pkg_config);
            append_array_if_present(&out, "depends", &recipe->depends);
            append_array_if_present(&out, "public_defines", &recipe->public_defines);
            append_array_if_present(&out, "ldflags", &recipe->ldflags);
            if (recipe->subsystem.len > 0) string_append_fmt(&out, "subsystem = \"%s\"\n", recipe->subsystem.data);
            append_array_if_present(&out, "resources", &recipe->resources);
            if (recipe->generate_file.len > 0) {
                string_append_fmt(&out, "\n[dependencies.%s.generate]\n", dependency->name.data);
                string_append_fmt(&out, "file = \"%s\"\n", recipe->generate_file.data);
                append_array_toml(&out, "lines", &recipe->generate_lines, true);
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
