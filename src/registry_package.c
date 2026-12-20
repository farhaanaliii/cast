#include "registry_internal.h"
#include "manifest_internal.h"
#include "fs.h"
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

void cast_registry_lock_mismatch(String *out_error, const char *dep_name, const char *detail) {
    string_append_fmt(out_error, "dependency `%s` does not match Cast.lock: %s, run `cast update`", dep_name, detail);
}

void cast_registry_lock_mismatch_fmt(String *out_error, const char *dep_name, const char *fmt, ...) {
    String detail = string_create(NULL);
    va_list args;
    va_start(args, fmt);
    string_append_vfmt(&detail, fmt, args);
    va_end(args);
    cast_registry_lock_mismatch(out_error, dep_name, detail.data);
    string_free(&detail);
}

static void hash_field(String *canonical, const char *key, const char *value) {
    string_append_fmt(canonical, "%s=%zu:", key, strlen(value));
    string_append_str(canonical, value);
    string_append_char(canonical, 10);
}

static void hash_array_field(String *canonical, const char *key, const Array *arr) {
    string_append_fmt(canonical, "%s=%zu", key, arr->len);
    string_append_char(canonical, 10);
    for (size_t i = 0; i < arr->len; i++) {
        hash_field(canonical, key, (const char *)array_get(arr, i));
    }
}

static void hash_platform_array(String *canonical, int platform, const char *suffix, const Array *arr) {
    String key = string_create(NULL);
    string_append_fmt(&key, "platforms.%s.%s", recipe_platform_name(platform), suffix);
    hash_array_field(canonical, key.data, arr);
    string_free(&key);
}

static void hash_platform_field(String *canonical, int platform, const char *suffix, const char *value) {
    String key = string_create(NULL);
    string_append_fmt(&key, "platforms.%s.%s", recipe_platform_name(platform), suffix);
    hash_field(canonical, key.data, value);
    string_free(&key);
}

static String recipe_hash_of(const Recipe *recipe) {
    String canonical = string_create(NULL);
    if (!recipe->present) {
        string_append_str(&canonical, "native");
        string_append_char(&canonical, 10);
    } else {
        hash_field(&canonical, "lang", recipe->lang.data);
        hash_field(&canonical, "edition", recipe->edition.data);
        hash_field(&canonical, "target_type", recipe->target_type.data);
        hash_array_field(&canonical, "sources", &recipe->sources);
        hash_array_field(&canonical, "exclude", &recipe->exclude);
        hash_array_field(&canonical, "include_dirs", &recipe->include_dirs);
        hash_array_field(&canonical, "defines", &recipe->defines);
        hash_array_field(&canonical, "flags", &recipe->flags);
        hash_array_field(&canonical, "libs", &recipe->libs);
        hash_array_field(&canonical, "pkg_config", &recipe->pkg_config);
        hash_array_field(&canonical, "depends", &recipe->depends);
        hash_array_field(&canonical, "public_defines", &recipe->public_defines);
        hash_array_field(&canonical, "ldflags", &recipe->ldflags);
        hash_field(&canonical, "subsystem", recipe->subsystem.data);
        hash_array_field(&canonical, "resources", &recipe->resources);
        hash_field(&canonical, "generate_file", recipe->generate_file.data);
        hash_array_field(&canonical, "generate_lines", &recipe->generate_lines);
        for (int platform = 0; platform < 3; platform++) {
            const PlatformConfig *append = &recipe->platforms[platform];
            hash_platform_array(&canonical, platform, "sources", &append->sources);
            hash_platform_array(&canonical, platform, "defines", &append->defines);
            hash_platform_array(&canonical, platform, "libs", &append->libs);
            hash_platform_array(&canonical, platform, "include_dirs", &append->include_dirs);
            hash_platform_array(&canonical, platform, "public_defines", &append->public_defines);
            hash_platform_array(&canonical, platform, "pkg_config", &append->pkg_config);
            hash_platform_array(&canonical, platform, "flags", &append->flags);
            hash_platform_array(&canonical, platform, "ldflags", &append->ldflags);
            hash_platform_array(&canonical, platform, "resources", &append->resources);
            hash_platform_field(&canonical, platform, "subsystem", append->subsystem.data);
            hash_platform_array(&canonical, platform, "generate_lines", &append->generate_lines);
            hash_platform_array(&canonical, platform, "profile.debug.flags", &append->profile_debug_flags);
            hash_platform_array(&canonical, platform, "profile.debug.ldflags", &append->profile_debug_ldflags);
            hash_platform_array(&canonical, platform, "profile.release.flags", &append->profile_release_flags);
            hash_platform_array(&canonical, platform, "profile.release.ldflags", &append->profile_release_ldflags);
        }
    }
    String out = cast_hash_hex(canonical.data);
    string_free(&canonical);
    return out;
}

