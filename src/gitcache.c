#include "registry_internal.h"
#include "colors.h"
#include "fs.h"
#include "process.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdint.h>

static bool downloading_printed = false;
/* One fetch per cache path per process: update selected every
 * dependency and refetched the same index once per dependency. */
static Array fetched_paths = { .items = NULL, .len = 0, .cap = 0 };
static bool fetch_once(const char *path) {
    if (string_array_contains(&fetched_paths, path)) return false;
    if (fetched_paths.cap == 0) fetched_paths = string_array_create();
    string_array_push(&fetched_paths, path);
    return true;
}

static void print_downloading_once(void) {
    if (downloading_printed) return;
    downloading_printed = true;
    print_status("Downloading", COLOR_BOLD_CYAN, "packages ...");
}

static uint64_t fnv_hash(const char *text) {
    uint64_t hash = 1469598103934665603ULL;
    const unsigned char *p = (const unsigned char *)text;
    while (*p) {
        hash ^= (uint64_t)*p++;
        hash *= 1099511628211ULL;
    }
    return hash;
}

String cast_hash_hex(const char *text) {
    return string_create_fmt("%016llx", (unsigned long long)fnv_hash(text));
}

bool cast_cache_home(String *out_home, String *out_error) {
    string_clear(out_home);
    const char *cast_home_env = getenv("CAST_HOME");
    if (cast_home_env) {
        if (cast_home_env[0] == 0) {
            string_append_str(out_error, "CAST_HOME is set but empty, set it to the Cast home directory or unset it");
            return false;
        }
        string_append_str(out_home, cast_home_env);
        return true;
    }
    const char *home = getenv("HOME");
    if (!home || home[0] == 0) home = getenv("USERPROFILE");
    if (!home || home[0] == 0) {
        string_append_str(out_error, "cannot find the Cast cache: set CAST_HOME or HOME");
        return false;
    }
    string_replace(out_home, fs_path_join(home, ".cast"));
    return true;
}

bool cast_cache_lock_acquire(FsLock *out_lock, String *out_error) {
    String home = string_create(NULL);
    if (!cast_cache_home(&home, out_error)) {
        string_free(&home);
        return false;
    }
    String lock_path = fs_path_join(home.data, "cache.lock");
    string_free(&home);
    bool ok = fs_lock_acquire(lock_path.data, out_lock, out_error);
    string_free(&lock_path);
    return ok;
}

bool cast_cache_path(const char *kind, const char *name, const char *url, String *out_path, String *out_error) {
    String home = string_create(NULL);
    if (!cast_cache_home(&home, out_error)) {
        string_free(&home);
        return false;
    }
    String cache = fs_path_join(home.data, "cache");
    String kind_dir = fs_path_join(cache.data, kind);
    String hash = cast_hash_hex(url);
    String leaf = string_create_fmt("%s-%s", name, hash.data);
    string_replace(out_path, fs_path_join(kind_dir.data, leaf.data));
    string_free_many(&home, &cache, &kind_dir, &hash, &leaf, NULL);
    return true;
}

static String scrub_credentials(const char *text) {
    String out = string_create(NULL);
    const char *p = text;
    while (*p) {
        const char *scheme = strstr(p, "://");
        if (!scheme) {
            string_append_str(&out, p);
            break;
        }
        const char *authority = scheme + 3;
        const char *slash = strchr(authority, '/');
        const char *at = strchr(authority, '@');
        bool has_password = false;
        if (at && (!slash || at < slash)) {
            for (const char *q = authority; q < at; q++) {
                if (*q == ':') has_password = true;
            }
        }
        if (!has_password) {
            for (const char *q = p; q < authority; q++) string_append_char(&out, *q);
            p = authority;
            continue;
        }
        for (const char *q = p; q < authority; q++) string_append_char(&out, *q);
        string_append_str(&out, "***");
        p = at;
    }
    return out;
}

static void set_git_env(void) {
#ifdef _WIN32
    _putenv_s("GIT_TERMINAL_PROMPT", "0");
#else
    setenv("GIT_TERMINAL_PROMPT", "0", 1);
#endif
}

