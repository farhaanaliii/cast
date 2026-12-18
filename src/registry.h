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
    REGISTRY_UPDATE
} RegistryMode;

/* Walk the whole dependency graph from the root manifest, fetching
 * git and registry dependencies into the cache, and pin them.
 *
 * Build mode uses Cast.lock when present and verifies exact rev and
 * recipe hash against it; a first build with git or registry
 * dependencies writes the lock. Update mode moves movable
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
const PinnedPackage *registry_find(const RegistryResolution *resolution, const char *name);

#endif
