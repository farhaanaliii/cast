#include "registry.h"
#include "registry_internal.h"
#include "toml.h"
#include "colors.h"
#include "fs.h"
#include "process.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdint.h>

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
            String key = string_create(NULL);
            string_append_fmt(&key, "platforms.%s.sources", recipe_platform_name(platform));
            hash_array_field(&canonical, key.data, &append->sources);
            string_clear(&key);
            string_append_fmt(&key, "platforms.%s.defines", recipe_platform_name(platform));
            hash_array_field(&canonical, key.data, &append->defines);
            string_clear(&key);
            string_append_fmt(&key, "platforms.%s.libs", recipe_platform_name(platform));
            hash_array_field(&canonical, key.data, &append->libs);
            string_clear(&key);
            string_append_fmt(&key, "platforms.%s.include_dirs", recipe_platform_name(platform));
            hash_array_field(&canonical, key.data, &append->include_dirs);
            string_clear(&key);
            string_append_fmt(&key, "platforms.%s.public_defines", recipe_platform_name(platform));
            hash_array_field(&canonical, key.data, &append->public_defines);
            string_clear(&key);
            string_append_fmt(&key, "platforms.%s.pkg_config", recipe_platform_name(platform));
            hash_array_field(&canonical, key.data, &append->pkg_config);
            string_clear(&key);
            string_append_fmt(&key, "platforms.%s.flags", recipe_platform_name(platform));
            hash_array_field(&canonical, key.data, &append->flags);
            string_clear(&key);
            string_append_fmt(&key, "platforms.%s.ldflags", recipe_platform_name(platform));
            hash_array_field(&canonical, key.data, &append->ldflags);
            string_clear(&key);
            string_append_fmt(&key, "platforms.%s.resources", recipe_platform_name(platform));
            hash_array_field(&canonical, key.data, &append->resources);
            string_clear(&key);
            string_append_fmt(&key, "platforms.%s.subsystem", recipe_platform_name(platform));
            hash_field(&canonical, key.data, append->subsystem.data);
            string_clear(&key);
            string_append_fmt(&key, "platforms.%s.generate_lines", recipe_platform_name(platform));
            hash_array_field(&canonical, key.data, &append->generate_lines);
            string_clear(&key);
            string_append_fmt(&key, "platforms.%s.profile.debug.flags", recipe_platform_name(platform));
            hash_array_field(&canonical, key.data, &append->profile_debug_flags);
            string_clear(&key);
            string_append_fmt(&key, "platforms.%s.profile.debug.ldflags", recipe_platform_name(platform));
            hash_array_field(&canonical, key.data, &append->profile_debug_ldflags);
            string_clear(&key);
            string_append_fmt(&key, "platforms.%s.profile.release.flags", recipe_platform_name(platform));
            hash_array_field(&canonical, key.data, &append->profile_release_flags);
            string_clear(&key);
            string_append_fmt(&key, "platforms.%s.profile.release.ldflags", recipe_platform_name(platform));
            hash_array_field(&canonical, key.data, &append->profile_release_ldflags);
            string_free(&key);
        }
    }
    String out = cast_hash_hex(canonical.data);
    string_free(&canonical);
    return out;
}


static int compare_packages(const void *a, const void *b) {
    const PinnedPackage *pa = *(PinnedPackage *const *)a;
    const PinnedPackage *pb = *(PinnedPackage *const *)b;
    return strcmp(pa->name.data, pb->name.data);
}

static void pinned_free(PinnedPackage *pkg) {
    string_free(&pkg->name);
    string_free(&pkg->source);
    string_free(&pkg->version);
    string_free(&pkg->git);
    string_free(&pkg->tag);
    string_free(&pkg->rev);
    string_free(&pkg->recipe_hash);
    string_free(&pkg->checkout_dir);
    string_free(&pkg->identity);
    string_free(&pkg->report_from);
    manifest_free(&pkg->manifest);
    free(pkg);
}

void registry_resolution_free(RegistryResolution *resolution) {
    for (size_t i = 0; i < resolution->packages.len; i++) {
        pinned_free((PinnedPackage *)array_get(&resolution->packages, i));
    }
    array_free(&resolution->packages);
}

PinnedPackage *registry_find(RegistryResolution *resolution, const char *name) {
    for (size_t i = 0; i < resolution->packages.len; i++) {
        PinnedPackage *pkg = (PinnedPackage *)array_get(&resolution->packages, i);
        if (string_equals(&pkg->name, name)) return pkg;
    }
    return NULL;
}