bool cast_run_git(const Array *args, ProcessResult *out_result, String *out_error) {
    /* PATH lookup once per process: fs_which stats every PATH entry,
     * and a warm resolve runs git many times on Windows where each
     * stat is slow. */
    static String git_path = { .data = NULL, .len = 0, .cap = 0 };
    if (!git_path.data && !fs_which("git", &git_path)) {
        string_append_str(out_error, "git not found on PATH, Cast fetches git and registry dependencies with system git");
        return false;
    }
    set_git_env();
    *out_result = process_run(git_path.data, args);
    return true;
}

static void git_failure(String *out_error, const char *dep_name, const char *action, const char *target, const ProcessResult *result) {
    String detail = scrub_credentials(result->stderr_buf.data);
    string_trim(&detail);
    if (detail.len > 600) {
        detail.data[600] = 0;
        detail.len = 600;
    }
    string_append_fmt(out_error, "dependency `%s`: git %s failed for `%s`", dep_name, action, target);
    if (detail.len > 0) string_append_fmt(out_error, ": %s", detail.data);
    string_free(&detail);
}

/* Run git with args (freed here); on failure report through
 * git_failure and remove remove_path when given. */
static bool run_git_checked(Array *args, const char *dep_name, const char *action, const char *target,
                            const char *remove_path, String *out_error) {
    ProcessResult result;
    bool ran = cast_run_git(args, &result, out_error);
    string_array_free(args);
    if (!ran) return false;
    bool ok = result.exit_code == 0;
    if (!ok) {
        git_failure(out_error, dep_name, action, target, &result);
        if (remove_path) fs_remove_all(remove_path);
    }
    process_result_free(&result);
    return ok;
}

/* Filesystem shape check, no git spawn. This runs per dependency
 * per build; spawning git just to ask "is this a repo" cost more
 * than the rest of a warm resolve on Windows. A worktree has a
 * .git directory (or file, for linked worktrees) with HEAD inside;
 * a bare repo has HEAD, objects, and refs at its root. */
static bool git_is_repo(const char *path) {
    String git_dir = fs_path_join(path, ".git");
    bool worktree = fs_is_dir(git_dir.data) || fs_is_file(git_dir.data);
    string_free(&git_dir);
    if (worktree) return true;
    String head = fs_path_join(path, "HEAD");
    String objects = fs_path_join(path, "objects");
    String refs = fs_path_join(path, "refs");
    bool bare = fs_is_file(head.data) && fs_is_dir(objects.data) && fs_is_dir(refs.data);
    string_free_many(&head, &objects, &refs, NULL);
    return bare;
}

/* A checkout is complete when Cast finished checking it out at
 * this rev: marker file Cast writes after a successful checkout,
 * plus .git/HEAD still naming the rev (detached HEAD stores the
 * rev as plain text). Warm builds trust the marker instead of
 * spawning git rev-parse plus a forced checkout that rewrites
 * every file on every run. An interrupted checkout has no marker
 * and heals through the forced checkout below. */
static bool checkout_complete(const char *path, const char *rev) {
    String marker = fs_path_join(path, ".cast-checkout");
    String content = string_create(NULL);
    bool marked = fs_read_file(marker.data, &content);
    string_free(&marker);
    if (marked) {
        string_trim(&content);
        marked = string_equals(&content, rev);
    }
    string_free(&content);
    if (!marked) return false;
    String head_path = fs_path_join(path, ".git/HEAD");
    String head = string_create(NULL);
    bool head_ok = fs_read_file(head_path.data, &head);
    string_free(&head_path);
    if (head_ok) {
        string_trim(&head);
        head_ok = string_equals(&head, rev);
    }
    string_free(&head);
    return head_ok;
}

static void checkout_mark(const char *path, const char *rev) {
    String marker = fs_path_join(path, ".cast-checkout");
    String content = string_create_fmt("%s\n", rev);
    fs_write_file(marker.data, content.data);
    string_free(&marker);
    string_free(&content);
}

