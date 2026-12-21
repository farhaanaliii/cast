#include "registry_internal.h"
#include "fs.h"
#include <stdlib.h>
#include <string.h>

/* Raise chosen to the highest index version above it; an empty
 * chosen takes the highest version in the index. */
static void choose_highest_version(const CastIndex *index, String *chosen) {
    String highest = cast_index_highest_version(index);
    if (chosen->len == 0 || cast_version_compare(highest.data, chosen->data) == 1) {
        string_assign(chosen, highest.data);
    }
    string_free(&highest);
}

static bool lock_matches_entry(const CastLockEntry *lock_entry, const CastIndex *index, const CastIndexEntry *entry) {
    return string_equals(&lock_entry->git, index->git.data) && string_equals(&lock_entry->tag, entry->tag.data) &&
           (entry->rev.len == 0 || string_equals(&lock_entry->rev, entry->rev.data));
}

PinnedPackage *cast_registry_resolve_registry(CastCollect *collect, const Manifest *declaring, const Dependency *dep,
                                              const CastLockEntry *lock_entry, bool selected, String *out_error) {
    const Registry *registry = manifest_find_registry(declaring, dep->registry.data);
    if (!registry) {
        string_append_fmt(out_error, "dependency `%s` uses registry `%s`, which is not declared in [registries]", dep->name.data, dep->registry.data);
        return NULL;
    }
    String source = string_create_fmt("registry+%s", dep->registry.data);

    String index_path = string_create(NULL);
    if (!cast_cache_path("index", registry->name.data, registry->url.data, &index_path, out_error)) {
        string_free(&source);
        string_free(&index_path);
        return NULL;
    }
    bool index_existed = fs_exists(index_path.data);
    String ensured_path = string_create(NULL);
    if (!cast_ensure_index(dep->name.data, registry->name.data, registry->url.data, collect->offline, &ensured_path, out_error)) {
        string_free_many(&source, &index_path, &ensured_path, NULL);
        return NULL;
    }
    string_free(&index_path);
    index_path = ensured_path;

    bool fetched = false;
    /* A dependency the lock has no entry for is being locked for
     * the first time: refresh the index like Cargo does when the
     * lock needs a new package, so the pin and recipe are current.
     * Existing pinned entries never trigger this. */
    bool lock_missing = collect->mode == REGISTRY_BUILD && collect->lock_exists && !lock_entry;
    if (((selected && collect->mode == REGISTRY_UPDATE) || (lock_missing && index_existed)) && !collect->offline) {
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
                string_free_many(&load_error, &source, &index_path, NULL);
                return NULL;
            }
            fetched = true;
        } else {
            string_append_str(out_error, load_error.data);
            string_free_many(&load_error, &source, &index_path, NULL);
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
    if (selected && collect->mode == REGISTRY_ADD) {
        string_append_str(&chosen, dep->version.data);
        if (lock_entry && !string_equals(&lock_entry->version, dep->version.data)) {
            string_append_str(&report_from, lock_entry->version.data);
        }
        lock_used = lock_version_ok && string_equals(&chosen, lock_entry->version.data);
    } else if (selected) {
        const char *baseline = lock_version_ok ? lock_entry->version.data : dep->version.data;
        string_append_str(&chosen, baseline);
        if (cast_version_parseable(baseline)) {
            choose_highest_version(&index, &chosen);
        }
        if (any_version && !lock_version_ok) {
            string_clear(&chosen);
            choose_highest_version(&index, &chosen);
        }
        if (!string_equals(&chosen, baseline)) string_append_str(&report_from, baseline);
        lock_used = lock_version_ok && string_equals(&chosen, lock_entry->version.data);
    } else if (lock_entry && collect->mode == REGISTRY_BUILD) {
        if (!lock_version_ok) {
            cast_registry_lock_mismatch_fmt(out_error, dep->name.data, "lock has %s %s, manifest asks for version %s from registry `%s`",
                                            lock_entry->source.data, lock_entry->version.data, dep->version.data, dep->registry.data);
            string_free_many(&chosen, &report_from, &source, &index_path, NULL);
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
        choose_highest_version(&index, &chosen);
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
            cast_registry_lock_mismatch_fmt(out_error, dep->name.data, "locked version %s is not in registry `%s`", chosen.data, dep->registry.data);
        } else {
            string_append_fmt(out_error, "dependency `%s` version %s is not in registry `%s` index at `%s`",
                              dep->name.data, chosen.data, dep->registry.data, index_path.data);
        }
        string_free_many(&chosen, &report_from, &source, &index_path, NULL);
        cast_index_free(&index);
        return NULL;
    }
    /* Same source, version, and tag with a changed index rev is a
     * lock sync, not a mismatch: the index is the source of truth
     * for that version, the way a recipe-hash change already syncs.
     * registry_collect rewrites the lock and prints Locking. A
     * changed git URL or tag still fails plainly. */
    if (lock_used && !selected &&
        (!string_equals(&lock_entry->git, index.git.data) || !string_equals(&lock_entry->tag, entry->tag.data))) {
        cast_registry_lock_mismatch_fmt(out_error, dep->name.data, "lock pins %s tag %s rev %s, index pins %s tag %s rev %s",
                                        lock_entry->git.data, lock_entry->tag.len > 0 ? lock_entry->tag.data : "none", lock_entry->rev.data,
                                        index.git.data, entry->tag.len > 0 ? entry->tag.data : "none",
                                        entry->rev.len > 0 ? entry->rev.data : "none");
        string_free_many(&chosen, &report_from, &source, &index_path, NULL);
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
    /* No upfront bare fetch on update/add when the index pins the
     * rev: resolve below fetches only on a local miss. Fetching
     * every upstream repo made update network bound per
     * dependency, Cargo fetches the index only. Tag-only entries
     * pin no rev, so update and first-time locking must fetch to
     * see the tag as it stands now. */
    if (bare_ok && (selected || lock_missing) && !collect->offline && rev.len == 0) {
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
        /* Warm build: the index pins the rev and the lock already
         * matched it above, so spawning git to re-resolve the tag
         * on every run proves nothing new. Update still resolves,
         * so a moved tag is caught there. Checkout from the bare
         * cache at the pinned rev fails plainly if it is absent. */
        bool resolved_ok;
        if (rev.len > 0 && (tag.len == 0 || (lock_entry && string_equals(&lock_entry->rev, rev.data)))) {
            /* Unchanged rev or rev-only entry: no git resolve
             * spawn per dependency on update. A changed tag+rev
             * entry still resolves below so tag/rev disagreement
             * fails plainly. Checkout fetches the one rev depth-1. */
            string_append_str(&resolved, rev.data);
            resolved_ok = true;
        } else {
            resolved_ok = cast_resolve_rev_with_fetch(dep->name.data, bare_path.data, git_url.data, spec.data,
                                                      collect->offline, &resolved, &fetch_error);
        }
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
        } else {
            pkg = cast_registry_finish_pinned(declaring, dep, source.data, chosen.data, git_url.data, tag.data, resolved.data,
                                              bare_path.data, &index_recipe, report_from.data, collect->offline, out_error);
        }
        string_free(&resolved);
        string_free(&fetch_error);
    }
    string_free(&bare_path);
    recipe_free(&index_recipe);
    string_free_many(&git_url, &tag, &rev, &chosen, &report_from, &source, NULL);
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
    string_free_many(&lock_prefix, &lock_version, &dep_prefix, &dep_version, NULL);
    return ok;
}