static Manifest synthesize_manifest(const char *name, const char *version, const Recipe *recipe, const Manifest *declaring, const char *registry_name) {
    bool is_cpp = strcmp(recipe->lang.data, "cpp") == 0 || strcmp(recipe->lang.data, "CPP") == 0;
    Manifest m = manifest_create_default(name, is_cpp, recipe->target_type.data);
    string_free(&m.package.version);
    m.package.version = string_create(version);
    string_free(&m.package.lang);
    m.package.lang = string_create(recipe->lang.data);
    string_free(&m.package.edition);
    m.package.edition = string_create(recipe->edition.data);
    string_free(&m.build.src_dir);
    m.build.src_dir = string_create(".");
    string_array_free(&m.build.flags);
    m.build.flags = string_array_create();
    for (size_t i = 0; i < recipe->flags.len; i++) {
        string_array_push(&m.build.flags, (const char *)array_get(&recipe->flags, i));
    }
    const PlatformConfig *append = &recipe->platforms[recipe_current_platform()];
    for (size_t i = 0; i < append->flags.len; i++) {
        string_array_push(&m.build.flags, (const char *)array_get(&append->flags, i));
    }
    for (size_t i = 0; i < recipe->defines.len; i++) string_array_push(&m.build.defines, (const char *)array_get(&recipe->defines, i));
    for (size_t i = 0; i < append->defines.len; i++) string_array_push(&m.build.defines, (const char *)array_get(&append->defines, i));
    string_array_free(&m.build.cflags);
    m.build.cflags = string_array_create();
    string_array_free(&m.build.cxxflags);
    m.build.cxxflags = string_array_create();
    string_array_free(&m.build.include_dirs);
    m.build.include_dirs = string_array_create();
    if (recipe->include_dirs.len == 0) {
        string_array_push(&m.build.include_dirs, ".");
    } else {
        for (size_t i = 0; i < recipe->include_dirs.len; i++) {
            string_array_push(&m.build.include_dirs, (const char *)array_get(&recipe->include_dirs, i));
        }
    }
    for (size_t i = 0; i < append->include_dirs.len; i++) {
        string_array_push(&m.build.include_dirs, (const char *)array_get(&append->include_dirs, i));
    }
    string_array_free(&m.build.sources);
    m.build.sources = string_array_create();
    for (size_t i = 0; i < recipe->sources.len; i++) string_array_push(&m.build.sources, (const char *)array_get(&recipe->sources, i));
    string_array_free(&m.build.exclude);
    m.build.exclude = string_array_create();
    for (size_t i = 0; i < recipe->exclude.len; i++) string_array_push(&m.build.exclude, (const char *)array_get(&recipe->exclude, i));
    string_array_free(&m.build.libs);
    m.build.libs = string_array_create();
    for (size_t i = 0; i < recipe->libs.len; i++) string_array_push(&m.build.libs, (const char *)array_get(&recipe->libs, i));
    string_array_free(&m.build.pkg_config);
    m.build.pkg_config = string_array_create();
    for (size_t i = 0; i < recipe->pkg_config.len; i++) string_array_push(&m.build.pkg_config, (const char *)array_get(&recipe->pkg_config, i));
    for (size_t i = 0; i < append->libs.len; i++) string_array_push(&m.build.libs, (const char *)array_get(&append->libs, i));
    for (size_t i = 0; i < append->pkg_config.len; i++) string_array_push(&m.build.pkg_config, (const char *)array_get(&append->pkg_config, i));
    for (size_t i = 0; i < recipe->public_defines.len; i++) string_array_push(&m.build.public_defines, (const char *)array_get(&recipe->public_defines, i));
    for (size_t i = 0; i < append->public_defines.len; i++) string_array_push(&m.build.public_defines, (const char *)array_get(&append->public_defines, i));
    for (size_t i = 0; i < recipe->ldflags.len; i++) string_array_push(&m.build.ldflags, (const char *)array_get(&recipe->ldflags, i));
    for (size_t i = 0; i < append->ldflags.len; i++) string_array_push(&m.build.ldflags, (const char *)array_get(&append->ldflags, i));
    for (size_t i = 0; i < recipe->resources.len; i++) string_array_push(&m.build.resources, (const char *)array_get(&recipe->resources, i));
    for (size_t i = 0; i < append->resources.len; i++) string_array_push(&m.build.resources, (const char *)array_get(&append->resources, i));
    if (recipe->subsystem.len > 0) {
        string_free(&m.build.subsystem);
        m.build.subsystem = string_clone(&recipe->subsystem);
    }
    if (append->subsystem.len > 0) {
        string_free(&m.build.subsystem);
        m.build.subsystem = string_clone(&append->subsystem);
    }
    for (size_t i = 0; i < append->sources.len; i++) string_array_push(&m.build.extra_sources, (const char *)array_get(&append->sources, i));
    string_free(&m.build.generate_file);
    m.build.generate_file = string_clone(&recipe->generate_file);
    for (size_t i = 0; i < recipe->generate_lines.len; i++) string_array_push(&m.build.generate_lines, (const char *)array_get(&recipe->generate_lines, i));
    for (size_t i = 0; i < append->generate_lines.len; i++) string_array_push(&m.build.generate_lines, (const char *)array_get(&append->generate_lines, i));
    for (size_t i = 0; i < append->profile_debug_flags.len; i++) string_array_push(&m.profile_debug.flags, (const char *)array_get(&append->profile_debug_flags, i));
    for (size_t i = 0; i < append->profile_debug_ldflags.len; i++) string_array_push(&m.profile_debug.ldflags, (const char *)array_get(&append->profile_debug_ldflags, i));
    for (size_t i = 0; i < append->profile_release_flags.len; i++) string_array_push(&m.profile_release.flags, (const char *)array_get(&append->profile_release_flags, i));
    for (size_t i = 0; i < append->profile_release_ldflags.len; i++) string_array_push(&m.profile_release.ldflags, (const char *)array_get(&append->profile_release_ldflags, i));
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

static bool is_library_target(const char *target_type) {
    return strcmp(target_type, "staticlib") == 0 || strcmp(target_type, "dylib") == 0 ||
           strcmp(target_type, "sharedlib") == 0 || strcmp(target_type, "cdylib") == 0 ||
           strcmp(target_type, "dll") == 0;
}

typedef struct {
    String name;
    String identity;
    String desc;
} SeenDependency;

typedef struct {
    const char *root_dir;
    bool offline;
    RegistryMode mode;
    const char *update_name;
    Array lock_entries;
    bool lock_exists;
    Array *packages;
    Array seen;
    Array stack_names;
    bool update_found;
} Collect;

static bool collect_manifest(const Manifest *manifest, const char *dir, Collect *collect, String *out_error);

static void lock_mismatch(String *out_error, const char *dep_name, const char *detail) {
    string_append_fmt(out_error, "dependency `%s` does not match Cast.lock: %s, run `cast update`", dep_name, detail);
}

static bool in_stack(const Collect *collect, const char *name) {
    return string_array_contains(&collect->stack_names, name);
}

static bool cycle_error(Collect *collect, const char *name, String *out_error) {
    string_append_str(out_error, "dependency cycle detected: ");
    bool started = false;
    for (size_t i = 0; i < collect->stack_names.len; i++) {
        const char *stack_name = (const char *)array_get(&collect->stack_names, i);
        if (strcmp(stack_name, name) == 0) started = true;
        if (started) string_append_fmt(out_error, "%s -> ", stack_name);
    }
    string_append_str(out_error, name);
    return false;
}

/* Returns 1 when already seen with the same identity, 0 when new,
 * and -1 on conflict with out_error set. */
static int seen_check(Collect *collect, const char *name, const char *identity, const char *desc, String *out_error) {
    for (size_t i = 0; i < collect->seen.len; i++) {
        const SeenDependency *seen = (const SeenDependency *)array_get(&collect->seen, i);
        if (!string_equals(&seen->name, name)) continue;
        if (string_equals(&seen->identity, identity)) return 1;
        string_append_fmt(out_error, "dependency conflict: `%s` resolves to both %s and %s", name, seen->desc.data, desc);
        return -1;
    }
    SeenDependency *seen = malloc(sizeof(SeenDependency));
    seen->name = string_create(name);
    seen->identity = string_create(identity);
    seen->desc = string_create(desc);
    array_push(&collect->seen, seen);
    return 0;
}

static String package_display(const char *version, const char *tag, const char *rev) {
    if (version[0] != 0) return string_create(version);
    if (tag[0] != 0) return string_create(tag);
    char short_rev[8];
    memcpy(short_rev, rev, 7);
    short_rev[7] = 0;
    return string_create(short_rev);
}

static PinnedPackage *finish_pinned(Collect *collect, const Manifest *declaring, const Dependency *dep, const char *source, const char *version,
                                    const char *git_url, const char *tag, const char *rev, const char *bare_path,
                                    const Recipe *index_recipe, bool lock_used, const CastLockEntry *lock_entry,
                                    const char *report_from, String *out_error) {
    String checkout_dir = string_create(NULL);
    String display = package_display(version, tag, rev);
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
            char short_rev[8];
            memcpy(short_rev, rev, 7);
            short_rev[7] = 0;
            string_free(&display_version);
            display_version = string_create(short_rev);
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

    if (!is_library_target(manifest.package.target_type.data)) {
        string_append_fmt(out_error, "dependency `%s` has target_type `%s`, expected a library target (staticlib or dylib)",
                          dep->name.data, manifest.package.target_type.data);
        manifest_free(&manifest);
        string_free(&recipe_hash);
        string_free(&checkout_dir);
        return NULL;
    }
    if (collect->mode == REGISTRY_BUILD && lock_used && lock_entry && !string_equals(&recipe_hash, lock_entry->recipe_hash.data)) {
        String detail = string_create(NULL);
        string_append_fmt(&detail, "recipe hash %s in the lock, %s from the current recipe", lock_entry->recipe_hash.data, recipe_hash.data);
        lock_mismatch(out_error, dep->name.data, detail.data);
        string_free(&detail);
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

static bool lock_matches_entry(const CastLockEntry *lock_entry, const CastIndex *index, const CastIndexEntry *entry) {
    return string_equals(&lock_entry->git, index->git.data) && string_equals(&lock_entry->tag, entry->tag.data) &&
           (entry->rev.len == 0 || string_equals(&lock_entry->rev, entry->rev.data));
}

static PinnedPackage *resolve_registry_dependency(Collect *collect, const Manifest *declaring, const Dependency *dep,
                                                  const CastLockEntry *lock_entry, bool selected, String *out_error) {
    const Registry *registry = manifest_find_registry(declaring, dep->registry.data);
    if (!registry) {
        string_append_fmt(out_error, "dependency `%s` uses registry `%s`, which is not declared in [registries]", dep->name.data, dep->registry.data);
        return NULL;
    }
    String source = string_create(NULL);
    string_append_fmt(&source, "registry+%s", dep->registry.data);

    String index_path = string_create(NULL);
    if (!cast_cache_path("index", registry->name.data, registry->url.data, &index_path, out_error)) {
        string_free(&source);
        string_free(&index_path);
        return NULL;
    }
    bool index_existed = fs_exists(index_path.data);
    String ensured_path = string_create(NULL);
    if (!cast_ensure_index(dep->name.data, registry->name.data, registry->url.data, collect->offline, &ensured_path, out_error)) {
        string_free(&source);
        string_free(&index_path);
        string_free(&ensured_path);
        return NULL;
    }
    string_free(&index_path);
    index_path = ensured_path;

    bool fetched = false;
    if (selected && !collect->offline) {
        if (!cast_fetch_index(dep->name.data, registry->name.data, index_path.data, registry->url.data, out_error)) {
            string_free(&source);
            string_free(&index_path);
            return NULL;
        }
        fetched = true;
    }

    CastIndex index;
    String load_error = string_create(NULL);
    if (!cast_index_load(index_path.data, dep->name.data, &index, &load_error)) {
        if (index_existed && !fetched && !collect->offline) {
            string_clear(&load_error);
            if (!cast_fetch_index(dep->name.data, registry->name.data, index_path.data, registry->url.data, &load_error) ||
                !cast_index_load(index_path.data, dep->name.data, &index, &load_error)) {
                string_append_str(out_error, load_error.data);
                string_free(&load_error);
                string_free(&source);
                string_free(&index_path);
                return NULL;
            }
            fetched = true;
        } else {
            string_append_str(out_error, load_error.data);
            string_free(&load_error);
            string_free(&source);
            string_free(&index_path);
            return NULL;
        }
    }
    string_free(&load_error);

    bool any_version = dep->version.len == 0;
    bool lock_source_ok = lock_entry && string_equals(&lock_entry->source, source.data);
    int lock_vs_manifest = lock_entry ? cast_version_compare(lock_entry->version.data, dep->version.data) : 2;
    bool lock_version_ok = lock_source_ok && (any_version || lock_vs_manifest == 0 || lock_vs_manifest == 1 ||
                                              (lock_vs_manifest == 2 && string_equals(&lock_entry->version, dep->version.data)));

    String chosen = string_create(NULL);
    String report_from = string_create(NULL);
    bool lock_used = false;
    if (selected) {
        const char *baseline = lock_version_ok ? lock_entry->version.data : dep->version.data;
        string_append_str(&chosen, baseline);
        if (cast_version_parseable(baseline)) {
            for (size_t i = 0; i < index.entries.len; i++) {
                const CastIndexEntry *entry = (const CastIndexEntry *)array_get(&index.entries, i);
                if (cast_version_compare(entry->version.data, chosen.data) == 1) {
                    string_clear(&chosen);
                    string_append_str(&chosen, entry->version.data);
                }
            }
        }
        if (any_version && !lock_version_ok) {
            string_clear(&chosen);
            for (size_t i = 0; i < index.entries.len; i++) {
                const CastIndexEntry *entry = (const CastIndexEntry *)array_get(&index.entries, i);
                if (chosen.len == 0 || cast_version_compare(entry->version.data, chosen.data) == 1) {
                    string_clear(&chosen);
                    string_append_str(&chosen, entry->version.data);
                }
            }
        }
        if (!string_equals(&chosen, baseline)) string_append_str(&report_from, baseline);
        lock_used = lock_version_ok && string_equals(&chosen, lock_entry->version.data);
    } else if (lock_entry && collect->mode == REGISTRY_BUILD) {
        if (!lock_version_ok) {
            String detail = string_create(NULL);
            string_append_fmt(&detail, "lock has %s %s, manifest asks for version %s from registry `%s`",
                              lock_entry->source.data, lock_entry->version.data, dep->version.data, dep->registry.data);
            lock_mismatch(out_error, dep->name.data, detail.data);
            string_free(&detail);
            string_free(&chosen);
            string_free(&report_from);
            string_free(&source);
            string_free(&index_path);
            cast_index_free(&index);
            return NULL;
        }
        string_append_str(&chosen, lock_entry->version.data);
        lock_used = true;
    } else if (lock_version_ok && cast_index_find(&index, lock_entry->version.data)) {
        const CastIndexEntry *entry = cast_index_find(&index, lock_entry->version.data);
        if (lock_matches_entry(lock_entry, &index, entry)) {
            string_append_str(&chosen, lock_entry->version.data);
            lock_used = true;
        } else {
            string_append_str(&chosen, dep->version.data);
        }
    } else if (any_version) {
        for (size_t i = 0; i < index.entries.len; i++) {
            const CastIndexEntry *entry = (const CastIndexEntry *)array_get(&index.entries, i);
            if (chosen.len == 0 || cast_version_compare(entry->version.data, chosen.data) == 1) {
                string_clear(&chosen);
                string_append_str(&chosen, entry->version.data);
            }
        }
    } else {
        string_append_str(&chosen, dep->version.data);
    }

    const CastIndexEntry *entry = cast_index_find(&index, chosen.data);
    if (!entry && index_existed && !fetched && !collect->offline) {
        CastIndex refreshed;
        String refresh_error = string_create(NULL);
        if (cast_fetch_index(dep->name.data, registry->name.data, index_path.data, registry->url.data, &refresh_error) &&
            cast_index_load(index_path.data, dep->name.data, &refreshed, &refresh_error)) {
            cast_index_free(&index);
            index = refreshed;
            entry = cast_index_find(&index, chosen.data);
            fetched = true;
        }
        string_free(&refresh_error);
    }
    if (!entry) {
        if (lock_used) {
            String detail = string_create(NULL);
            string_append_fmt(&detail, "locked version %s is not in registry `%s`", chosen.data, dep->registry.data);
            lock_mismatch(out_error, dep->name.data, detail.data);
            string_free(&detail);
        } else {
            string_append_fmt(out_error, "dependency `%s` version %s is not in registry `%s` index at `%s`",
                              dep->name.data, chosen.data, dep->registry.data, index_path.data);
        }
        string_free(&chosen);
        string_free(&report_from);
        string_free(&source);
        string_free(&index_path);
        cast_index_free(&index);
        return NULL;
    }
    if (lock_used && !selected && !lock_matches_entry(lock_entry, &index, entry)) {
        String detail = string_create(NULL);
        string_append_fmt(&detail, "lock pins %s tag %s rev %s, index pins %s tag %s rev %s",
                          lock_entry->git.data, lock_entry->tag.len > 0 ? lock_entry->tag.data : "none", lock_entry->rev.data,
                          index.git.data, entry->tag.len > 0 ? entry->tag.data : "none",
                          entry->rev.len > 0 ? entry->rev.data : "none");
        lock_mismatch(out_error, dep->name.data, detail.data);
        string_free(&detail);
        string_free(&chosen);
        string_free(&report_from);
        string_free(&source);
        string_free(&index_path);
        cast_index_free(&index);
        return NULL;
    }

    String git_url = string_clone(&index.git);
    String tag = string_clone(&entry->tag);
    String rev = string_clone(&entry->rev);
    Recipe index_recipe;
    recipe_clone(&entry->recipe, &index_recipe);
    cast_index_free(&index);
    string_free(&index_path);

    String bare_path = string_create(NULL);
    PinnedPackage *pkg = NULL;
    bool bare_ok = cast_ensure_bare(dep->name.data, git_url.data, collect->offline, &bare_path, out_error);
    if (bare_ok && selected && !collect->offline) {
        bare_ok = cast_fetch_bare(dep->name.data, bare_path.data, git_url.data, out_error);
    }
    if (bare_ok) {
        String spec = string_create(NULL);
        if (tag.len > 0) {
            string_append_fmt(&spec, "refs/tags/%s", tag.data);
        } else {
            string_append_str(&spec, rev.data);
        }
        String resolved = string_create(NULL);
        String fetch_error = string_create(NULL);
        bool resolved_ok = cast_resolve_rev_with_fetch(dep->name.data, bare_path.data, git_url.data, spec.data,
                                                  collect->offline, &resolved, &fetch_error);
        string_free(&spec);
        if (!resolved_ok) {
            if (tag.len > 0) {
                string_append_fmt(out_error, "dependency `%s`: tag `%s` not found in `%s`", dep->name.data, tag.data, git_url.data);
            } else {
                string_append_fmt(out_error, "dependency `%s`: rev `%s` not found in `%s`", dep->name.data, rev.data, git_url.data);
            }
            if (fetch_error.len > 0) string_append_fmt(out_error, " (%s)", fetch_error.data);
        } else if (rev.len > 0 && !string_equals(&resolved, rev.data)) {
            string_append_fmt(out_error, "dependency `%s`: tag `%s` in `%s` resolves to rev %s, but the index pins rev %s, run `cast update` after the index is fixed",
                              dep->name.data, tag.data, git_url.data, resolved.data, rev.data);
        } else if (lock_used && !selected && !string_equals(&resolved, lock_entry->rev.data)) {
            String detail = string_create(NULL);
            string_append_fmt(&detail, "lock pins rev %s, but tag `%s` now resolves to rev %s",
                              lock_entry->rev.data, tag.data, resolved.data);
            lock_mismatch(out_error, dep->name.data, detail.data);
            string_free(&detail);
        } else {
            pkg = finish_pinned(collect, declaring, dep, source.data, chosen.data, git_url.data, tag.data, resolved.data,
                                bare_path.data, &index_recipe, lock_used, lock_entry, report_from.data, out_error);
        }
        string_free(&resolved);
        string_free(&fetch_error);
    }
    string_free(&bare_path);
    recipe_free(&index_recipe);
    string_free(&git_url);
    string_free(&tag);
    string_free(&rev);
    string_free(&chosen);
    string_free(&report_from);
    string_free(&source);
    return pkg;
}

static bool tag_lock_ok(const Dependency *dep, const CastLockEntry *lock_entry) {
    if (!lock_entry || !string_equals(&lock_entry->source, "git")) return false;
    if (!string_equals(&lock_entry->git, dep->git.data)) return false;
    if (lock_entry->tag.len == 0) return false;
    if (string_equals(&lock_entry->tag, dep->tag.data)) return true;
    String lock_prefix = string_create(NULL);
    String lock_version = string_create(NULL);
    String dep_prefix = string_create(NULL);
    String dep_version = string_create(NULL);
    bool ok = cast_tag_version_parts(lock_entry->tag.data, &lock_prefix, &lock_version) &&
              cast_tag_version_parts(dep->tag.data, &dep_prefix, &dep_version) &&
              string_equals(&lock_prefix, dep_prefix.data) &&
              cast_version_compare(lock_version.data, dep_version.data) >= 0 &&
              cast_version_compare(lock_version.data, dep_version.data) != 2;
    string_free(&lock_prefix);
    string_free(&lock_version);
    string_free(&dep_prefix);
    string_free(&dep_version);
    return ok;
}

static PinnedPackage *resolve_git_dependency(Collect *collect, const Dependency *dep,
                                             const CastLockEntry *lock_entry, bool selected, String *out_error) {
    String bare_path = string_create(NULL);
    if (!cast_ensure_bare(dep->name.data, dep->git.data, collect->offline, &bare_path, out_error)) {
        string_free(&bare_path);
        return NULL;
    }
    String target_tag = string_create(NULL);
    String target_spec = string_create(NULL);
    String expected_rev = string_create(NULL);
    String report_from = string_create(NULL);
    bool lock_used = false;

    if (dep->rev.len > 0) {
        string_append_str(&target_spec, dep->rev.data);
        bool lock_ok = lock_entry && string_equals(&lock_entry->source, "git") &&
                       string_equals(&lock_entry->git, dep->git.data) && lock_entry->tag.len == 0 &&
                       strncmp(lock_entry->rev.data, dep->rev.data, dep->rev.len) == 0;
        if (lock_entry && collect->mode == REGISTRY_BUILD && !lock_ok) {
            String detail = string_create(NULL);
            string_append_fmt(&detail, "lock pins %s rev %s, manifest asks for git `%s` rev %s",
                              lock_entry->git.data, lock_entry->rev.data, dep->git.data, dep->rev.data);
            lock_mismatch(out_error, dep->name.data, detail.data);
            string_free(&detail);
            string_free(&bare_path);
            string_free(&target_tag);
            string_free(&target_spec);
            string_free(&expected_rev);
            string_free(&report_from);
            return NULL;
        }
        if (lock_ok) {
            string_append_str(&expected_rev, lock_entry->rev.data);
            lock_used = true;
        }
    } else {
        bool lock_ok = tag_lock_ok(dep, lock_entry);
        if (selected) {
            const char *baseline = lock_ok ? lock_entry->tag.data : dep->tag.data;
            string_append_str(&target_tag, baseline);
            String baseline_prefix = string_create(NULL);
            String baseline_version = string_create(NULL);
            if (cast_tag_version_parts(baseline, &baseline_prefix, &baseline_version)) {
                if (!collect->offline) {
                    String fetch_error = string_create(NULL);
                    bool fetched = cast_fetch_bare(dep->name.data, bare_path.data, dep->git.data, &fetch_error);
                    if (!fetched) {
                        string_append_str(out_error, fetch_error.data);
                        string_free(&fetch_error);
                        string_free(&baseline_prefix);
                        string_free(&baseline_version);
                        string_free(&bare_path);
                        string_free(&target_tag);
                        string_free(&target_spec);
                        string_free(&expected_rev);
                        string_free(&report_from);
                        return NULL;
                    }
                    string_free(&fetch_error);
                }
                Array tags;
                if (cast_list_tags(bare_path.data, &tags)) {
                    String best_version = string_clone(&baseline_version);
                    for (size_t i = 0; i < tags.len; i++) {
                        const char *tag = (const char *)array_get(&tags, i);
                        String prefix = string_create(NULL);
                        String version = string_create(NULL);
                        if (cast_tag_version_parts(tag, &prefix, &version) && string_equals(&prefix, baseline_prefix.data) &&
                            cast_version_compare(version.data, best_version.data) == 1) {
                            string_clear(&target_tag);
                            string_append_str(&target_tag, tag);
                            string_free(&best_version);
                            best_version = string_clone(&version);
                        }
                        string_free(&prefix);
                        string_free(&version);
                    }
                    string_free(&best_version);
                    string_array_free(&tags);
                }
            }
            string_free(&baseline_prefix);
            string_free(&baseline_version);
            if (!string_equals(&target_tag, baseline)) string_append_str(&report_from, baseline);
            if (lock_ok && string_equals(&target_tag, lock_entry->tag.data)) {
                string_append_str(&expected_rev, lock_entry->rev.data);
                lock_used = true;
            }
        } else if (lock_entry && collect->mode == REGISTRY_BUILD) {
            if (!lock_ok) {
                String detail = string_create(NULL);
                string_append_fmt(&detail, "lock pins %s tag %s, manifest asks for git `%s` tag %s",
                                  lock_entry->git.data, lock_entry->tag.data, dep->git.data, dep->tag.data);
                lock_mismatch(out_error, dep->name.data, detail.data);
                string_free(&detail);
                string_free(&bare_path);
                string_free(&target_tag);
                string_free(&target_spec);
                string_free(&expected_rev);
                string_free(&report_from);
                return NULL;
            }
            string_append_str(&target_tag, lock_entry->tag.data);
            string_append_str(&expected_rev, lock_entry->rev.data);
            lock_used = true;
        } else if (lock_ok) {
            string_append_str(&target_tag, lock_entry->tag.data);
            string_append_str(&expected_rev, lock_entry->rev.data);
            lock_used = true;
        } else {
            string_append_str(&target_tag, dep->tag.data);
        }
        string_append_fmt(&target_spec, "refs/tags/%s", target_tag.data);
    }

    String resolved = string_create(NULL);
    String fetch_error = string_create(NULL);
    bool resolved_ok = cast_resolve_rev_with_fetch(dep->name.data, bare_path.data, dep->git.data, target_spec.data,
                                              collect->offline, &resolved, &fetch_error);
    PinnedPackage *pkg = NULL;
    if (!resolved_ok) {
        if (dep->tag.len > 0) {
            string_append_fmt(out_error, "dependency `%s`: tag `%s` not found in `%s`", dep->name.data, target_tag.data, dep->git.data);
        } else {
            string_append_fmt(out_error, "dependency `%s`: rev `%s` not found in `%s`", dep->name.data, dep->rev.data, dep->git.data);
        }
        if (fetch_error.len > 0) string_append_fmt(out_error, " (%s)", fetch_error.data);
    } else if (expected_rev.len > 0 && !string_equals(&resolved, expected_rev.data)) {
        String detail = string_create(NULL);
        string_append_fmt(&detail, "lock pins rev %s, but `%s` now resolves to rev %s", expected_rev.data,
                          target_tag.len > 0 ? target_tag.data : dep->rev.data, resolved.data);
        lock_mismatch(out_error, dep->name.data, detail.data);
        string_free(&detail);
    } else {
        pkg = finish_pinned(collect, NULL, dep, "git", "", dep->git.data, target_tag.data, resolved.data,
                            bare_path.data, NULL, lock_used, lock_entry, report_from.data, out_error);
    }
    string_free(&resolved);
    string_free(&fetch_error);
    string_free(&bare_path);
    string_free(&target_tag);
    string_free(&target_spec);
    string_free(&expected_rev);
    string_free(&report_from);
    return pkg;
}

static PinnedPackage *resolve_pinned(Collect *collect, const Manifest *declaring, const Dependency *dep, String *out_error) {
    const CastLockEntry *lock_entry = cast_lock_find(&collect->lock_entries, dep->name.data);
    if (collect->mode == REGISTRY_BUILD && collect->lock_exists && !lock_entry) {
        lock_mismatch(out_error, dep->name.data, "the lock has no entry for it");
        return NULL;
    }
    bool selected = collect->mode == REGISTRY_UPDATE &&
                    (!collect->update_name || strcmp(collect->update_name, dep->name.data) == 0);
    if (dep->kind == DEP_REGISTRY) {
        return resolve_registry_dependency(collect, declaring, dep, lock_entry, selected, out_error);
    }
    return resolve_git_dependency(collect, dep, lock_entry, selected, out_error);
}

static bool collect_path_dependency(Collect *collect, const Dependency *dep, const char *dir, String *out_error) {
    String dep_dir = string_create(NULL);
    if (fs_path_is_absolute(dep->path.data)) {
        string_append_str(&dep_dir, dep->path.data);
    } else {
        fs_path_join(dir, dep->path.data, &dep_dir);
    }
    String canonical = string_create(NULL);
    if (!fs_canonical_path(dep_dir.data, &canonical)) {
        string_append_fmt(out_error, "dependency `%s` path `%s` does not exist", dep->name.data, dep_dir.data);
        string_free(&dep_dir);
        string_free(&canonical);
        return false;
    }
    string_free(&dep_dir);
    String identity = string_create(NULL);
    string_append_fmt(&identity, "path|%s", canonical.data);
    String desc = string_create(NULL);
    string_append_fmt(&desc, "path `%s`", canonical.data);
    int seen = seen_check(collect, dep->name.data, identity.data, desc.data, out_error);
    string_free(&identity);
    string_free(&desc);
    if (seen != 0) {
        string_free(&canonical);
        return seen > 0;
    }

    Manifest dep_manifest;
    String manifest_path = string_create(NULL);
    String load_error = string_create(NULL);
    if (!manifest_load_from_dir(canonical.data, &dep_manifest, &manifest_path, &load_error)) {
        string_append_fmt(out_error, "dependency `%s`: %s", dep->name.data, load_error.data);
        string_free(&manifest_path);
        string_free(&load_error);
        string_free(&canonical);
        return false;
    }
    string_free(&load_error);
    if (!string_equals(&dep_manifest.package.name, dep->name.data)) {
        string_append_fmt(out_error, "dependency name `%s` does not match package name `%s` in `%s`",
                          dep->name.data, dep_manifest.package.name.data, manifest_path.data);
        string_free(&manifest_path);
        manifest_free(&dep_manifest);
        string_free(&canonical);
        return false;
    }
    string_free(&manifest_path);
    if (!is_library_target(dep_manifest.package.target_type.data)) {
        string_append_fmt(out_error, "dependency `%s` has target_type `%s`, expected a library target (staticlib or dylib)",
                          dep->name.data, dep_manifest.package.target_type.data);
        manifest_free(&dep_manifest);
        string_free(&canonical);
        return false;
    }
    string_array_push(&collect->stack_names, dep->name.data);
    bool ok = collect_manifest(&dep_manifest, canonical.data, collect, out_error);
    free(array_get(&collect->stack_names, collect->stack_names.len - 1));
    collect->stack_names.len--;
    manifest_free(&dep_manifest);
    string_free(&canonical);
    return ok;
}

static bool collect_manifest(const Manifest *manifest, const char *dir, Collect *collect, String *out_error) {
    for (size_t i = 0; i < manifest->dependencies.len; i++) {
        const Dependency *dep = (const Dependency *)array_get(&manifest->dependencies, i);
        if (collect->update_name && strcmp(collect->update_name, dep->name.data) == 0) {
            collect->update_found = true;
        }
        if (in_stack(collect, dep->name.data)) {
            return cycle_error(collect, dep->name.data, out_error);
        }
        if (dep->kind == DEP_PATH) {
            if (!collect_path_dependency(collect, dep, dir, out_error)) return false;
            continue;
        }
        PinnedPackage *pkg = resolve_pinned(collect, manifest, dep, out_error);
        if (!pkg) return false;
        String desc = string_create(NULL);
        if (pkg->version.len > 0) {
            string_append_fmt(&desc, "%s version %s from `%s` at rev %s", pkg->source.data, pkg->version.data, pkg->git.data, pkg->rev.data);
        } else if (pkg->tag.len > 0) {
            string_append_fmt(&desc, "git `%s` tag %s at rev %s", pkg->git.data, pkg->tag.data, pkg->rev.data);
        } else {
            string_append_fmt(&desc, "git `%s` at rev %s", pkg->git.data, pkg->rev.data);
        }
        int seen = seen_check(collect, dep->name.data, pkg->identity.data, desc.data, out_error);
        string_free(&desc);
        if (seen != 0) {
            pinned_free(pkg);
            if (seen < 0) return false;
            continue;
        }
        array_push(collect->packages, pkg);
        string_array_push(&collect->stack_names, dep->name.data);
        bool ok = collect_manifest(&pkg->manifest, pkg->checkout_dir.data, collect, out_error);
        free(array_get(&collect->stack_names, collect->stack_names.len - 1));
        collect->stack_names.len--;
        if (!ok) return false;
    }
    return true;
}


static bool registry_collect_locked(const Manifest *root, const char *root_dir, bool offline, RegistryMode mode,
                      const char *update_name, RegistryResolution *out_resolution,
                      Array *out_changes, String *out_error) {
    out_resolution->packages = array_create(4);
    *out_changes = string_array_create();

    Collect collect;
    collect.root_dir = root_dir;
    collect.offline = offline;
    collect.mode = mode;
    collect.update_name = update_name;
    collect.packages = &out_resolution->packages;
    collect.seen = array_create(8);
    collect.stack_names = string_array_create();
    collect.update_found = false;
    if (!cast_lock_load(root_dir, &collect.lock_entries, &collect.lock_exists, out_error)) {
        array_free(&collect.seen);
        string_array_free(&collect.stack_names);
        registry_resolution_free(out_resolution);
        out_resolution->packages = array_create(0);
        return false;
    }

    String root_identity = string_create(NULL);
    string_append_fmt(&root_identity, "root|%s", root_dir);
    seen_check(&collect, root->package.name.data, root_identity.data, "the root package", out_error);
    string_free(&root_identity);
    string_array_push(&collect.stack_names, root->package.name.data);

    bool ok = collect_manifest(root, root_dir, &collect, out_error);

    if (ok && mode == REGISTRY_UPDATE && update_name && !collect.update_found) {
        string_append_fmt(out_error, "dependency `%s` not found in the dependency graph", update_name);
        ok = false;
    }
    if (ok && mode == REGISTRY_BUILD && collect.lock_exists) {
        for (size_t i = 0; ok && i < collect.lock_entries.len; i++) {
            const CastLockEntry *entry = (const CastLockEntry *)array_get(&collect.lock_entries, i);
            if (!registry_find(out_resolution, entry->name.data)) {
                String detail = string_create(NULL);
                string_append_fmt(&detail, "the lock also pins `%s`, which is no longer a dependency", entry->name.data);
                lock_mismatch(out_error, entry->name.data, detail.data);
                string_free(&detail);
                ok = false;
            }
        }
    }
    if (ok && mode == REGISTRY_BUILD && !collect.lock_exists && out_resolution->packages.len > 0) {
        print_status("Locking", COLOR_BOLD_CYAN, "%zu packages to highest compatible versions",
                     out_resolution->packages.len);
        ok = cast_lock_write(root_dir, &out_resolution->packages, out_error);
    }
    if (ok && mode == REGISTRY_UPDATE) {
        if (out_resolution->packages.len > 1) {
            qsort(out_resolution->packages.items, out_resolution->packages.len, sizeof(void *), compare_packages);
        }
        for (size_t i = 0; i < out_resolution->packages.len; i++) {
            const PinnedPackage *pkg = (const PinnedPackage *)array_get(&out_resolution->packages, i);
            String display = package_display(pkg->version.data, pkg->tag.data, pkg->rev.data);
            const CastLockEntry *old = cast_lock_find(&collect.lock_entries, pkg->name.data);
            bool changed = false;
            String from = string_create(NULL);
            if (pkg->report_from.len > 0 && !string_equals(&pkg->report_from, display.data)) {
                changed = true;
                string_append_str(&from, pkg->report_from.data);
            } else if (old && (!string_equals(&old->source, pkg->source.data) || !string_equals(&old->git, pkg->git.data) ||
                               !string_equals(&old->version, pkg->version.data) || !string_equals(&old->tag, pkg->tag.data) ||
                               !string_equals(&old->rev, pkg->rev.data) || !string_equals(&old->recipe_hash, pkg->recipe_hash.data))) {
                changed = true;
                String old_display = package_display(old->version.data, old->tag.data, old->rev.data);
                string_append_str(&from, old_display.data);
                string_free(&old_display);
            }
            if (changed) {
                String line = string_create(NULL);
                string_append_fmt(&line, "Updating %s %s -> %s", pkg->name.data, from.data, display.data);
                string_array_push(out_changes, line.data);
                string_free(&line);
            }
            string_free(&from);
            string_free(&display);
        }
        for (size_t i = 0; i < collect.lock_entries.len; i++) {
            const CastLockEntry *old = (const CastLockEntry *)array_get(&collect.lock_entries, i);
            if (!registry_find(out_resolution, old->name.data)) {
                String display = package_display(old->version.data, old->tag.data, old->rev.data);
                String line = string_create(NULL);
                string_append_fmt(&line, "Removing %s %s", old->name.data, display.data);
                string_array_push(out_changes, line.data);
                string_free(&line);
                string_free(&display);
            }
        }
        if (out_resolution->packages.len > 0) {
            ok = cast_lock_write(root_dir, &out_resolution->packages, out_error);
        } else if (collect.lock_exists) {
            String path = string_create(NULL);
            fs_path_join(root_dir, "Cast.lock", &path);
            if (remove(path.data) != 0) {
                string_append_fmt(out_error, "could not remove stale lockfile `%s`", path.data);
                ok = false;
            }
            string_free(&path);
        }
    }

    string_array_free(&collect.stack_names);
    for (size_t i = 0; i < collect.seen.len; i++) {
        SeenDependency *seen = (SeenDependency *)array_get(&collect.seen, i);
        string_free(&seen->name);
        string_free(&seen->identity);
        string_free(&seen->desc);
        free(seen);
    }
    array_free(&collect.seen);
    for (size_t i = 0; i < collect.lock_entries.len; i++) {
        cast_lock_entry_free((CastLockEntry *)array_get(&collect.lock_entries, i));
    }
    array_free(&collect.lock_entries);

    if (!ok) {
        registry_resolution_free(out_resolution);
        out_resolution->packages = array_create(0);
        string_array_free(out_changes);
        *out_changes = string_array_create();
    }
    return ok;
}

/* One cache writer at a time, across processes. Cloning bare repos,
 * fetching, resetting the index, and creating checkouts all mutate
 * the shared cache; two Cast runs resolving the same dependency
 * would otherwise race and corrupt each other's clone. The second
 * run waits, then reuses the finished cache. Projects with no
 * dependencies never touch the cache and take no lock. */
bool registry_collect(const Manifest *root, const char *root_dir, bool offline, RegistryMode mode,
                      const char *update_name, RegistryResolution *out_resolution,
                      Array *out_changes, String *out_error) {
    if (root->dependencies.len == 0) {
        return registry_collect_locked(root, root_dir, offline, mode, update_name, out_resolution, out_changes, out_error);
    }
    String home = string_create(NULL);
    if (!cast_cache_home(&home, out_error)) {
        string_free(&home);
        out_resolution->packages = array_create(0);
        *out_changes = string_array_create();
        return false;
    }
    String lock_path = string_create(NULL);
    fs_path_join(home.data, "cache.lock", &lock_path);
    string_free(&home);
    FsLock lock;
    if (!fs_lock_acquire(lock_path.data, &lock, out_error)) {
        string_free(&lock_path);
        out_resolution->packages = array_create(0);
        *out_changes = string_array_create();
        return false;
    }
    string_free(&lock_path);
    bool ok = registry_collect_locked(root, root_dir, offline, mode, update_name, out_resolution, out_changes, out_error);
    fs_lock_release(&lock);
    return ok;
}
