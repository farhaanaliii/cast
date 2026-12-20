#include "commands.h"
#include "commands_internal.h"
#include "manifest.h"
#include "registry.h"
#include "fs.h"
#include "colors.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

static const Dependency *find_dependency(const Manifest *manifest, const char *name) {
    for (size_t i = 0; i < manifest->dependencies.len; i++) {
        const Dependency *dependency = (const Dependency *)array_get(&manifest->dependencies, i);
        if (string_equals(&dependency->name, name)) return dependency;
    }
    return NULL;
}

static bool valid_package_name(const char *name) {
    if (!name || name[0] == '\0') return false;
    for (const char *p = name; *p; p++) {
        if (!isalnum((unsigned char)*p) && *p != '-' && *p != '_') return false;
    }
    return true;
}

/* Rewrite Cast.lock for the edited manifest. On failure the
 * original manifest text is restored, so a failed add or remove
 * leaves the project exactly as it was. */
static bool collect_after_edit(const char *cwd, const char *manifest_path, const char *original,
                               RegistryMode mode, const char *name, bool offline) {
    Manifest manifest;
    String path = string_create(NULL);
    if (!cast_cmd_load_manifest(cwd, &manifest, &path)) {
        string_free(&path);
        fs_write_file(manifest_path, original);
        return false;
    }
    string_free(&path);
    RegistryResolution resolution;
    Array changes;
    String err = string_create(NULL);
    bool ok = registry_collect(&manifest, cwd, offline, mode, name, &resolution, &changes, &err);
    if (!ok) {
        print_error_string(&err);
        fs_write_file(manifest_path, original);
    } else {
        cast_cmd_print_registry_changes(&changes);
    }
    string_array_free(&changes);
    registry_resolution_free(&resolution);
    string_free(&err);
    manifest_free(&manifest);
    return ok;
}

bool cmd_add(const char *spec, const char *registry_name, bool offline) {
    String name = string_create(spec);
    String requested = string_create(NULL);
    char *at = strchr(name.data, '@');
    if (at) {
        *at = '\0';
        name.len = strlen(name.data);
        string_append_str(&requested, at + 1);
        if (requested.len == 0) {
            print_error("`cast add %s` has an empty version after `@`", spec);
            string_free(&name);
            string_free(&requested);
            return false;
        }
    }
    if (!valid_package_name(name.data)) {
        print_error("invalid package name `%s`", name.data);
        string_free(&name);
        string_free(&requested);
        return false;
    }

    String cwd;
    Manifest manifest;
    String manifest_path;
    if (!cast_cmd_load_cwd_manifest(&cwd, &manifest, &manifest_path)) {
        string_free(&name);
        string_free(&requested);
        return false;
    }
    const Dependency *existing = find_dependency(&manifest, name.data);
    if (existing && existing->kind != DEP_REGISTRY) {
        print_error("dependency `%s` already exists as a %s dependency, remove it first with `cast remove %s`",
                    name.data, existing->kind == DEP_PATH ? "path" : "git", name.data);
        cast_cmd_free_cwd_manifest(&cwd, &manifest, &manifest_path);
        string_free(&name);
        string_free(&requested);
        return false;
    }
    const char *registry = registry_name;
    if (!registry && existing) registry = existing->registry.data;
    if (!registry) registry = CAST_DEFAULT_REGISTRY_NAME;

    String version = string_create(NULL);
    String err = string_create(NULL);
    bool ok = registry_lookup_version(&manifest, registry, name.data,
                                      requested.len > 0 ? requested.data : NULL, offline, &version, &err);
    if (!ok) {
        print_error_string(&err);
        string_free(&err);
        string_free(&version);
        cast_cmd_free_cwd_manifest(&cwd, &manifest, &manifest_path);
        string_free(&name);
        string_free(&requested);
        return false;
    }
    string_free(&err);
    string_free(&requested);

    String original = string_create(NULL);
    if (!fs_read_file(manifest_path.data, &original)) {
        print_error("could not read `Cast.toml` in `%s`", cwd.data);
        string_free(&original);
        string_free(&version);
        cast_cmd_free_cwd_manifest(&cwd, &manifest, &manifest_path);
        string_free(&name);
        return false;
    }
    print_status("Adding", COLOR_BOLD_GREEN, "%s v%s to dependencies", name.data, version.data);
    String edited = string_clone(&original);
    cast_manifest_text_add_dependency(&edited, name.data, version.data, registry);
    ok = fs_write_file(manifest_path.data, edited.data);
    string_free(&edited);
    if (!ok) {
        print_error("could not write `Cast.toml` in `%s`", cwd.data);
    } else {
        ok = collect_after_edit(cwd.data, manifest_path.data, original.data, REGISTRY_ADD, name.data, offline);
    }
    string_free(&original);
    string_free(&version);
    cast_cmd_free_cwd_manifest(&cwd, &manifest, &manifest_path);
    string_free(&name);
    return ok;
}