PinnedPackage *cast_registry_resolve_git(CastCollect *collect, const Dependency *dep,
                                         const CastLockEntry *lock_entry, bool selected, String *out_error) {
    String bare_path = string_create(NULL);
    String target_tag = string_create(NULL);
    String target_spec = string_create(NULL);
    String expected_rev = string_create(NULL);
    String report_from = string_create(NULL);
    PinnedPackage *pkg = NULL;
    bool lock_used = false;
    bool lock_missing = collect->mode == REGISTRY_BUILD && collect->lock_exists && !lock_entry;
    String bare_probe = string_create(NULL);
    String probe_error = string_create(NULL);
    bool bare_existed = cast_cache_path("git", dep->name.data, dep->git.data, &bare_probe, &probe_error) && fs_exists(bare_probe.data);
    string_free(&bare_probe);
    string_free(&probe_error);
    if (!cast_ensure_bare(dep->name.data, dep->git.data, collect->offline, &bare_path, out_error)) goto done;
    /* First-time locking of a tag dependency fetches, so the pin
     * is the tag as it stands now, not a stale cached tag. */
    if (lock_missing && bare_existed && dep->tag.len > 0 && !collect->offline) {
        if (!cast_fetch_bare(dep->name.data, bare_path.data, dep->git.data, out_error)) goto done;
    }

    if (dep->rev.len > 0) {
        string_append_str(&target_spec, dep->rev.data);
        bool lock_ok = lock_entry && string_equals(&lock_entry->source, "git") &&
                       string_equals(&lock_entry->git, dep->git.data) && lock_entry->tag.len == 0 &&
                       strncmp(lock_entry->rev.data, dep->rev.data, dep->rev.len) == 0;
        if (lock_entry && collect->mode == REGISTRY_BUILD && !lock_ok) {
            cast_registry_lock_mismatch_fmt(out_error, dep->name.data, "lock pins %s rev %s, manifest asks for git `%s` rev %s",
                                            lock_entry->git.data, lock_entry->rev.data, dep->git.data, dep->rev.data);
            goto done;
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
                        string_free_many(&fetch_error, &baseline_prefix, &baseline_version, NULL);
                        goto done;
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
                            string_assign(&target_tag, tag);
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
                cast_registry_lock_mismatch_fmt(out_error, dep->name.data, "lock pins %s tag %s, manifest asks for git `%s` tag %s",
                                                lock_entry->git.data, lock_entry->tag.data, dep->git.data, dep->tag.data);
                goto done;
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
    bool resolved_ok;
    if (lock_used && !selected && expected_rev.len > 0) {
        string_append_str(&resolved, expected_rev.data);
        resolved_ok = true;
    } else {
        resolved_ok = cast_resolve_rev_with_fetch(dep->name.data, bare_path.data, dep->git.data, target_spec.data,
                                                  collect->offline, &resolved, &fetch_error);
    }
    if (!resolved_ok) {
        if (dep->tag.len > 0) {
            string_append_fmt(out_error, "dependency `%s`: tag `%s` not found in `%s`", dep->name.data, target_tag.data, dep->git.data);
        } else {
            string_append_fmt(out_error, "dependency `%s`: rev `%s` not found in `%s`", dep->name.data, dep->rev.data, dep->git.data);
        }
        if (fetch_error.len > 0) string_append_fmt(out_error, " (%s)", fetch_error.data);
    } else if (expected_rev.len > 0 && !string_equals(&resolved, expected_rev.data)) {
        cast_registry_lock_mismatch_fmt(out_error, dep->name.data, "lock pins rev %s, but `%s` now resolves to rev %s", expected_rev.data,
                                        target_tag.len > 0 ? target_tag.data : dep->rev.data, resolved.data);
    } else {
        pkg = cast_registry_finish_pinned(NULL, dep, "git", "", dep->git.data, target_tag.data, resolved.data,
                                          bare_path.data, NULL, report_from.data, collect->offline, out_error);
    }
    string_free(&resolved);
    string_free(&fetch_error);
done:
    string_free_many(&bare_path, &target_tag, &target_spec, &expected_rev, &report_from, NULL);
    return pkg;
}
