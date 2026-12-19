#include "registry_internal.h"
#include "colors.h"
#include "fs.h"
#include "process.h"
#include "toml.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdint.h>

static bool downloading_printed = false;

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
    String out = string_create(NULL);
    string_append_fmt(&out, "%016llx", (unsigned long long)fnv_hash(text));
    return out;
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
    fs_path_join(home, ".cast", out_home);
    return true;
}

bool cast_cache_path(const char *kind, const char *name, const char *url, String *out_path, String *out_error) {
    String home = string_create(NULL);
    if (!cast_cache_home(&home, out_error)) {
        string_free(&home);
        return false;
    }
    String cache = string_create(NULL);
    fs_path_join(home.data, "cache", &cache);
    String kind_dir = string_create(NULL);
    fs_path_join(cache.data, kind, &kind_dir);
    String hash = cast_hash_hex(url);
    String leaf = string_create(NULL);
    string_append_fmt(&leaf, "%s-%s", name, hash.data);
    fs_path_join(kind_dir.data, leaf.data, out_path);
    string_free(&home);
    string_free(&cache);
    string_free(&kind_dir);
    string_free(&hash);
    string_free(&leaf);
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

static bool run_git(const Array *args, ProcessResult *out_result, String *out_error) {
    String git_path = string_create(NULL);
    if (!fs_which("git", &git_path)) {
        string_append_str(out_error, "git not found on PATH, Cast fetches git and registry dependencies with system git");
        string_free(&git_path);
        return false;
    }
    set_git_env();
    *out_result = process_run(git_path.data, args);
    string_free(&git_path);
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

static bool git_is_repo(const char *path) {
    Array args = string_array_create();
    string_array_push(&args, "-C");
    string_array_push(&args, path);
    string_array_push(&args, "rev-parse");
    string_array_push(&args, "--git-dir");
    ProcessResult result;
    String error = string_create(NULL);
    bool ran = run_git(&args, &result, &error);
    string_array_free(&args);
    string_free(&error);
    if (!ran) return false;
    bool ok = result.exit_code == 0;
    process_result_free(&result);
    return ok;
}

static bool ensure_parent(const char *path, String *out_error) {
    String parent = string_create(NULL);
    if (fs_path_parent(path, &parent)) {
        String reason = string_create(NULL);
        if (!fs_mkdir_p_error(parent.data, &reason)) {
            string_append_fmt(out_error, "could not create cache directory %s", reason.data);
            string_free(&reason);
            string_free(&parent);
            return false;
        }
        string_free(&reason);
    }
    string_free(&parent);
    return true;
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
    if (!ensure_parent(out_path->data, out_error)) return false;
    print_downloading_once();
    Array args = string_array_create();
    string_array_push(&args, "clone");
    string_array_push(&args, "--bare");
    string_array_push(&args, "--quiet");
    string_array_push(&args, url);
    string_array_push(&args, out_path->data);
    ProcessResult result;
    bool ran = run_git(&args, &result, out_error);
    string_array_free(&args);
    if (!ran) return false;
    if (result.exit_code != 0) {
        git_failure(out_error, dep_name, "clone", url, &result);
        process_result_free(&result);
        fs_remove_all(out_path->data);
        return false;
    }
    process_result_free(&result);
    return true;
}

bool cast_fetch_bare(const char *dep_name, const char *bare_path, const char *url, String *out_error) {
    print_downloading_once();
    Array args = string_array_create();
    string_array_push(&args, "-C");
    string_array_push(&args, bare_path);
    string_array_push(&args, "fetch");
    string_array_push(&args, "--force");
    string_array_push(&args, "--tags");
    string_array_push(&args, "--quiet");
    string_array_push(&args, "origin");
    ProcessResult result;
    bool ran = run_git(&args, &result, out_error);
    string_array_free(&args);
    if (!ran) return false;
    if (result.exit_code != 0) {
        git_failure(out_error, dep_name, "fetch", url, &result);
        process_result_free(&result);
        return false;
    }
    process_result_free(&result);
    return true;
}

static bool resolve_rev_in_bare(const char *bare_path, const char *spec, String *out_rev) {
    string_clear(out_rev);
    String full_spec = string_create(NULL);
    string_append_fmt(&full_spec, "%s^{commit}", spec);
    Array args = string_array_create();
    string_array_push(&args, "-C");
    string_array_push(&args, bare_path);
    string_array_push(&args, "rev-parse");
    string_array_push(&args, "--verify");
    string_array_push(&args, "--quiet");
    string_array_push(&args, full_spec.data);
    ProcessResult result;
    String error = string_create(NULL);
    bool ran = run_git(&args, &result, &error);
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
    if (!cast_fetch_bare(dep_name, bare_path, url, out_fetch_error)) return false;
    return resolve_rev_in_bare(bare_path, spec, out_rev);
}

bool cast_list_tags(const char *bare_path, Array *out_tags) {
    *out_tags = (Array){ 0 };
    Array args = string_array_create();
    string_array_push(&args, "-C");
    string_array_push(&args, bare_path);
    string_array_push(&args, "tag");
    string_array_push(&args, "--list");
    ProcessResult result;
    String error = string_create(NULL);
    bool ran = run_git(&args, &result, &error);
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

bool cast_ensure_checkout(const char *dep_name, const char *display_version, const char *bare_path, const char *rev, String *out_path, String *out_error) {
    String home = string_create(NULL);
    if (!cast_cache_home(&home, out_error)) {
        string_free(&home);
        return false;
    }
    String checkouts = string_create(NULL);
    fs_path_join(home.data, "cache/checkouts", &checkouts);
    String leaf = string_create(NULL);
    string_append_fmt(&leaf, "%s-%s", dep_name, rev);
    fs_path_join(checkouts.data, leaf.data, out_path);
    string_free(&home);
    string_free(&checkouts);
    string_free(&leaf);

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
            string_array_push(&checkout_args, "-C");
            string_array_push(&checkout_args, out_path->data);
            string_array_push(&checkout_args, "checkout");
            string_array_push(&checkout_args, "--detach");
            string_array_push(&checkout_args, "--force");
            string_array_push(&checkout_args, "--quiet");
            string_array_push(&checkout_args, rev);
            ProcessResult checkout_result;
            String checkout_error = string_create(NULL);
            bool checkout_ran = run_git(&checkout_args, &checkout_result, &checkout_error);
            string_array_free(&checkout_args);
            string_free(&checkout_error);
            if (checkout_ran && checkout_result.exit_code == 0) {
                process_result_free(&checkout_result);
                return true;
            }
            if (checkout_ran) process_result_free(&checkout_result);
        } else {
            string_free(&head);
        }
        fs_remove_all(out_path->data);
    }
    if (!ensure_parent(out_path->data, out_error)) return false;
    print_downloading_once();
    Array args = string_array_create();
    string_array_push(&args, "clone");
    string_array_push(&args, "--no-checkout");
    string_array_push(&args, "--quiet");
    string_array_push(&args, bare_path);
    string_array_push(&args, out_path->data);
    ProcessResult result;
    bool ran = run_git(&args, &result, out_error);
    string_array_free(&args);
    if (!ran) return false;
    if (result.exit_code != 0) {
        git_failure(out_error, dep_name, "checkout clone", bare_path, &result);
        process_result_free(&result);
        fs_remove_all(out_path->data);
        return false;
    }
    process_result_free(&result);

    Array checkout_args = string_array_create();
    string_array_push(&checkout_args, "-C");
    string_array_push(&checkout_args, out_path->data);
    string_array_push(&checkout_args, "checkout");
    string_array_push(&checkout_args, "--detach");
    string_array_push(&checkout_args, "--quiet");
    string_array_push(&checkout_args, rev);
    ran = run_git(&checkout_args, &result, out_error);
    string_array_free(&checkout_args);
    if (!ran) return false;
    if (result.exit_code != 0) {
        git_failure(out_error, dep_name, "checkout", rev, &result);
        process_result_free(&result);
        fs_remove_all(out_path->data);
        return false;
    }
    process_result_free(&result);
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
    if (!ensure_parent(out_path->data, out_error)) return false;
    print_status("Updating", COLOR_BOLD_CYAN, "`%s` index", registry_name);
    Array args = string_array_create();
    string_array_push(&args, "clone");
    string_array_push(&args, "--quiet");
    string_array_push(&args, url);
    string_array_push(&args, out_path->data);
    ProcessResult result;
    bool ran = run_git(&args, &result, out_error);
    string_array_free(&args);
    if (!ran) return false;
    if (result.exit_code != 0) {
        git_failure(out_error, dep_name, "clone index", url, &result);
        process_result_free(&result);
        fs_remove_all(out_path->data);
        return false;
    }
    process_result_free(&result);
    return true;
}

bool cast_fetch_index(const char *dep_name, const char *registry_name, const char *index_path, const char *url, String *out_error) {
    print_status("Updating", COLOR_BOLD_CYAN, "`%s` index", registry_name);
    Array args = string_array_create();
    string_array_push(&args, "-C");
    string_array_push(&args, index_path);
    string_array_push(&args, "fetch");
    string_array_push(&args, "--quiet");
    string_array_push(&args, "origin");
    ProcessResult result;
    bool ran = run_git(&args, &result, out_error);
    string_array_free(&args);
    if (!ran) return false;
    if (result.exit_code != 0) {
        git_failure(out_error, dep_name, "fetch index", url, &result);
        process_result_free(&result);
        return false;
    }
    process_result_free(&result);

    const char *refs[] = { "origin/HEAD", "@{upstream}" };
    for (size_t i = 0; i < 2; i++) {
        Array reset_args = string_array_create();
        string_array_push(&reset_args, "-C");
        string_array_push(&reset_args, index_path);
        string_array_push(&reset_args, "reset");
        string_array_push(&reset_args, "--hard");
        string_array_push(&reset_args, "--quiet");
        string_array_push(&reset_args, refs[i]);
        ran = run_git(&reset_args, &result, out_error);
        string_array_free(&reset_args);
        if (!ran) return false;
        bool ok = result.exit_code == 0;
        if (!ok && i == 1) git_failure(out_error, dep_name, "update index", url, &result);
        process_result_free(&result);
        if (ok) return true;
    }
    return false;
}

