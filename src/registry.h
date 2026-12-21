#ifndef CAST_REGISTRY_H
#define CAST_REGISTRY_H

#include "manifest.h"
#include "str.h"
#include "array.h"
#include <stdbool.h>

/* One git or registry dependency pinned to an exact revision, with the
 * checkout tree and the manifest it builds through: a synthesized
 * manifest from the winning recipe, or its native Cast.toml. */
typedef struct {
    String name;
    String source;
    String version;
    String git;
    String tag;
    String rev;
    String recipe_hash;
    String checkout_dir;
    String identity;
    String report_from;
    Manifest manifest;
} PinnedPackage;

typedef struct {
    Array packages;
} RegistryResolution;

typedef enum {
    REGISTRY_BUILD,
    REGISTRY_UPDATE,
    /* Add one dependency at its exact manifest version and rewrite
     * the lock without moving anything else. */
    REGISTRY_ADD,
    /* Rewrite the lock for the current manifest without moving
     * anything, dropping entries no longer depended on. */
    REGISTRY_PRUNE
} RegistryMode;

typedef struct {
    String name;
    String version;
    String upstream;
} RegistrySearchResult;

/* Walk the whole dependency graph from the root manifest, fetching
 * git and registry dependencies into the cache, and pin them.
 *
 * Build mode uses Cast.lock when present and verifies source,
 * version, and tag against it; dependencies the lock has no
 * entry for are resolved and pinned, a same-version index rev
 * or recipe-hash change syncs the lock, entries no longer in
 * the graph are dropped, and existing version pins never move. Update mode moves movable
 * dependencies to their newest allowed version or tag, rewrites the
 * lock, and fills out_changes with one "Updating name old -> new"
 * line per changed package. update_name limits update to one
 * dependency, or is NULL for all.
 *
 * Offline forbids clone, fetch, and index pull; missing cache entries
 * fail plain naming the dependency and the cache path. */
bool registry_collect(const Manifest *root, const char *root_dir, bool offline, RegistryMode mode,
                      const char *update_name, RegistryResolution *out_resolution,
                      Array *out_changes, String *out_error);
void registry_resolution_free(RegistryResolution *resolution);
PinnedPackage *registry_find(RegistryResolution *resolution, const char *name);
/* Fetch (unless offline) a registry index and resolve a package to
 * the requested version, or its newest version when requested is
 * NULL. manifest may be NULL only for the builtin cast registry. */
bool registry_lookup_version(const Manifest *manifest, const char *registry_name, const char *package,
                             const char *requested_version, bool offline, String *out_version, String *out_error);
/* Case-insensitive substring search over package names in a
 * registry index. Results are RegistrySearchResult, sorted by name. */
bool registry_search(const Manifest *manifest, const char *registry_name, const char *query,
                     bool offline, Array *out_results, String *out_error);
void registry_search_results_free(Array *results);

#endif
