#ifndef CAST_REGISTRY_INTERNAL_H
#define CAST_REGISTRY_INTERNAL_H

#include "process.h"
#include "fs.h"
#include "registry.h"

/* Shared between registry.c (graph collection), the package and
 * resolution modules split out of it, and the version, git cache,
 * index, and lockfile modules. */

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
} CastCollect;

String cast_hash_hex(const char *text);
bool cast_run_git(const Array *args, ProcessResult *out_result, String *out_error);

int cast_version_compare(const char *a, const char *b);
bool cast_version_parseable(const char *text);
bool cast_tag_version_parts(const char *tag, String *out_prefix, String *out_version);

bool cast_cache_path(const char *kind, const char *name, const char *url, String *out_path, String *out_error);
bool cast_cache_home(String *out_home, String *out_error);
bool cast_cache_lock_acquire(FsLock *out_lock, String *out_error);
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
/* Highest version in the index, empty when it has no entries. */
String cast_index_highest_version(const CastIndex *index);

typedef struct {
    String name;
    String source;
    String version;
    String git;
    String tag;
    String rev;
    String recipe_hash;
} CastLockEntry;

void cast_registry_lock_mismatch(String *out_error, const char *dep_name, const char *detail);
void cast_registry_lock_mismatch_fmt(String *out_error, const char *dep_name, const char *fmt, ...)
    __attribute__((format(CAST_PRINTF_ARCHETYPE, 3, 4)));
String cast_registry_package_display(const char *version, const char *tag, const char *rev);
PinnedPackage *cast_registry_finish_pinned(CastCollect *collect, const Manifest *declaring, const Dependency *dep,
                                           const char *source, const char *version, const char *git_url,
                                           const char *tag, const char *rev, const char *bare_path,
                                           const Recipe *index_recipe, bool lock_used,
                                           const CastLockEntry *lock_entry, const char *report_from,
                                           String *out_error);
PinnedPackage *cast_registry_resolve_registry(CastCollect *collect, const Manifest *declaring, const Dependency *dep,
                                              const CastLockEntry *lock_entry, bool selected, String *out_error);
PinnedPackage *cast_registry_resolve_git(CastCollect *collect, const Dependency *dep,
                                         const CastLockEntry *lock_entry, bool selected, String *out_error);

void cast_lock_entry_free(CastLockEntry *entry);
bool cast_lock_load(const char *root_dir, Array *out_entries, bool *out_exists, String *out_error);
const CastLockEntry *cast_lock_find(const Array *entries, const char *name);
bool cast_lock_write(const char *root_dir, Array *packages, String *out_error);

#endif