bool cmd_remove(const char *name) {
    if (!valid_package_name(name)) {
        print_error("invalid package name `%s`", name);
        return false;
    }
    String cwd;
    Manifest manifest;
    String manifest_path;
    if (!cast_cmd_load_cwd_manifest(&cwd, &manifest, &manifest_path)) return false;
    const Dependency *existing = find_dependency(&manifest, name);
    if (!existing) {
        print_error("dependency `%s` is not in Cast.toml", name);
        cast_cmd_free_cwd_manifest(&cwd, &manifest, &manifest_path);
        return false;
    }
    String label = string_create(NULL);
    if (existing->kind == DEP_REGISTRY) {
        string_append_fmt(&label, "%s v%s", name, existing->version.data);
    } else if (existing->kind == DEP_GIT) {
        string_append_fmt(&label, "%s (%s)", name, existing->git.data);
    } else {
        string_append_fmt(&label, "%s (%s)", name, existing->path.data);
    }
    String original = string_create(NULL);
    if (!fs_read_file(manifest_path.data, &original)) {
        print_error("could not read `Cast.toml` in `%s`", cwd.data);
        string_free(&original);
        string_free(&label);
        cast_cmd_free_cwd_manifest(&cwd, &manifest, &manifest_path);
        return false;
    }
    print_status("Removing", COLOR_BOLD_GREEN, "%s from dependencies", label.data);
    string_free(&label);
    String edited = string_clone(&original);
    bool removed = cast_manifest_text_remove_dependency(&edited, name);
    bool ok = removed && fs_write_file(manifest_path.data, edited.data);
    string_free(&edited);
    if (!ok) {
        print_error("could not update `Cast.toml` in `%s`", cwd.data);
    } else {
        ok = collect_after_edit(cwd.data, manifest_path.data, original.data, REGISTRY_PRUNE, NULL, false);
    }
    string_free(&original);
    cast_cmd_free_cwd_manifest(&cwd, &manifest, &manifest_path);
    return ok;
}

typedef struct {
    RegistryResolution *resolution;
    Array visited;
} TreeState;

static void print_tree_children(TreeState *state, const Manifest *manifest, const char *dir, const char *prefix);

static void print_tree_dependency(TreeState *state, const Dependency *dependency, const char *dir,
                                  const char *prefix, bool last) {
    printf("%s%s %s", prefix, last ? "└──" : "├──", dependency->name.data);
    PinnedPackage *pinned = registry_find(state->resolution, dependency->name.data);
    Manifest path_manifest;
    bool have_path_manifest = false;
    String path_dir = string_create(NULL);
    if (pinned) {
        if (pinned->version.len > 0) {
            printf(" v%s", pinned->version.data);
        } else if (pinned->tag.len > 0) {
            printf(" %s", pinned->tag.data);
        } else {
            printf(" %.7s", pinned->rev.data);
        }
    } else if (dependency->kind == DEP_PATH) {
        if (fs_path_is_absolute(dependency->path.data)) {
            string_append_str(&path_dir, dependency->path.data);
        } else {
            fs_path_join(dir, dependency->path.data, &path_dir);
        }
        String manifest_path = string_create(NULL);
        String err = string_create(NULL);
        have_path_manifest = manifest_load_from_dir(path_dir.data, &path_manifest, &manifest_path, &err);
        string_free(&manifest_path);
        string_free(&err);
        if (have_path_manifest) printf(" v%s (%s)", path_manifest.package.version.data, dependency->path.data);
    }
    bool seen = string_array_contains(&state->visited, dependency->name.data);
    if (seen) printf(" (*)");
    printf("\n");
    if (!seen) {
        string_array_push(&state->visited, dependency->name.data);
        String child_prefix = string_create(NULL);
        string_append_fmt(&child_prefix, "%s%s   ", prefix, last ? " " : "│");
        if (pinned) {
            print_tree_children(state, &pinned->manifest, pinned->checkout_dir.data, child_prefix.data);
        } else if (have_path_manifest) {
            print_tree_children(state, &path_manifest, path_dir.data, child_prefix.data);
        }
        string_free(&child_prefix);
    }
    if (have_path_manifest) manifest_free(&path_manifest);
    string_free(&path_dir);
}