static void replace_string(String *dst, const char *value) {
    string_free(dst);
    *dst = string_create(value);
}

static void reset_string_array(Array *arr) {
    string_array_free(arr);
    *arr = string_array_create();
}

static Manifest synthesize_manifest(const char *name, const char *version, const Recipe *recipe, const Manifest *declaring, const char *registry_name) {
    bool is_cpp = strcmp(recipe->lang.data, "cpp") == 0 || strcmp(recipe->lang.data, "CPP") == 0;
    Manifest m = manifest_create_default(name, is_cpp, recipe->target_type.data);
    replace_string(&m.package.version, version);
    replace_string(&m.package.lang, recipe->lang.data);
    replace_string(&m.package.edition, recipe->edition.data);
    replace_string(&m.build.src_dir, ".");
    const PlatformConfig *append = &recipe->platforms[recipe_current_platform()];
    reset_string_array(&m.build.flags);
    string_array_append_all(&m.build.flags, &recipe->flags);
    string_array_append_all(&m.build.flags, &append->flags);
    string_array_append_all(&m.build.defines, &recipe->defines);
    string_array_append_all(&m.build.defines, &append->defines);
    reset_string_array(&m.build.cflags);
    reset_string_array(&m.build.cxxflags);
    reset_string_array(&m.build.include_dirs);
    if (recipe->include_dirs.len == 0) {
        string_array_push(&m.build.include_dirs, ".");
    } else {
        string_array_append_all(&m.build.include_dirs, &recipe->include_dirs);
    }
    string_array_append_all(&m.build.include_dirs, &append->include_dirs);
    reset_string_array(&m.build.sources);
    string_array_append_all(&m.build.sources, &recipe->sources);
    reset_string_array(&m.build.exclude);
    string_array_append_all(&m.build.exclude, &recipe->exclude);
    reset_string_array(&m.build.libs);
    string_array_append_all(&m.build.libs, &recipe->libs);
    reset_string_array(&m.build.pkg_config);
    string_array_append_all(&m.build.pkg_config, &recipe->pkg_config);
    string_array_append_all(&m.build.libs, &append->libs);
    string_array_append_all(&m.build.pkg_config, &append->pkg_config);
    string_array_append_all(&m.build.public_defines, &recipe->public_defines);
    string_array_append_all(&m.build.public_defines, &append->public_defines);
    string_array_append_all(&m.build.ldflags, &recipe->ldflags);
    string_array_append_all(&m.build.ldflags, &append->ldflags);
    string_array_append_all(&m.build.resources, &recipe->resources);
    string_array_append_all(&m.build.resources, &append->resources);
    if (recipe->subsystem.len > 0) replace_string(&m.build.subsystem, recipe->subsystem.data);
    if (append->subsystem.len > 0) replace_string(&m.build.subsystem, append->subsystem.data);
    string_array_append_all(&m.build.extra_sources, &append->sources);
    replace_string(&m.build.generate_file, recipe->generate_file.data);
    string_array_append_all(&m.build.generate_lines, &recipe->generate_lines);
    string_array_append_all(&m.build.generate_lines, &append->generate_lines);
    string_array_append_all(&m.profile_debug.flags, &append->profile_debug_flags);
    string_array_append_all(&m.profile_debug.ldflags, &append->profile_debug_ldflags);
    string_array_append_all(&m.profile_release.flags, &append->profile_release_flags);
    string_array_append_all(&m.profile_release.ldflags, &append->profile_release_ldflags);
    if (declaring) {
        for (size_t i = 0; i < declaring->registries.len; i++) {
            const Registry *source = (const Registry *)array_get(&declaring->registries, i);
            Registry *registry = malloc(sizeof(Registry));
            registry->name = string_clone(&source->name);
            registry->url = string_clone(&source->url);
            array_push(&m.registries, registry);
        }
    }
    for (size_t i = 0; i < recipe->depends.len; i++) {
        Dependency *dependency = malloc(sizeof(Dependency));
        dependency->name = string_create((const char *)array_get(&recipe->depends, i));
        dependency->kind = DEP_REGISTRY;
        dependency->shorthand = false;
        dependency->path = string_create(NULL);
        dependency->git = string_create(NULL);
        dependency->tag = string_create(NULL);
        dependency->rev = string_create(NULL);
        dependency->version = string_create(NULL);
        dependency->registry = string_create(registry_name ? registry_name : "");
        recipe_init(&dependency->recipe);
        array_push(&m.dependencies, dependency);
    }
    return m;
}

String cast_registry_package_display(const char *version, const char *tag, const char *rev) {
    if (version[0] != 0) return string_create(version);
    if (tag[0] != 0) return string_create(tag);
    char short_rev[8];
    memcpy(short_rev, rev, 7);
    short_rev[7] = 0;
    return string_create(short_rev);
}

