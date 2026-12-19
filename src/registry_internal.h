#ifndef CAST_REGISTRY_INTERNAL_H
#define CAST_REGISTRY_INTERNAL_H

#include "registry.h"

/* Shared between registry.c (graph collection) and the version,
 * git cache, index, and lockfile modules split out of it. */

String cast_hash_hex(const char *text);

int cast_version_compare(const char *a, const char *b);
bool cast_version_parseable(const char *text);
bool cast_tag_version_parts(const char *tag, String *out_prefix, String *out_version);

bool cast_cache_path(const char *kind, const char *name, const char *url, String *out_path, String *out_error);
bool cast_cache_home(String *out_home, String *out_error);
bool cast_ensure_bare(const char *dep_name, const char *url, bool offline, String *out_path, String *out_error);
bool cast_fetch_bare(const char *dep_name, const char *bare_path, const char *url, String *out_error);
bool cast_resolve_rev_with_fetch(const char *dep_name, const char *bare_path, const char *url, const char *spec,
                                 bool offline, String *out_rev, String *out_fetch_error);
bool cast_list_tags(const char *bare_path, Array *out_tags);
bool cast_ensure_checkout(const char *dep_name, const char *display_version, const char *bare_path, const char *rev, String *out_path, String *out_error);
bool cast_ensure_index(const char *dep_name, const char *registry_name, const char *url, bool offline, String *out_path, String *out_error);
bool cast_fetch_index(const char *dep_name, const char *registry_name, const char *index_path, const char *url, String *out_error);

typedef struct {
    String version;
    String tag;
    String rev;
    int line;
    Recipe recipe;
} CastIndexEntry;

typedef struct {
    String name;
    String upstream;
    String git;
    Array entries;
} CastIndex;

void cast_index_free(CastIndex *index);
bool cast_index_load(const char *index_dir, const char *dep_name, CastIndex *out_index, String *out_error);
const CastIndexEntry *cast_index_find(const CastIndex *index, const char *version);

typedef struct {
    String name;
    String source;
    String version;
    String git;
    String tag;
    String rev;
    String recipe_hash;
} CastLockEntry;

void cast_lock_entry_free(CastLockEntry *entry);
bool cast_lock_load(const char *root_dir, Array *out_entries, bool *out_exists, String *out_error);
const CastLockEntry *cast_lock_find(const Array *entries, const char *name);
bool cast_lock_write(const char *root_dir, Array *packages, String *out_error);

#endif
