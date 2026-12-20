#include "registry_internal.h"
#include "fs.h"
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

/* Resolve a registry name to its index URL. The builtin cast
 * registry needs no manifest entry; a declared registry of the same
 * name overrides it, which is also how tests point the default
 * registry at a local index. */
static bool registry_url(const Manifest *manifest, const char *registry_name, String *out_url, String *out_error) {
    string_clear(out_url);
    if (manifest) {
        const Registry *registry = manifest_find_registry(manifest, registry_name);
        if (registry) {
            string_append_str(out_url, registry->url.data);
            return true;
        }
    } else if (strcmp(registry_name, CAST_DEFAULT_REGISTRY_NAME) == 0) {
        string_append_str(out_url, CAST_DEFAULT_REGISTRY_URL);
        return true;
    }
    string_append_fmt(out_error, "registry `%s` is not declared in [registries]", registry_name);
    return false;
}

/* Fetch or reuse one registry index under the cache lock. The
 * caller holds no lock; index_path is set on success. */
static bool ensure_registry_index(const Manifest *manifest, const char *registry_name, const char *package,
                                  bool offline, String *out_index_path, String *out_error) {
    String url = string_create(NULL);
    if (!registry_url(manifest, registry_name, &url, out_error)) {
        string_free(&url);
        return false;
    }
    FsLock lock;
    if (!cast_cache_lock_acquire(&lock, out_error)) {
        string_free(&url);
        return false;
    }
    bool ok = cast_ensure_index(package, registry_name, url.data, offline, out_index_path, out_error);
    if (ok && !offline) {
        ok = cast_fetch_index(package, registry_name, out_index_path->data, url.data, out_error);
    }
    fs_lock_release(&lock);
    string_free(&url);
    return ok;
}

bool registry_lookup_version(const Manifest *manifest, const char *registry_name, const char *package,
                             const char *requested_version, bool offline, String *out_version, String *out_error) {
    string_clear(out_version);
    String index_path = string_create(NULL);
    if (!ensure_registry_index(manifest, registry_name, package, offline, &index_path, out_error)) {
        string_free(&index_path);
        return false;
    }
    CastIndex index;
    bool ok = cast_index_load(index_path.data, package, &index, out_error);
    string_free(&index_path);
    if (!ok) return false;
    if (requested_version) {
        if (cast_index_find(&index, requested_version)) {
            string_append_str(out_version, requested_version);
        } else {
            string_append_fmt(out_error, "dependency `%s` version %s is not in registry `%s`", package, requested_version, registry_name);
            ok = false;
        }
    } else if (!cast_index_highest_version(&index, out_version)) {
        string_append_fmt(out_error, "dependency `%s` has no versions in registry `%s`", package, registry_name);
        ok = false;
    }
    cast_index_free(&index);
    return ok;
}

static bool contains_case_insensitive(const char *text, const char *query) {
    size_t query_len = strlen(query);
    if (query_len == 0) return true;
    for (const char *p = text; *p; p++) {
        size_t i = 0;
        while (i < query_len && p[i] && tolower((unsigned char)p[i]) == tolower((unsigned char)query[i])) i++;
        if (i == query_len) return true;
    }
    return false;
}

static int compare_search_results(const void *a, const void *b) {
    const RegistrySearchResult *ra = *(RegistrySearchResult *const *)a;
    const RegistrySearchResult *rb = *(RegistrySearchResult *const *)b;
    return strcmp(ra->name.data, rb->name.data);
}

void registry_search_results_free(Array *results) {
    for (size_t i = 0; i < results->len; i++) {
        RegistrySearchResult *result = (RegistrySearchResult *)array_get(results, i);
        string_free(&result->name);
        string_free(&result->version);
        string_free(&result->upstream);
        free(result);
    }
    array_free(results);
}

bool registry_search(const Manifest *manifest, const char *registry_name, const char *query,
                     bool offline, Array *out_results, String *out_error) {
    *out_results = array_create(8);
    String index_path = string_create(NULL);
    if (!ensure_registry_index(manifest, registry_name, query, offline, &index_path, out_error)) {
        string_free(&index_path);
        return false;
    }
    String index_dir = string_create(NULL);
    fs_path_join(index_path.data, "index", &index_dir);
    string_free(&index_path);
    const char *exts[] = { "toml" };
    Array files = fs_walk_dir(index_dir.data, exts, 1);
    string_free(&index_dir);
    bool ok = true;
    for (size_t i = 0; ok && i < files.len; i++) {
        const char *path = (const char *)array_get(&files, i);
        String name = string_create(NULL);
        fs_path_file_stem(path, &name);
        if (!contains_case_insensitive(name.data, query)) {
            string_free(&name);
            continue;
        }
        String parent = string_create(NULL);
        fs_path_parent(path, &parent);
        String root = string_create(NULL);
        fs_path_parent(parent.data, &root);
        CastIndex index;
        ok = cast_index_load(root.data, name.data, &index, out_error);
        string_free(&parent);
        string_free(&root);
        if (!ok) {
            string_free(&name);
            break;
        }
        RegistrySearchResult *result = malloc(sizeof(RegistrySearchResult));
        result->name = name;
        result->version = string_create(NULL);
        cast_index_highest_version(&index, &result->version);
        result->upstream = string_clone(&index.upstream);
        cast_index_free(&index);
        array_push(out_results, result);
    }
    string_array_free(&files);
    if (!ok) {
        registry_search_results_free(out_results);
        *out_results = array_create(0);
        return false;
    }
    if (out_results->len > 1) {
        qsort(out_results->items, out_results->len, sizeof(void *), compare_search_results);
    }
    return true;
}