PinnedPackage *cast_registry_finish_pinned(CastCollect *collect, const Manifest *declaring, const Dependency *dep, const char *source, const char *version,
                                           const char *git_url, const char *tag, const char *rev, const char *bare_path,
                                           const Recipe *index_recipe, bool lock_used, const CastLockEntry *lock_entry,
                                           const char *report_from, String *out_error) {
    String checkout_dir = string_create(NULL);
    String display = cast_registry_package_display(version, tag, rev);
    bool checkout_ok = cast_ensure_checkout(dep->name.data, display.data, bare_path, rev, &checkout_dir, out_error);
    string_free(&display);
    if (!checkout_ok) {
        string_free(&checkout_dir);
        return NULL;
    }
    const Recipe *recipe = NULL;
    if (dep->recipe.present) {
        recipe = &dep->recipe;
    } else if (index_recipe && index_recipe->present) {
        recipe = index_recipe;
    }

    Manifest manifest;
    String recipe_hash;
    if (recipe) {
        String display_version = string_create(version);
        if (display_version.len == 0 && tag[0] != 0) {
            String prefix = string_create(NULL);
            String tag_version = string_create(NULL);
            if (cast_tag_version_parts(tag, &prefix, &tag_version)) {
                string_free(&display_version);
                display_version = string_clone(&tag_version);
            } else {
                string_free(&display_version);
                display_version = string_create(tag);
            }
            string_free(&prefix);
            string_free(&tag_version);
        }
        if (display_version.len == 0) {
            string_free(&display_version);
            display_version = cast_registry_package_display("", "", rev);
        }
        manifest = synthesize_manifest(dep->name.data, display_version.data, recipe, declaring, dep->kind == DEP_REGISTRY ? dep->registry.data : NULL);
        string_free(&display_version);
        recipe_hash = recipe_hash_of(recipe);
    } else {
        String manifest_path = string_create(NULL);
        fs_path_join(checkout_dir.data, "Cast.toml", &manifest_path);
        bool has_native = fs_exists(manifest_path.data);
        string_free(&manifest_path);
        if (!has_native) {
            string_append_fmt(out_error, "dependency `%s` has no recipe and no native Cast.toml in its checkout at `%s`: add a recipe to [dependencies.%s] or use an index entry with a recipe",
                              dep->name.data, checkout_dir.data, dep->name.data);
            string_free(&checkout_dir);
            return NULL;
        }
        String loaded_path = string_create(NULL);
        String load_error = string_create(NULL);
        if (!manifest_load_from_dir(checkout_dir.data, &manifest, &loaded_path, &load_error)) {
            string_append_fmt(out_error, "dependency `%s`: %s", dep->name.data, load_error.data);
            string_free(&loaded_path);
            string_free(&load_error);
            string_free(&checkout_dir);
            return NULL;
        }
        string_free(&load_error);
        if (!string_equals(&manifest.package.name, dep->name.data)) {
            string_append_fmt(out_error, "dependency name `%s` does not match package name `%s` in `%s`",
                              dep->name.data, manifest.package.name.data, loaded_path.data);
            string_free(&loaded_path);
            manifest_free(&manifest);
            string_free(&checkout_dir);
            return NULL;
        }
        string_free(&loaded_path);
        Recipe native;
        recipe_init(&native);
        recipe_hash = recipe_hash_of(&native);
        recipe_free(&native);
    }

    if (!cast_is_library_target(manifest.package.target_type.data)) {
        string_append_fmt(out_error, "dependency `%s` has target_type `%s`, expected a library target (staticlib or dylib)",
                          dep->name.data, manifest.package.target_type.data);
        manifest_free(&manifest);
        string_free(&recipe_hash);
        string_free(&checkout_dir);
        return NULL;
    }
    if (collect->mode == REGISTRY_BUILD && lock_used && lock_entry && !string_equals(&recipe_hash, lock_entry->recipe_hash.data)) {
        cast_registry_lock_mismatch_fmt(out_error, dep->name.data, "recipe hash %s in the lock, %s from the current recipe", lock_entry->recipe_hash.data, recipe_hash.data);
        manifest_free(&manifest);
        string_free(&recipe_hash);
        string_free(&checkout_dir);
        return NULL;
    }

    PinnedPackage *pkg = malloc(sizeof(PinnedPackage));
    pkg->name = string_create(dep->name.data);
    pkg->source = string_create(source);
    pkg->version = string_create(version);
    pkg->git = string_create(git_url);
    pkg->tag = string_create(tag);
    pkg->rev = string_create(rev);
    pkg->recipe_hash = recipe_hash;
    pkg->checkout_dir = checkout_dir;
    pkg->identity = string_create(NULL);
    string_append_fmt(&pkg->identity, "%s|%s|%s|%s|%s|%s", source, git_url, version, tag, rev, recipe_hash.data);
    pkg->report_from = string_create(report_from ? report_from : "");
    pkg->manifest = manifest;
    return pkg;
}