static void print_tree_children(TreeState *state, const Manifest *manifest, const char *dir, const char *prefix) {
    for (size_t i = 0; i < manifest->dependencies.len; i++) {
        const Dependency *dependency = (const Dependency *)array_get(&manifest->dependencies, i);
        print_tree_dependency(state, dependency, dir, prefix, i + 1 == manifest->dependencies.len);
    }
}

bool cmd_tree(bool offline) {
    String cwd;
    Manifest manifest;
    String manifest_path;
    if (!cast_cmd_load_cwd_manifest(&cwd, &manifest, &manifest_path)) return false;
    RegistryResolution resolution;
    Array changes;
    String err = string_create(NULL);
    bool ok = registry_collect(&manifest, cwd.data, offline, REGISTRY_BUILD, NULL, &resolution, &changes, &err);
    string_array_free(&changes);
    if (!ok) {
        print_error_string(&err);
        string_free(&err);
        registry_resolution_free(&resolution);
        cast_cmd_free_cwd_manifest(&cwd, &manifest, &manifest_path);
        return false;
    }
    string_free(&err);
    printf("%s v%s (%s)\n", manifest.package.name.data, manifest.package.version.data, cwd.data);
    TreeState state;
    state.resolution = &resolution;
    state.visited = string_array_create();
    string_array_push(&state.visited, manifest.package.name.data);
    print_tree_children(&state, &manifest, cwd.data, "");
    string_array_free(&state.visited);
    registry_resolution_free(&resolution);
    cast_cmd_free_cwd_manifest(&cwd, &manifest, &manifest_path);
    return true;
}

bool cmd_search(const char *query, const char *registry_name, bool offline) {
    String cwd = string_create(NULL);
    fs_get_cwd(&cwd);
    Manifest manifest;
    String manifest_path = string_create(NULL);
    String manifest_file = string_create(NULL);
    fs_path_join(cwd.data, "Cast.toml", &manifest_file);
    bool in_project = fs_exists(manifest_file.data);
    string_free(&manifest_file);
    const Manifest *manifest_ptr = NULL;
    if (in_project) {
        if (!cast_cmd_load_manifest(cwd.data, &manifest, &manifest_path)) {
            string_free(&cwd);
            string_free(&manifest_path);
            return false;
        }
        manifest_ptr = &manifest;
    }
    Array results;
    String err = string_create(NULL);
    bool ok = registry_search(manifest_ptr, registry_name ? registry_name : CAST_DEFAULT_REGISTRY_NAME,
                              query, offline, &results, &err);
    if (!ok) {
        print_error_string(&err);
    } else if (results.len == 0) {
        print_warning("no packages matching `%s` in registry `%s`", query,
                      registry_name ? registry_name : CAST_DEFAULT_REGISTRY_NAME);
    } else {
        for (size_t i = 0; i < results.len; i++) {
            const RegistrySearchResult *result = (const RegistrySearchResult *)array_get(&results, i);
            printf("%s = \"%s\"    # %s\n", result->name.data, result->version.data, result->upstream.data);
        }
    }
    registry_search_results_free(&results);
    string_free(&err);
    if (in_project) manifest_free(&manifest);
    string_free(&cwd);
    string_free(&manifest_path);
    return ok;
}