bool cast_ensure_bare(const char *dep_name, const char *url, bool offline, String *out_path, String *out_error) {
    if (!cast_cache_path("git", dep_name, url, out_path, out_error)) return false;
    if (fs_exists(out_path->data)) {
        if (git_is_repo(out_path->data)) return true;
        string_append_fmt(out_error, "dependency `%s`: cache path `%s` exists but is not a git repository, remove it and retry", dep_name, out_path->data);
        return false;
    }
    if (offline) {
        string_append_fmt(out_error, "dependency `%s` is not in the cache at `%s` and --offline forbids fetching it", dep_name, out_path->data);
        return false;
    }
    if (!fs_ensure_parent_dir(out_path->data, "cache", out_error)) return false;
    /* Shallow cache: an empty bare repo plus depth-1 fetches of
     * only the tag or rev being resolved. Cloning the whole
     * history was the cold-build pain on large upstream repos. */
    Array args = string_array_create();
    string_array_push_many(&args, "init", "--bare", "--quiet", out_path->data, NULL);
    if (!run_git_checked(&args, dep_name, "init cache", url, out_path->data, out_error)) return false;
    Array remote_args = string_array_create();
    string_array_push_many(&remote_args, "-C", out_path->data, "remote", "add", "origin", url, NULL);
    return run_git_checked(&remote_args, dep_name, "init cache", url, out_path->data, out_error);
}

bool cast_fetch_bare(const char *dep_name, const char *bare_path, const char *url, String *out_error) {
    if (!fetch_once(bare_path)) return true;
    print_downloading_once();
    Array args = string_array_create();
    string_array_push_many(&args, "-C", bare_path, "fetch", "--depth", "1", "--force", "--tags", "--quiet", "origin", NULL);
    return run_git_checked(&args, dep_name, "fetch", url, NULL, out_error);
}

static bool resolve_rev_in_bare(const char *bare_path, const char *spec, String *out_rev);

/* Fetch one tag or rev at depth 1. A rev fetch needs the server
 * to allow fetching by SHA; when it refuses, fall back to the
 * depth-1 tag and branch tips, which cover revs that are tips. */
static bool fetch_spec(const char *dep_name, const char *bare_path, const char *url, const char *spec, String *out_error) {
    print_downloading_once();
    Array args = string_array_create();
    if (strncmp(spec, "refs/tags/", 10) == 0) {
        String refspec = string_create_fmt("+%s:%s", spec, spec);
        string_array_push_many(&args, "-C", bare_path, "fetch", "--depth", "1", "--force", "--quiet", "origin", refspec.data, NULL);
        bool ok = run_git_checked(&args, dep_name, "fetch", url, NULL, out_error);
        string_free(&refspec);
        return ok;
    }
    /* Store the rev under a cast ref: FETCH_HEAD alone is not
     * copied by the checkout clone, so the object would vanish. */
    String refspec = string_create_fmt("+%s:refs/cast/%s", spec, spec);
    string_array_push_many(&args, "-C", bare_path, "fetch", "--depth", "1", "--force", "--quiet", "origin", refspec.data, NULL);
    string_free(&refspec);
    String fetch_error = string_create(NULL);
    bool ok = run_git_checked(&args, dep_name, "fetch", url, NULL, &fetch_error);
    if (ok) {
        string_free(&fetch_error);
        return true;
    }
    String fallback_error = string_create(NULL);
    String present = string_create(NULL);
    if (cast_fetch_bare(dep_name, bare_path, url, &fallback_error) && resolve_rev_in_bare(bare_path, spec, &present)) {
        string_free_many(&fetch_error, &fallback_error, &present, NULL);
        return true;
    }
    string_free(&present);
    string_append_str(out_error, fetch_error.data);
    string_free_many(&fetch_error, &fallback_error, NULL);
    return false;
}

static bool resolve_rev_in_bare(const char *bare_path, const char *spec, String *out_rev) {
    string_clear(out_rev);
    String full_spec = string_create_fmt("%s^{commit}", spec);
    Array args = string_array_create();
    string_array_push_many(&args, "-C", bare_path, "rev-parse", "--verify", "--quiet", full_spec.data, NULL);
    ProcessResult result;
    String error = string_create(NULL);
    bool ran = cast_run_git(&args, &result, &error);
    string_array_free(&args);
    string_free(&full_spec);
    string_free(&error);
    if (!ran) return false;
    bool ok = result.exit_code == 0;
    if (ok) {
        string_trim(&result.stdout_buf);
        string_append_str(out_rev, result.stdout_buf.data);
        ok = cast_valid_rev(out_rev->data, true);
    }
    process_result_free(&result);
    return ok;
}

/* Resolve a spec in the bare cache, fetching once first when it is
 * missing. A failed fetch is reported through out_fetch_error so
 * callers can show the underlying git error instead of a bare
 * not-found message that hides the real cause. */
