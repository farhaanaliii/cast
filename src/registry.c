#include "registry.h"
#include "registry_internal.h"
#include "manifest_internal.h"
#include "colors.h"
#include "fs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int compare_packages(const void *a, const void *b) {
    const PinnedPackage *pa = *(PinnedPackage *const *)a;
    const PinnedPackage *pb = *(PinnedPackage *const *)b;
    return strcmp(pa->name.data, pb->name.data);
}

static void pinned_free(PinnedPackage *pkg) {
    string_free_many(&pkg->name, &pkg->source, &pkg->version, &pkg->git, &pkg->tag, &pkg->rev, &pkg->recipe_hash, &pkg->checkout_dir, &pkg->identity, &pkg->report_from, NULL);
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

typedef struct {
    String name;
    String identity;
    String desc;
} SeenDependency;

static bool collect_manifest(const Manifest *manifest, const char *dir, CastCollect *collect, String *out_error);

static bool in_stack(const CastCollect *collect, const char *name) {
    return string_array_contains(&collect->stack_names, name);
}

static bool cycle_error(CastCollect *collect, const char *name, String *out_error) {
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
static int seen_check(CastCollect *collect, const char *name, const char *identity, const char *desc, String *out_error) {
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

static PinnedPackage *resolve_pinned(CastCollect *collect, const Manifest *declaring, const Dependency *dep, String *out_error) {
    const CastLockEntry *lock_entry = cast_lock_find(&collect->lock_entries, dep->name.data);
    /* A manifest dependency with no lock entry is new, not a
     * mismatch: resolve and pin it below, leaving every existing
     * pinned entry verified and untouched, the way Cargo syncs
     * Cargo.lock on build after a manual manifest edit. */
    bool selected = (collect->mode == REGISTRY_UPDATE || collect->mode == REGISTRY_ADD) &&
                    (!collect->update_name || strcmp(collect->update_name, dep->name.data) == 0);
    if (dep->kind == DEP_REGISTRY) {
        return cast_registry_resolve_registry(collect, declaring, dep, lock_entry, selected, out_error);
    }
    return cast_registry_resolve_git(collect, dep, lock_entry, selected, out_error);
}

static bool collect_path_dependency(CastCollect *collect, const Dependency *dep, const char *dir, String *out_error) {
    String dep_dir = string_create(NULL);
    if (fs_path_is_absolute(dep->path.data)) {
        string_append_str(&dep_dir, dep->path.data);
    } else {
        string_replace(&dep_dir, fs_path_join(dir, dep->path.data));
    }
    String canonical = string_create(NULL);
    if (!fs_canonical_path(dep_dir.data, &canonical)) {
        string_append_fmt(out_error, "dependency `%s` path `%s` does not exist", dep->name.data, dep_dir.data);
        string_free(&dep_dir);
        string_free(&canonical);
        return false;
    }
    string_free(&dep_dir);
    String identity = string_create_fmt("path|%s", canonical.data);
    String desc = string_create_fmt("path `%s`", canonical.data);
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
        string_free_many(&manifest_path, &load_error, &canonical, NULL);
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
    if (!cast_is_library_target(dep_manifest.package.target_type.data)) {
        string_append_fmt(out_error, "dependency `%s` has target_type `%s`, expected a library target (staticlib or dylib)",
                          dep->name.data, dep_manifest.package.target_type.data);
        manifest_free(&dep_manifest);
        string_free(&canonical);
        return false;
    }
    string_array_push(&collect->stack_names, dep->name.data);
    bool ok = collect_manifest(&dep_manifest, canonical.data, collect, out_error);
    string_array_pop(&collect->stack_names);
    manifest_free(&dep_manifest);
    string_free(&canonical);
    return ok;
}

static bool collect_manifest(const Manifest *manifest, const char *dir, CastCollect *collect, String *out_error) {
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
        string_array_pop(&collect->stack_names);
        if (!ok) return false;
    }
    return true;
}

static void print_locking(size_t count) {
    print_status("Locking", COLOR_BOLD_CYAN, "%zu package%s to highest compatible versions",
                 count, count == 1 ? "" : "s");
}

static bool remove_lockfile(const char *root_dir, String *out_error) {
    String path = fs_path_join(root_dir, "Cast.lock");
    bool ok = remove(path.data) == 0;
    if (!ok) string_append_fmt(out_error, "could not remove stale lockfile `%s`", path.data);
    string_free(&path);
    return ok;
}

static bool registry_collect_locked(const Manifest *root, const char *root_dir, bool offline, RegistryMode mode,
                                    const char *update_name, RegistryResolution *out_resolution,
                                    Array *out_changes, String *out_error) {
    out_resolution->packages = array_create(4);
    *out_changes = string_array_create();

    CastCollect collect;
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

    String root_identity = string_create_fmt("root|%s", root_dir);
    seen_check(&collect, root->package.name.data, root_identity.data, "the root package", out_error);
    string_free(&root_identity);
    string_array_push(&collect.stack_names, root->package.name.data);

    bool ok = collect_manifest(root, root_dir, &collect, out_error);

    if (ok && (mode == REGISTRY_UPDATE || mode == REGISTRY_ADD) && update_name && !collect.update_found) {
        string_append_fmt(out_error, "dependency `%s` not found in the dependency graph", update_name);
        ok = false;
    }
    if (ok && mode == REGISTRY_BUILD) {
        /* Sync the lock to the manifest like Cargo: pin packages
         * the lock has no entry for, drop entries no longer in
         * the graph, and accept a same-version index rev or
         * recipe-hash change verified during resolution.
         * Existing version pins never move. A lock that
         * already matches is not rewritten. */
        size_t added = 0;
        size_t changed = 0;
        size_t stale = 0;
        for (size_t i = 0; i < out_resolution->packages.len; i++) {
            const PinnedPackage *pkg = (const PinnedPackage *)array_get(&out_resolution->packages, i);
            const CastLockEntry *entry = cast_lock_find(&collect.lock_entries, pkg->name.data);
            if (!entry) {
                added++;
            } else if (!string_equals(&entry->source, pkg->source.data) || !string_equals(&entry->git, pkg->git.data) ||
                       !string_equals(&entry->version, pkg->version.data) || !string_equals(&entry->tag, pkg->tag.data) ||
                       !string_equals(&entry->rev, pkg->rev.data) || !string_equals(&entry->recipe_hash, pkg->recipe_hash.data)) {
                changed++;
            }
        }
        for (size_t i = 0; i < collect.lock_entries.len; i++) {
            const CastLockEntry *entry = (const CastLockEntry *)array_get(&collect.lock_entries, i);
            if (!registry_find(out_resolution, entry->name.data)) stale++;
        }
        if (added > 0 || changed > 0 || stale > 0) {
            if (added + changed > 0) print_locking(added + changed);
            if (out_resolution->packages.len > 0) {
                ok = cast_lock_write(root_dir, &out_resolution->packages, out_error);
            } else if (collect.lock_exists) {
                ok = remove_lockfile(root_dir, out_error);
            }
        }
    }
    if (ok && mode != REGISTRY_BUILD) {
        if (out_resolution->packages.len > 1) {
            qsort(out_resolution->packages.items, out_resolution->packages.len, sizeof(void *), compare_packages);
        }
        for (size_t i = 0; i < out_resolution->packages.len; i++) {
            const PinnedPackage *pkg = (const PinnedPackage *)array_get(&out_resolution->packages, i);
            String display = cast_registry_package_display(pkg->version.data, pkg->tag.data, pkg->rev.data);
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
                String old_display = cast_registry_package_display(old->version.data, old->tag.data, old->rev.data);
                string_append_str(&from, old_display.data);
                string_free(&old_display);
            }
            if (changed && !string_equals(&from, display.data)) {
                string_array_push_fmt(out_changes, "Updating %s %s -> %s", pkg->name.data, from.data, display.data);
            } else if (changed && old && !string_equals(&old->rev, pkg->rev.data)) {
                string_array_push_fmt(out_changes, "Updating %s %s (rev %.7s -> %.7s)", pkg->name.data, display.data, old->rev.data, pkg->rev.data);
            } else if (changed && old && !string_equals(&old->recipe_hash, pkg->recipe_hash.data)) {
                string_array_push_fmt(out_changes, "Updating %s %s (recipe changed)", pkg->name.data, display.data);
            } else if (changed) {
                string_array_push_fmt(out_changes, "Updating %s %s (lock changed)", pkg->name.data, display.data);
            }
            string_free(&from);
            string_free(&display);
        }
        for (size_t i = 0; i < collect.lock_entries.len; i++) {
            const CastLockEntry *old = (const CastLockEntry *)array_get(&collect.lock_entries, i);
            if (!registry_find(out_resolution, old->name.data)) {
                String display = cast_registry_package_display(old->version.data, old->tag.data, old->rev.data);
                string_array_push_fmt(out_changes, "Removing %s %s", old->name.data, display.data);
                string_free(&display);
            }
        }
        if (out_resolution->packages.len > 0) {
            ok = cast_lock_write(root_dir, &out_resolution->packages, out_error);
        } else if (collect.lock_exists) {
            ok = remove_lockfile(root_dir, out_error);
        }
    }

    string_array_free(&collect.stack_names);
    for (size_t i = 0; i < collect.seen.len; i++) {
        SeenDependency *seen = (SeenDependency *)array_get(&collect.seen, i);
        string_free_many(&seen->name, &seen->identity, &seen->desc, NULL);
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
    FsLock lock;
    if (!cast_cache_lock_acquire(&lock, out_error)) {
        out_resolution->packages = array_create(0);
        *out_changes = string_array_create();
        return false;
    }
    bool ok = registry_collect_locked(root, root_dir, offline, mode, update_name, out_resolution, out_changes, out_error);
    fs_lock_release(&lock);
    return ok;
}