bool cast_resolve_rev_with_fetch(const char *dep_name, const char *bare_path, const char *url, const char *spec,
                                 bool offline, String *out_rev, String *out_fetch_error) {
    if (resolve_rev_in_bare(bare_path, spec, out_rev)) return true;
    if (offline) return false;
    if (!fetch_spec(dep_name, bare_path, url, spec, out_fetch_error)) return false;
    return resolve_rev_in_bare(bare_path, spec, out_rev);
}

bool cast_list_tags(const char *bare_path, Array *out_tags) {
    *out_tags = (Array){ 0 };
    Array args = string_array_create();
    string_array_push_many(&args, "-C", bare_path, "tag", "--list", NULL);
    ProcessResult result;
    String error = string_create(NULL);
    bool ran = cast_run_git(&args, &result, &error);
    string_array_free(&args);
    string_free(&error);
    if (!ran) {
        string_array_free(out_tags);
        *out_tags = (Array){ 0 };
        return false;
    }
    if (result.exit_code != 0) {
        process_result_free(&result);
        string_array_free(out_tags);
        *out_tags = (Array){ 0 };
        return false;
    }
    String line = string_create(NULL);
    for (size_t i = 0; i <= result.stdout_buf.len; i++) {
        char c = i < result.stdout_buf.len ? result.stdout_buf.data[i] : 10;
        if (c == 10 || c == 13) {
            string_trim(&line);
            if (line.len > 0) string_array_push(out_tags, line.data);
            string_clear(&line);
        } else {
            string_append_char(&line, c);
        }
    }
    string_free(&line);
    process_result_free(&result);
    return true;
}

bool cast_ensure_checkout(const char *dep_name, const char *display_version, const char *bare_path, const char *url,
                          const char *rev, bool offline, String *out_path, String *out_error) {
    String home = string_create(NULL);
    if (!cast_cache_home(&home, out_error)) {
        string_free(&home);
        return false;
    }
    String checkouts = fs_path_join(home.data, "cache/checkouts");
    String leaf = string_create_fmt("%s-%s", dep_name, rev);
    string_replace(out_path, fs_path_join(checkouts.data, leaf.data));
    string_free_many(&home, &checkouts, &leaf, NULL);

    if (fs_exists(out_path->data) && checkout_complete(out_path->data, rev)) {
        return true;
    }
    if (fs_exists(out_path->data)) {
        String head = string_create(NULL);
        if (resolve_rev_in_bare(out_path->data, "HEAD", &head) && string_equals(&head, rev)) {
            string_free(&head);
            /* HEAD alone does not prove the worktree: an interrupted
             * checkout leaves .git at the rev with files missing.
             * Force a fresh checkout of tracked files; untracked
             * build output under target/ is left alone. The cache
             * lock held by the caller makes this race-free. */
            Array checkout_args = string_array_create();
            string_array_push_many(&checkout_args, "-C", out_path->data, "checkout", "--detach", "--force", "--quiet", rev, NULL);
            ProcessResult checkout_result;
            String checkout_error = string_create(NULL);
            bool checkout_ran = cast_run_git(&checkout_args, &checkout_result, &checkout_error);
            string_array_free(&checkout_args);
            string_free(&checkout_error);
            if (checkout_ran && checkout_result.exit_code == 0) {
                process_result_free(&checkout_result);
                checkout_mark(out_path->data, rev);
                return true;
            }
            if (checkout_ran) process_result_free(&checkout_result);
        } else {
            string_free(&head);
        }
        fs_remove_all(out_path->data);
    }
    /* A locked warm build skips resolution, so the shallow bare
     * cache may not hold the pinned rev yet on a fresh machine. */
    String present = string_create(NULL);
    bool have_rev = resolve_rev_in_bare(bare_path, rev, &present);
    string_free(&present);
    if (!have_rev) {
        if (offline) {
            string_append_fmt(out_error, "dependency `%s` rev `%s` is not in the cache and --offline forbids fetching it", dep_name, rev);
            return false;
        }
        String fetch_error = string_create(NULL);
        bool fetched = fetch_spec(dep_name, bare_path, url, rev, &fetch_error);
        if (!fetched) {
            string_append_fmt(out_error, "dependency `%s`: rev `%s` not found in `%s` (%s)", dep_name, rev, url, fetch_error.data);
            string_free(&fetch_error);
            return false;
        }
        string_free(&fetch_error);
    }
    if (!fs_ensure_parent_dir(out_path->data, "cache", out_error)) return false;
    print_downloading_once();
    /* Init plus fetch of the one rev: clone from the bare cache
     * copies only branch and tag refs, so a rev-only object
     * stored under refs/cast would not reach the checkout. */
    Array args = string_array_create();
    string_array_push_many(&args, "init", "--quiet", out_path->data, NULL);
    if (!run_git_checked(&args, dep_name, "checkout init", bare_path, out_path->data, out_error)) return false;
    String refspec = string_create_fmt("+%s:refs/cast/%s", rev, rev);
    Array fetch_args = string_array_create();
    string_array_push_many(&fetch_args, "-C", out_path->data, "fetch", "--depth", "1", "--force", "--quiet", bare_path, refspec.data, NULL);
    string_free(&refspec);
    if (!run_git_checked(&fetch_args, dep_name, "checkout fetch", bare_path, out_path->data, out_error)) return false;

    Array checkout_args = string_array_create();
    string_array_push_many(&checkout_args, "-C", out_path->data, "checkout", "--detach", "--quiet", rev, NULL);
    if (!run_git_checked(&checkout_args, dep_name, "checkout", rev, out_path->data, out_error)) return false;
    checkout_mark(out_path->data, rev);
    print_status("Downloaded", COLOR_BOLD_CYAN, "%s %s%s", dep_name,
                 display_version[0] >= '0' && display_version[0] <= '9' ? "v" : "", display_version);
    return true;
}

bool cast_ensure_index(const char *dep_name, const char *registry_name, const char *url, bool offline, String *out_path, String *out_error) {
    if (!cast_cache_path("index", registry_name, url, out_path, out_error)) return false;
    if (fs_exists(out_path->data)) {
        if (git_is_repo(out_path->data)) return true;
        string_append_fmt(out_error, "dependency `%s`: index cache path `%s` exists but is not a git repository, remove it and retry", dep_name, out_path->data);
        return false;
    }
    if (offline) {
        string_append_fmt(out_error, "dependency `%s` needs registry `%s`, which is not in the cache at `%s`, and --offline forbids fetching it", dep_name, registry_name, out_path->data);
        return false;
    }
    if (!fs_ensure_parent_dir(out_path->data, "cache", out_error)) return false;
    /* Init plus depth-1 fetch, not clone: clone --depth is
     * ignored for local-path indexes and copies full history. */
    Array args = string_array_create();
    string_array_push_many(&args, "init", "--quiet", out_path->data, NULL);
    if (!run_git_checked(&args, dep_name, "init index", url, out_path->data, out_error)) return false;
    Array remote_args = string_array_create();
    string_array_push_many(&remote_args, "-C", out_path->data, "remote", "add", "origin", url, NULL);
    if (!run_git_checked(&remote_args, dep_name, "init index", url, out_path->data, out_error)) return false;
    if (!cast_fetch_index(dep_name, registry_name, out_path->data, url, out_error)) {
        fs_remove_all(out_path->data);
        return false;
    }
    return true;
}

bool cast_fetch_index(const char *dep_name, const char *registry_name, const char *index_path, const char *url, String *out_error) {
    if (!fetch_once(index_path)) return true;
    print_status("Updating", COLOR_BOLD_CYAN, "`%s` index", registry_name);
    Array args = string_array_create();
    string_array_push_many(&args, "-C", index_path, "fetch", "--depth", "1", "--quiet", "origin", NULL);
    if (!run_git_checked(&args, dep_name, "fetch index", url, NULL, out_error)) return false;
    ProcessResult result;
    bool ran;

    const char *refs[] = { "FETCH_HEAD", "origin/HEAD" };
    for (size_t i = 0; i < 2; i++) {
        Array reset_args = string_array_create();
        string_array_push_many(&reset_args, "-C", index_path, "reset", "--hard", "--quiet", refs[i], NULL);
        ran = cast_run_git(&reset_args, &result, out_error);
        string_array_free(&reset_args);
        if (!ran) return false;
        bool ok = result.exit_code == 0;
        if (!ok && i == 1) git_failure(out_error, dep_name, "update index", url, &result);
        process_result_free(&result);
        if (ok) return true;
    }
    return false;
}
