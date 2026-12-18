#include "registry.h"
#include "toml.h"
#include "fs.h"
#include "process.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdint.h>

static uint64_t fnv_hash(const char *text) {
    uint64_t hash = 1469598103934665603ULL;
    const unsigned char *p = (const unsigned char *)text;
    while (*p) {
        hash ^= (uint64_t)*p++;
        hash *= 1099511628211ULL;
    }
    return hash;
}

static String hash_hex(const char *text) {
    String out = string_create(NULL);
    string_append_fmt(&out, "%016llx", (unsigned long long)fnv_hash(text));
    return out;
}

static void hash_field(String *canonical, const char *key, const char *value) {
    string_append_fmt(canonical, "%s=%zu:", key, strlen(value));
    string_append_str(canonical, value);
    string_append_char(canonical, 10);
}

static void hash_array_field(String *canonical, const char *key, const Array *arr) {
    string_append_fmt(canonical, "%s=%zu", key, arr->len);
    string_append_char(canonical, 10);
    for (size_t i = 0; i < arr->len; i++) {
        hash_field(canonical, key, (const char *)array_get(arr, i));
    }
}

static String recipe_hash_of(const Recipe *recipe) {
    String canonical = string_create(NULL);
    if (!recipe->present) {
        string_append_str(&canonical, "native");
        string_append_char(&canonical, 10);
    } else {
        hash_field(&canonical, "lang", recipe->lang.data);
        hash_field(&canonical, "edition", recipe->edition.data);
        hash_field(&canonical, "target_type", recipe->target_type.data);
        hash_array_field(&canonical, "sources", &recipe->sources);
        hash_array_field(&canonical, "exclude", &recipe->exclude);
        hash_array_field(&canonical, "include_dirs", &recipe->include_dirs);
        hash_array_field(&canonical, "defines", &recipe->defines);
        hash_array_field(&canonical, "flags", &recipe->flags);
        hash_array_field(&canonical, "libs", &recipe->libs);
        hash_array_field(&canonical, "pkg_config", &recipe->pkg_config);
        hash_array_field(&canonical, "depends", &recipe->depends);
        hash_array_field(&canonical, "public_defines", &recipe->public_defines);
        hash_array_field(&canonical, "ldflags", &recipe->ldflags);
        hash_field(&canonical, "subsystem", recipe->subsystem.data);
        hash_array_field(&canonical, "resources", &recipe->resources);
        hash_field(&canonical, "generate_file", recipe->generate_file.data);
        hash_array_field(&canonical, "generate_lines", &recipe->generate_lines);
        for (int platform = 0; platform < 3; platform++) {
            const PlatformConfig *append = &recipe->platforms[platform];
            String key = string_create(NULL);
            string_append_fmt(&key, "platforms.%s.sources", recipe_platform_name(platform));
            hash_array_field(&canonical, key.data, &append->sources);
            string_clear(&key);
            string_append_fmt(&key, "platforms.%s.defines", recipe_platform_name(platform));
            hash_array_field(&canonical, key.data, &append->defines);
            string_clear(&key);
            string_append_fmt(&key, "platforms.%s.libs", recipe_platform_name(platform));
            hash_array_field(&canonical, key.data, &append->libs);
            string_clear(&key);
            string_append_fmt(&key, "platforms.%s.include_dirs", recipe_platform_name(platform));
            hash_array_field(&canonical, key.data, &append->include_dirs);
            string_clear(&key);
            string_append_fmt(&key, "platforms.%s.public_defines", recipe_platform_name(platform));
            hash_array_field(&canonical, key.data, &append->public_defines);
            string_clear(&key);
            string_append_fmt(&key, "platforms.%s.pkg_config", recipe_platform_name(platform));
            hash_array_field(&canonical, key.data, &append->pkg_config);
            string_clear(&key);
            string_append_fmt(&key, "platforms.%s.flags", recipe_platform_name(platform));
            hash_array_field(&canonical, key.data, &append->flags);
            string_clear(&key);
            string_append_fmt(&key, "platforms.%s.ldflags", recipe_platform_name(platform));
            hash_array_field(&canonical, key.data, &append->ldflags);
            string_clear(&key);
            string_append_fmt(&key, "platforms.%s.resources", recipe_platform_name(platform));
            hash_array_field(&canonical, key.data, &append->resources);
            string_clear(&key);
            string_append_fmt(&key, "platforms.%s.subsystem", recipe_platform_name(platform));
            hash_field(&canonical, key.data, append->subsystem.data);
            string_clear(&key);
            string_append_fmt(&key, "platforms.%s.generate_lines", recipe_platform_name(platform));
            hash_array_field(&canonical, key.data, &append->generate_lines);
            string_free(&key);
        }
    }
    String out = hash_hex(canonical.data);
    string_free(&canonical);
    return out;
}

/* Version comparison: numeric dotted core after stripping a leading
 * v, pre-release suffix sorts before the release, build metadata is
 * ignored. Anything else is unparseable and never auto-moves. */
typedef struct {
    bool parseable;
    long core[16];
    size_t core_len;
    String prerelease;
} Version;

static bool parse_version(const char *text, Version *out) {
    out->parseable = false;
    out->core_len = 0;
    out->prerelease = string_create(NULL);
    if (!text || text[0] == 0) return false;
    const char *p = text;
    if (*p == 'v' || *p == 'V') p++;
    if (!isdigit((unsigned char)*p)) return false;
    while (true) {
        if (!isdigit((unsigned char)*p)) return false;
        long value = 0;
        while (isdigit((unsigned char)*p)) {
            value = value * 10 + (*p - '0');
            if (value > 1000000000L) return false;
            p++;
        }
        if (out->core_len >= 16) return false;
        out->core[out->core_len++] = value;
        if (*p == '.') {
            p++;
            continue;
        }
        break;
    }
    if (*p == '-') {
        p++;
        if (*p == 0) return false;
        const char *start = p;
        while (*p && *p != '+') {
            if (!isalnum((unsigned char)*p) && *p != '-' && *p != '.') return false;
            p++;
        }
        if (p == start || p[-1] == '.') return false;
        for (const char *q = start; q < p; q++) string_append_char(&out->prerelease, *q);
        if (strstr(out->prerelease.data, "..")) return false;
    }
    if (*p == '+') {
        p++;
        if (*p == 0) return false;
        while (*p) {
            if (!isalnum((unsigned char)*p) && *p != '-' && *p != '.') return false;
            p++;
        }
    }
    if (*p != 0) return false;
    out->parseable = true;
    return true;
}

static int compare_prerelease(const char *a, const char *b) {
    if (a[0] == 0 && b[0] == 0) return 0;
    if (a[0] == 0) return 1;
    if (b[0] == 0) return -1;
    const char *pa = a;
    const char *pb = b;
    while (true) {
        const char *ea = strchr(pa, '.');
        const char *eb = strchr(pb, '.');
        size_t la = ea ? (size_t)(ea - pa) : strlen(pa);
        size_t lb = eb ? (size_t)(eb - pb) : strlen(pb);
        bool na = la > 0;
        bool nb = lb > 0;
        for (size_t i = 0; i < la; i++) if (!isdigit((unsigned char)pa[i])) na = false;
        for (size_t i = 0; i < lb; i++) if (!isdigit((unsigned char)pb[i])) nb = false;
        if (na && nb) {
            long va = strtol(pa, NULL, 10);
            long vb = strtol(pb, NULL, 10);
            if (va != vb) return va < vb ? -1 : 1;
        } else if (na != nb) {
            return na ? -1 : 1;
        } else {
            size_t min = la < lb ? la : lb;
            int cmp = strncmp(pa, pb, min);
            if (cmp != 0) return cmp < 0 ? -1 : 1;
            if (la != lb) return la < lb ? -1 : 1;
        }
        if (!ea && !eb) return 0;
        if (!ea) return -1;
        if (!eb) return 1;
        pa = ea + 1;
        pb = eb + 1;
    }
}

/* Returns -1, 0, 1, or 2 when either side is unparseable. */
static int version_compare(const char *a, const char *b) {
    Version va;
    Version vb;
    bool oka = parse_version(a, &va);
    bool okb = parse_version(b, &vb);
    if (!oka || !okb) {
        string_free(&va.prerelease);
        string_free(&vb.prerelease);
        return 2;
    }
    size_t len = va.core_len > vb.core_len ? va.core_len : vb.core_len;
    int result = 0;
    for (size_t i = 0; i < len; i++) {
        long ca = i < va.core_len ? va.core[i] : 0;
        long cb = i < vb.core_len ? vb.core[i] : 0;
        if (ca != cb) {
            result = ca < cb ? -1 : 1;
            break;
        }
    }
    if (result == 0) result = compare_prerelease(va.prerelease.data, vb.prerelease.data);
    string_free(&va.prerelease);
    string_free(&vb.prerelease);
    return result;
}

static bool version_parseable(const char *text) {
    Version v;
    bool ok = parse_version(text, &v);
    string_free(&v.prerelease);
    return ok;
}

/* Split a tag into prefix and version, for example "v" and "1.7.18".
 * The version starts at the first digit. */
static bool tag_version_parts(const char *tag, String *out_prefix, String *out_version) {
    string_clear(out_prefix);
    string_clear(out_version);
    const char *p = tag;
    while (*p && !isdigit((unsigned char)*p)) p++;
    if (*p == 0) return false;
    for (const char *q = tag; q < p; q++) string_append_char(out_prefix, *q);
    string_append_str(out_version, p);
    return version_parseable(out_version->data);
}

static bool cast_home(String *out_home, String *out_error) {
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

static bool cache_path(const char *kind, const char *name, const char *url, String *out_path, String *out_error) {
    String home = string_create(NULL);
    if (!cast_home(&home, out_error)) {
        string_free(&home);
        return false;
    }
    String cache = string_create(NULL);
    fs_path_join(home.data, "cache", &cache);
    String kind_dir = string_create(NULL);
    fs_path_join(cache.data, kind, &kind_dir);
    String hash = hash_hex(url);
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
    String parent = string_create(path);
    char *slash = strrchr(parent.data, '/');
    char *backslash = strrchr(parent.data, 92);
    char *cut = slash > backslash ? slash : backslash;
    if (cut && cut != parent.data) {
        *cut = 0;
        parent.len = strlen(parent.data);
        if (!fs_mkdir_p(parent.data)) {
            string_append_fmt(out_error, "could not create cache directory `%s`", parent.data);
            string_free(&parent);
            return false;
        }
    }
    string_free(&parent);
    return true;
}

static bool ensure_bare(const char *dep_name, const char *url, bool offline, String *out_path, String *out_error) {
    if (!cache_path("git", dep_name, url, out_path, out_error)) return false;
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

static bool fetch_bare(const char *dep_name, const char *bare_path, const char *url, String *out_error) {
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
static bool resolve_rev_with_fetch(const char *dep_name, const char *bare_path, const char *url, const char *spec,
                                   bool offline, String *out_rev, String *out_fetch_error) {
    if (resolve_rev_in_bare(bare_path, spec, out_rev)) return true;
    if (offline) return false;
    if (!fetch_bare(dep_name, bare_path, url, out_fetch_error)) return false;
    return resolve_rev_in_bare(bare_path, spec, out_rev);
}

static bool list_tags(const char *bare_path, Array *out_tags) {
    *out_tags = string_array_create();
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
    if (!ran) return false;
    if (result.exit_code != 0) {
        process_result_free(&result);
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

static bool ensure_checkout(const char *dep_name, const char *bare_path, const char *rev, String *out_path, String *out_error) {
    String home = string_create(NULL);
    if (!cast_home(&home, out_error)) {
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
            return true;
        }
        string_free(&head);
        fs_remove_all(out_path->data);
    }
    if (!ensure_parent(out_path->data, out_error)) return false;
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
    return true;
}

static bool ensure_index(const char *dep_name, const char *registry_name, const char *url, bool offline, String *out_path, String *out_error) {
    if (!cache_path("index", registry_name, url, out_path, out_error)) return false;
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

static bool fetch_index(const char *dep_name, const char *index_path, const char *url, String *out_error) {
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

typedef struct {
    String version;
    String tag;
    String rev;
    int line;
    Recipe recipe;
} IndexEntry;

typedef struct {
    String name;
    String upstream;
    String git;
    Array entries;
} Index;

static void index_free(Index *index) {
    string_free(&index->name);
    string_free(&index->upstream);
    string_free(&index->git);
    for (size_t i = 0; i < index->entries.len; i++) {
        IndexEntry *entry = (IndexEntry *)array_get(&index->entries, i);
        string_free(&entry->version);
        string_free(&entry->tag);
        string_free(&entry->rev);
        recipe_free(&entry->recipe);
        free(entry);
    }
    array_free(&index->entries);
}

static bool index_load(const char *index_dir, const char *dep_name, Index *out_index, String *out_error) {
    String index_sub = string_create(NULL);
    fs_path_join(index_dir, "index", &index_sub);
    String file_name = string_create(NULL);
    string_append_fmt(&file_name, "%s.toml", dep_name);
    String path = string_create(NULL);
    fs_path_join(index_sub.data, file_name.data, &path);
    string_free(&index_sub);
    string_free(&file_name);

    out_index->name = string_create(NULL);
    out_index->upstream = string_create(NULL);
    out_index->git = string_create(NULL);
    out_index->entries = array_create(4);

    String content = string_create(NULL);
    if (!fs_read_file(path.data, &content)) {
        string_append_fmt(out_error, "dependency `%s` is not in the registry index: no file `%s`", dep_name, path.data);
        string_free(&content);
        string_free(&path);
        index_free(out_index);
        return false;
    }
    TomlDoc doc;
    String parse_error = string_create(NULL);
    bool parsed = toml_parse(content.data, &doc, &parse_error);
    string_free(&content);
    if (!parsed) {
        string_append_fmt(out_error, "invalid index entry in `%s`: %s", path.data, parse_error.data);
        string_free(&parse_error);
        string_free(&path);
        index_free(out_index);
        return false;
    }
    string_free(&parse_error);

    String context = string_create(NULL);
    string_append_fmt(&context, "invalid index entry in `%s`", path.data);
    bool ok = true;
    const TomlSection *root = toml_get_section(&doc, "");
    static const char *const root_keys[] = { "name", "upstream", "git" };
    for (size_t i = 0; ok && root && i < root->pairs.len; i++) {
        const TomlPair *pair = (const TomlPair *)array_get(&root->pairs, i);
        bool known = false;
        for (size_t k = 0; k < 3; k++) if (strcmp(pair->key, root_keys[k]) == 0) known = true;
        if (!known) {
            string_append_fmt(out_error, "%s: line %d: unknown key `%s`", context.data, pair->line, pair->key);
            ok = false;
        } else if (pair->type != TOML_STRING || pair->s_val[0] == 0) {
            string_append_fmt(out_error, "%s: line %d: key `%s` must be a non-empty string", context.data, pair->line, pair->key);
            ok = false;
        }
    }
    for (size_t k = 0; ok && k < 3; k++) {
        if (!root || !toml_find_pair(root, root_keys[k])) {
            string_append_fmt(out_error, "%s: missing required key `%s`", context.data, root_keys[k]);
            ok = false;
        }
    }
    if (ok) {
        string_free(&out_index->name);
        out_index->name = string_create(toml_find_pair(root, "name")->s_val);
        string_free(&out_index->upstream);
        out_index->upstream = string_create(toml_find_pair(root, "upstream")->s_val);
        string_free(&out_index->git);
        out_index->git = string_create(toml_find_pair(root, "git")->s_val);
        if (!string_equals(&out_index->name, dep_name)) {
            string_append_fmt(out_error, "%s: index name `%s` does not match dependency `%s`", context.data, out_index->name.data, dep_name);
            ok = false;
        } else if (!cast_valid_remote(out_index->git.data) || !cast_valid_remote(out_index->upstream.data)) {
            string_append_fmt(out_error, "%s: `git` and `upstream` must be valid git URLs or paths without credentials", context.data);
            ok = false;
        }
    }

    static const char *const entry_keys[] = { "version", "tag", "rev", "lang", "edition", "target_type",
                                              "sources", "exclude", "include_dirs", "defines", "flags", "libs", "pkg_config", "depends", "public_defines", "ldflags", "subsystem", "resources" };
    for (size_t i = 0; ok && i < doc.sections.len; i++) {
        const TomlSection *sec = (const TomlSection *)array_get(&doc.sections, i);
        if (sec->name[0] == 0) continue;
        if (!sec->array_table && strncmp(sec->name, "versions.", 9) == 0) {
            if (out_index->entries.len == 0) {
                string_append_fmt(out_error, "%s: line %d: section [%s] has no [[versions]] entry before it", context.data, sec->line, sec->name);
                ok = false;
                break;
            }
            IndexEntry *entry = (IndexEntry *)array_get(&out_index->entries, out_index->entries.len - 1);
            if (!recipe_parse_subsection(sec, "versions", context.data, &entry->recipe, out_error)) {
                ok = false;
                break;
            }
            continue;
        }
        if (!sec->array_table || strcmp(sec->name, "versions") != 0) {
            string_append_fmt(out_error, "%s: line %d: unknown section [%s], expected [[versions]]", context.data, sec->line, sec->name);
            ok = false;
            break;
        }
        for (size_t j = 0; ok && j < sec->pairs.len; j++) {
            const TomlPair *pair = (const TomlPair *)array_get(&sec->pairs, j);
            bool known = false;
            for (size_t k = 0; k < sizeof(entry_keys) / sizeof(entry_keys[0]); k++) {
                if (strcmp(pair->key, entry_keys[k]) == 0) known = true;
            }
            if (!known) {
                string_append_fmt(out_error, "%s: line %d: unknown key `%s` in [[versions]]", context.data, pair->line, pair->key);
                ok = false;
            }
        }
        if (!ok) break;
        const TomlPair *version_pair = toml_find_pair(sec, "version");
        const TomlPair *tag_pair = toml_find_pair(sec, "tag");
        const TomlPair *rev_pair = toml_find_pair(sec, "rev");
        if (!version_pair) {
            string_append_fmt(out_error, "%s: line %d: [[versions]] entry is missing required key `version`", context.data, sec->line);
            ok = false;
        } else if (version_pair->type != TOML_STRING || version_pair->s_val[0] == 0) {
            string_append_fmt(out_error, "%s: line %d: key `version` in [[versions]] must be a non-empty string", context.data, version_pair->line);
            ok = false;
        } else if (!tag_pair && !rev_pair) {
            string_append_fmt(out_error, "%s: line %d: [[versions]] entry must set `tag`, `rev`, or both", context.data, sec->line);
            ok = false;
        } else if (tag_pair && (tag_pair->type != TOML_STRING || tag_pair->s_val[0] == 0)) {
            string_append_fmt(out_error, "%s: line %d: key `tag` in [[versions]] must be a non-empty string", context.data, tag_pair->line);
            ok = false;
        } else if (rev_pair && (rev_pair->type != TOML_STRING || rev_pair->s_val[0] == 0)) {
            string_append_fmt(out_error, "%s: line %d: key `rev` in [[versions]] must be a non-empty string", context.data, rev_pair->line);
            ok = false;
        }
        if (!ok) break;
        const char *version = version_pair->s_val;
        const char *tag = tag_pair ? tag_pair->s_val : NULL;
        const char *rev = rev_pair ? rev_pair->s_val : NULL;
        if (tag && !cast_valid_tag(tag)) {
            string_append_fmt(out_error, "%s: line %d: key `tag` in [[versions]] is not a valid git tag name", context.data, tag_pair->line);
            ok = false;
            break;
        }
        if (rev && !cast_valid_rev(rev, true)) {
            string_append_fmt(out_error, "%s: line %d: key `rev` in [[versions]] must be a full commit hash", context.data, rev_pair->line);
            ok = false;
            break;
        }
        for (size_t j = 0; j < out_index->entries.len; j++) {
            const IndexEntry *existing = (const IndexEntry *)array_get(&out_index->entries, j);
            if (string_equals(&existing->version, version)) {
                string_append_fmt(out_error, "%s: line %d: duplicate version `%s` in [[versions]]", context.data, sec->line, version);
                ok = false;
            }
        }
        if (!ok) break;
        IndexEntry *entry = malloc(sizeof(IndexEntry));
        entry->version = string_create(version);
        entry->tag = string_create(tag ? tag : "");
        entry->rev = string_create(rev ? rev : "");
        for (size_t j = 0; j < entry->rev.len; j++) entry->rev.data[j] = (char)tolower((unsigned char)entry->rev.data[j]);
        entry->line = sec->line;
        if (!recipe_parse_section(sec, context.data, &entry->recipe, out_error)) {
            string_free(&entry->version);
            string_free(&entry->tag);
            string_free(&entry->rev);
            free(entry);
            ok = false;
            break;
        }
        array_push(&out_index->entries, entry);
    }
    for (size_t i = 0; ok && i < out_index->entries.len; i++) {
        const IndexEntry *entry = (const IndexEntry *)array_get(&out_index->entries, i);
        if (!recipe_validate_complete(&entry->recipe, context.data, "[[versions]]", entry->line, out_error)) ok = false;
    }
    if (ok && out_index->entries.len == 0) {
        string_append_fmt(out_error, "%s: no [[versions]] entries", context.data);
        ok = false;
    }
    string_free(&context);
    toml_free(&doc);
    string_free(&path);
    if (!ok) index_free(out_index);
    return ok;
}

static const IndexEntry *index_find(const Index *index, const char *version) {
    for (size_t i = 0; i < index->entries.len; i++) {
        const IndexEntry *entry = (const IndexEntry *)array_get(&index->entries, i);
        if (string_equals(&entry->version, version)) return entry;
    }
    return NULL;
}

typedef struct {
    String name;
    String source;
    String version;
    String git;
    String tag;
    String rev;
    String recipe_hash;
} LockEntry;

static void lock_entry_free(LockEntry *entry) {
    string_free(&entry->name);
    string_free(&entry->source);
    string_free(&entry->version);
    string_free(&entry->git);
    string_free(&entry->tag);
    string_free(&entry->rev);
    string_free(&entry->recipe_hash);
    free(entry);
}

static bool lock_load(const char *root_dir, Array *out_entries, bool *out_exists, String *out_error) {
    *out_entries = array_create(4);
    String path = string_create(NULL);
    fs_path_join(root_dir, "Cast.lock", &path);
    *out_exists = fs_exists(path.data);
    if (!*out_exists) {
        string_free(&path);
        return true;
    }
    String content = string_create(NULL);
    if (!fs_read_file(path.data, &content)) {
        string_append_fmt(out_error, "could not read lockfile `%s`", path.data);
        string_free(&content);
        string_free(&path);
        return false;
    }
    TomlDoc doc;
    String parse_error = string_create(NULL);
    bool parsed = toml_parse(content.data, &doc, &parse_error);
    string_free(&content);
    if (!parsed) {
        string_append_fmt(out_error, "invalid lockfile in `%s`: %s, run `cast update` to rewrite it", path.data, parse_error.data);
        string_free(&parse_error);
        string_free(&path);
        return false;
    }
    string_free(&parse_error);

    bool ok = true;
    static const char *const keys[] = { "name", "source", "version", "git", "tag", "rev", "recipe_hash" };
    for (size_t i = 0; ok && i < doc.sections.len; i++) {
        const TomlSection *sec = (const TomlSection *)array_get(&doc.sections, i);
        if (sec->name[0] == 0) {
            if (sec->pairs.len > 0) {
                const TomlPair *pair = (const TomlPair *)array_get(&sec->pairs, 0);
                string_append_fmt(out_error, "invalid lockfile in `%s`: line %d: key `%s` is outside [[package]], run `cast update` to rewrite it", path.data, pair->line, pair->key);
                ok = false;
            }
            continue;
        }
        if (!sec->array_table || strcmp(sec->name, "package") != 0) {
            string_append_fmt(out_error, "invalid lockfile in `%s`: line %d: unknown section [%s], expected [[package]], run `cast update` to rewrite it", path.data, sec->line, sec->name);
            ok = false;
            break;
        }
        for (size_t j = 0; ok && j < sec->pairs.len; j++) {
            const TomlPair *pair = (const TomlPair *)array_get(&sec->pairs, j);
            bool known = false;
            for (size_t k = 0; k < sizeof(keys) / sizeof(keys[0]); k++) {
                if (strcmp(pair->key, keys[k]) == 0) known = true;
            }
            if (!known) {
                string_append_fmt(out_error, "invalid lockfile in `%s`: line %d: unknown key `%s` in [[package]], run `cast update` to rewrite it", path.data, pair->line, pair->key);
                ok = false;
            } else if (pair->type != TOML_STRING || pair->s_val[0] == 0) {
                string_append_fmt(out_error, "invalid lockfile in `%s`: line %d: key `%s` in [[package]] must be a non-empty string, run `cast update` to rewrite it", path.data, pair->line, pair->key);
                ok = false;
            }
        }
        if (!ok) break;
        static const char *const required[] = { "name", "source", "git", "rev", "recipe_hash" };
        for (size_t k = 0; ok && k < sizeof(required) / sizeof(required[0]); k++) {
            if (!toml_find_pair(sec, required[k])) {
                string_append_fmt(out_error, "invalid lockfile in `%s`: line %d: [[package]] entry is missing required key `%s`, run `cast update` to rewrite it", path.data, sec->line, required[k]);
                ok = false;
            }
        }
        if (!ok) break;
        const char *source = toml_find_pair(sec, "source")->s_val;
        bool is_git = strcmp(source, "git") == 0;
        bool is_registry = strncmp(source, "registry+", 9) == 0 && source[9] != 0;
        if (!is_git && !is_registry) {
            string_append_fmt(out_error, "invalid lockfile in `%s`: line %d: source `%s` must be \"git\" or \"registry+<name>\", run `cast update` to rewrite it", path.data, sec->line, source);
            ok = false;
            break;
        }
        if (is_registry && !toml_find_pair(sec, "version")) {
            string_append_fmt(out_error, "invalid lockfile in `%s`: line %d: registry package is missing required key `version`, run `cast update` to rewrite it", path.data, sec->line);
            ok = false;
            break;
        }
        if (is_git && toml_find_pair(sec, "version")) {
            string_append_fmt(out_error, "invalid lockfile in `%s`: line %d: git package must not set `version`, run `cast update` to rewrite it", path.data, sec->line);
            ok = false;
            break;
        }
        if (!cast_valid_rev(toml_find_pair(sec, "rev")->s_val, true)) {
            string_append_fmt(out_error, "invalid lockfile in `%s`: line %d: key `rev` in [[package]] must be a full commit hash, run `cast update` to rewrite it", path.data, toml_find_pair(sec, "rev")->line);
            ok = false;
            break;
        }
        const char *hash = toml_find_pair(sec, "recipe_hash")->s_val;
        bool hash_ok = strlen(hash) == 16;
        for (size_t k = 0; hash_ok && k < 16; k++) {
            if (!isxdigit((unsigned char)hash[k])) hash_ok = false;
        }
        if (!hash_ok) {
            string_append_fmt(out_error, "invalid lockfile in `%s`: line %d: key `recipe_hash` in [[package]] must be 16 hex characters, run `cast update` to rewrite it", path.data, toml_find_pair(sec, "recipe_hash")->line);
            ok = false;
            break;
        }
        for (size_t j = 0; j < out_entries->len; j++) {
            const LockEntry *existing = (const LockEntry *)array_get(out_entries, j);
            if (string_equals(&existing->name, toml_find_pair(sec, "name")->s_val)) {
                string_append_fmt(out_error, "invalid lockfile in `%s`: line %d: duplicate package `%s`, run `cast update` to rewrite it", path.data, sec->line, existing->name.data);
                ok = false;
            }
        }
        if (!ok) break;
        LockEntry *entry = malloc(sizeof(LockEntry));
        entry->name = string_create(toml_find_pair(sec, "name")->s_val);
        entry->source = string_create(source);
        entry->version = string_create(toml_get_string(sec, "version", ""));
        entry->git = string_create(toml_find_pair(sec, "git")->s_val);
        entry->tag = string_create(toml_get_string(sec, "tag", ""));
        entry->rev = string_create(toml_find_pair(sec, "rev")->s_val);
        entry->recipe_hash = string_create(hash);
        array_push(out_entries, entry);
    }
    toml_free(&doc);
    string_free(&path);
    if (!ok) {
        for (size_t i = 0; i < out_entries->len; i++) lock_entry_free((LockEntry *)array_get(out_entries, i));
        array_free(out_entries);
        *out_entries = array_create(0);
    }
    return ok;
}

static const LockEntry *lock_find(const Array *entries, const char *name) {
    for (size_t i = 0; i < entries->len; i++) {
        const LockEntry *entry = (const LockEntry *)array_get(entries, i);
        if (string_equals(&entry->name, name)) return entry;
    }
    return NULL;
}

static void append_toml_string(String *out, const char *key, const char *value) {
    string_append_fmt(out, "%s = ", key);
    string_append_char(out, 34);
    for (const char *p = value; *p; p++) {
        if (*p == 34 || *p == 92) string_append_char(out, 92);
        if ((unsigned char)*p < 0x20) {
            string_append_fmt(out, "\\u%04x", (unsigned char)*p);
        } else {
            string_append_char(out, *p);
        }
    }
    string_append_char(out, 34);
    string_append_char(out, 10);
}

static int compare_packages(const void *a, const void *b) {
    const PinnedPackage *pa = *(PinnedPackage *const *)a;
    const PinnedPackage *pb = *(PinnedPackage *const *)b;
    return strcmp(pa->name.data, pb->name.data);
}

static bool lock_write(const char *root_dir, Array *packages, String *out_error) {
    if (packages->len > 1) qsort(packages->items, packages->len, sizeof(void *), compare_packages);
    String out = string_create(NULL);
    string_append_str(&out, "# Generated by Cast. Do not edit.");
    string_append_char(&out, 10);
    for (size_t i = 0; i < packages->len; i++) {
        const PinnedPackage *pkg = (const PinnedPackage *)array_get(packages, i);
        string_append_char(&out, 10);
        string_append_str(&out, "[[package]]");
        string_append_char(&out, 10);
        append_toml_string(&out, "name", pkg->name.data);
        append_toml_string(&out, "source", pkg->source.data);
        if (pkg->version.len > 0) append_toml_string(&out, "version", pkg->version.data);
        append_toml_string(&out, "git", pkg->git.data);
        if (pkg->tag.len > 0) append_toml_string(&out, "tag", pkg->tag.data);
        append_toml_string(&out, "rev", pkg->rev.data);
        append_toml_string(&out, "recipe_hash", pkg->recipe_hash.data);
    }
    String path = string_create(NULL);
    fs_path_join(root_dir, "Cast.lock", &path);
    bool ok = fs_write_file(path.data, out.data);
    if (!ok) string_append_fmt(out_error, "could not write lockfile `%s`", path.data);
    string_free(&path);
    string_free(&out);
    return ok;
}

static void pinned_free(PinnedPackage *pkg) {
    string_free(&pkg->name);
    string_free(&pkg->source);
    string_free(&pkg->version);
    string_free(&pkg->git);
    string_free(&pkg->tag);
    string_free(&pkg->rev);
    string_free(&pkg->recipe_hash);
    string_free(&pkg->checkout_dir);
    string_free(&pkg->identity);
    string_free(&pkg->report_from);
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

static Manifest synthesize_manifest(const char *name, const char *version, const Recipe *recipe, const Manifest *declaring, const char *registry_name) {
    bool is_cpp = strcmp(recipe->lang.data, "cpp") == 0 || strcmp(recipe->lang.data, "CPP") == 0;
    Manifest m = manifest_create_default(name, is_cpp, recipe->target_type.data);
    string_free(&m.package.version);
    m.package.version = string_create(version);
    string_free(&m.package.lang);
    m.package.lang = string_create(recipe->lang.data);
    string_free(&m.package.edition);
    m.package.edition = string_create(recipe->edition.data);
    string_free(&m.build.src_dir);
    m.build.src_dir = string_create(".");
    string_array_free(&m.build.flags);
    m.build.flags = string_array_create();
    for (size_t i = 0; i < recipe->flags.len; i++) {
        string_array_push(&m.build.flags, (const char *)array_get(&recipe->flags, i));
    }
    const PlatformConfig *append = &recipe->platforms[recipe_current_platform()];
    for (size_t i = 0; i < append->flags.len; i++) {
        string_array_push(&m.build.flags, (const char *)array_get(&append->flags, i));
    }
    for (size_t i = 0; i < recipe->defines.len; i++) string_array_push(&m.build.defines, (const char *)array_get(&recipe->defines, i));
    for (size_t i = 0; i < append->defines.len; i++) string_array_push(&m.build.defines, (const char *)array_get(&append->defines, i));
    string_array_free(&m.build.cflags);
    m.build.cflags = string_array_create();
    string_array_free(&m.build.cxxflags);
    m.build.cxxflags = string_array_create();
    string_array_free(&m.build.include_dirs);
    m.build.include_dirs = string_array_create();
    if (recipe->include_dirs.len == 0) {
        string_array_push(&m.build.include_dirs, ".");
    } else {
        for (size_t i = 0; i < recipe->include_dirs.len; i++) {
            string_array_push(&m.build.include_dirs, (const char *)array_get(&recipe->include_dirs, i));
        }
    }
    for (size_t i = 0; i < append->include_dirs.len; i++) {
        string_array_push(&m.build.include_dirs, (const char *)array_get(&append->include_dirs, i));
    }
    string_array_free(&m.build.sources);
    m.build.sources = string_array_create();
    for (size_t i = 0; i < recipe->sources.len; i++) string_array_push(&m.build.sources, (const char *)array_get(&recipe->sources, i));
    string_array_free(&m.build.exclude);
    m.build.exclude = string_array_create();
    for (size_t i = 0; i < recipe->exclude.len; i++) string_array_push(&m.build.exclude, (const char *)array_get(&recipe->exclude, i));
    string_array_free(&m.build.libs);
    m.build.libs = string_array_create();
    for (size_t i = 0; i < recipe->libs.len; i++) string_array_push(&m.build.libs, (const char *)array_get(&recipe->libs, i));
    string_array_free(&m.build.pkg_config);
    m.build.pkg_config = string_array_create();
    for (size_t i = 0; i < recipe->pkg_config.len; i++) string_array_push(&m.build.pkg_config, (const char *)array_get(&recipe->pkg_config, i));
    for (size_t i = 0; i < append->libs.len; i++) string_array_push(&m.build.libs, (const char *)array_get(&append->libs, i));
    for (size_t i = 0; i < append->pkg_config.len; i++) string_array_push(&m.build.pkg_config, (const char *)array_get(&append->pkg_config, i));
    for (size_t i = 0; i < recipe->public_defines.len; i++) string_array_push(&m.build.public_defines, (const char *)array_get(&recipe->public_defines, i));
    for (size_t i = 0; i < append->public_defines.len; i++) string_array_push(&m.build.public_defines, (const char *)array_get(&append->public_defines, i));
    for (size_t i = 0; i < recipe->ldflags.len; i++) string_array_push(&m.build.ldflags, (const char *)array_get(&recipe->ldflags, i));
    for (size_t i = 0; i < append->ldflags.len; i++) string_array_push(&m.build.ldflags, (const char *)array_get(&append->ldflags, i));
    for (size_t i = 0; i < recipe->resources.len; i++) string_array_push(&m.build.resources, (const char *)array_get(&recipe->resources, i));
    for (size_t i = 0; i < append->resources.len; i++) string_array_push(&m.build.resources, (const char *)array_get(&append->resources, i));
    if (recipe->subsystem.len > 0) {
        string_free(&m.build.subsystem);
        m.build.subsystem = string_clone(&recipe->subsystem);
    }
    if (append->subsystem.len > 0) {
        string_free(&m.build.subsystem);
        m.build.subsystem = string_clone(&append->subsystem);
    }
    for (size_t i = 0; i < append->sources.len; i++) string_array_push(&m.build.extra_sources, (const char *)array_get(&append->sources, i));
    string_free(&m.build.generate_file);
    m.build.generate_file = string_clone(&recipe->generate_file);
    for (size_t i = 0; i < recipe->generate_lines.len; i++) string_array_push(&m.build.generate_lines, (const char *)array_get(&recipe->generate_lines, i));
    for (size_t i = 0; i < append->generate_lines.len; i++) string_array_push(&m.build.generate_lines, (const char *)array_get(&append->generate_lines, i));
    if (declaring) {
        for (size_t i = 0; i < declaring->registries.len; i++) {
            const Registry *source = (const Registry *)array_get(&declaring->registries, i);
            Registry *registry = malloc(sizeof(Registry));
            registry->name = string_clone(&source->name);
            registry->url = string_clone(&source->url);
            array_push(&m.registries, registry);
        }
    }
    for (size_t i = 0; i < recipe->depends.len; i++) {
        Dependency *dependency = malloc(sizeof(Dependency));
        dependency->name = string_create((const char *)array_get(&recipe->depends, i));
        dependency->kind = DEP_REGISTRY;
        dependency->path = string_create(NULL);
        dependency->git = string_create(NULL);
        dependency->tag = string_create(NULL);
        dependency->rev = string_create(NULL);
        dependency->version = string_create(NULL);
        dependency->registry = string_create(registry_name ? registry_name : "");
        recipe_init(&dependency->recipe);
        array_push(&m.dependencies, dependency);
    }
    return m;
}

static bool is_library_target(const char *target_type) {
    return strcmp(target_type, "staticlib") == 0 || strcmp(target_type, "dylib") == 0 ||
           strcmp(target_type, "sharedlib") == 0 || strcmp(target_type, "cdylib") == 0 ||
           strcmp(target_type, "dll") == 0;
}

typedef struct {
    String name;
    String identity;
    String desc;
} SeenDependency;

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
} Collect;

static bool collect_manifest(const Manifest *manifest, const char *dir, Collect *collect, String *out_error);

static void lock_mismatch(String *out_error, const char *dep_name, const char *detail) {
    string_append_fmt(out_error, "dependency `%s` does not match Cast.lock: %s, run `cast update`", dep_name, detail);
}

static bool in_stack(const Collect *collect, const char *name) {
    return string_array_contains(&collect->stack_names, name);
}

static bool cycle_error(Collect *collect, const char *name, String *out_error) {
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
static int seen_check(Collect *collect, const char *name, const char *identity, const char *desc, String *out_error) {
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

static PinnedPackage *finish_pinned(Collect *collect, const Manifest *declaring, const Dependency *dep, const char *source, const char *version,
                                    const char *git_url, const char *tag, const char *rev, const char *bare_path,
                                    const Recipe *index_recipe, bool lock_used, const LockEntry *lock_entry,
                                    const char *report_from, String *out_error) {
    String checkout_dir = string_create(NULL);
    if (!ensure_checkout(dep->name.data, bare_path, rev, &checkout_dir, out_error)) {
        string_free(&checkout_dir);
        return NULL;
    }
    const Recipe *recipe = NULL;
    if (dep->recipe.present) {
        recipe = &dep->recipe;
    } else if (index_recipe && index_recipe->present) {
        recipe = index_recipe;
    }

    Manifest manifest;
    String recipe_hash;
    if (recipe) {
        String display_version = string_create(version);
        if (display_version.len == 0 && tag[0] != 0) {
            String prefix = string_create(NULL);
            String tag_version = string_create(NULL);
            if (tag_version_parts(tag, &prefix, &tag_version)) {
                string_free(&display_version);
                display_version = string_clone(&tag_version);
            } else {
                string_free(&display_version);
                display_version = string_create(tag);
            }
            string_free(&prefix);
            string_free(&tag_version);
        }
        if (display_version.len == 0) {
            char short_rev[8];
            memcpy(short_rev, rev, 7);
            short_rev[7] = 0;
            string_free(&display_version);
            display_version = string_create(short_rev);
        }
        manifest = synthesize_manifest(dep->name.data, display_version.data, recipe, declaring, dep->kind == DEP_REGISTRY ? dep->registry.data : NULL);
        string_free(&display_version);
        recipe_hash = recipe_hash_of(recipe);
    } else {
        String manifest_path = string_create(NULL);
        fs_path_join(checkout_dir.data, "Cast.toml", &manifest_path);
        bool has_native = fs_exists(manifest_path.data);
        string_free(&manifest_path);
        if (!has_native) {
            string_append_fmt(out_error, "dependency `%s` has no recipe and no native Cast.toml in its checkout at `%s`: add a recipe to [dependencies.%s] or use an index entry with a recipe",
                              dep->name.data, checkout_dir.data, dep->name.data);
            string_free(&checkout_dir);
            return NULL;
        }
        String loaded_path = string_create(NULL);
        String load_error = string_create(NULL);
        if (!manifest_load_from_dir(checkout_dir.data, &manifest, &loaded_path, &load_error)) {
            string_append_fmt(out_error, "dependency `%s`: %s", dep->name.data, load_error.data);
            string_free(&loaded_path);
            string_free(&load_error);
            string_free(&checkout_dir);
            return NULL;
        }
        string_free(&load_error);
        if (!string_equals(&manifest.package.name, dep->name.data)) {
            string_append_fmt(out_error, "dependency name `%s` does not match package name `%s` in `%s`",
                              dep->name.data, manifest.package.name.data, loaded_path.data);
            string_free(&loaded_path);
            manifest_free(&manifest);
            string_free(&checkout_dir);
            return NULL;
        }
        string_free(&loaded_path);
        Recipe native;
        recipe_init(&native);
        recipe_hash = recipe_hash_of(&native);
        recipe_free(&native);
    }

    if (!is_library_target(manifest.package.target_type.data)) {
        string_append_fmt(out_error, "dependency `%s` has target_type `%s`, expected a library target (staticlib or dylib)",
                          dep->name.data, manifest.package.target_type.data);
        manifest_free(&manifest);
        string_free(&recipe_hash);
        string_free(&checkout_dir);
        return NULL;
    }
    if (collect->mode == REGISTRY_BUILD && lock_used && lock_entry && !string_equals(&recipe_hash, lock_entry->recipe_hash.data)) {
        String detail = string_create(NULL);
        string_append_fmt(&detail, "recipe hash %s in the lock, %s from the current recipe", lock_entry->recipe_hash.data, recipe_hash.data);
        lock_mismatch(out_error, dep->name.data, detail.data);
        string_free(&detail);
        manifest_free(&manifest);
        string_free(&recipe_hash);
        string_free(&checkout_dir);
        return NULL;
    }

    PinnedPackage *pkg = malloc(sizeof(PinnedPackage));
    pkg->name = string_create(dep->name.data);
    pkg->source = string_create(source);
    pkg->version = string_create(version);
    pkg->git = string_create(git_url);
    pkg->tag = string_create(tag);
    pkg->rev = string_create(rev);
    pkg->recipe_hash = recipe_hash;
    pkg->checkout_dir = checkout_dir;
    pkg->identity = string_create(NULL);
    string_append_fmt(&pkg->identity, "%s|%s|%s|%s|%s|%s", source, git_url, version, tag, rev, recipe_hash.data);
    pkg->report_from = string_create(report_from ? report_from : "");
    pkg->manifest = manifest;
    return pkg;
}

static bool lock_matches_entry(const LockEntry *lock_entry, const Index *index, const IndexEntry *entry) {
    return string_equals(&lock_entry->git, index->git.data) && string_equals(&lock_entry->tag, entry->tag.data) &&
           (entry->rev.len == 0 || string_equals(&lock_entry->rev, entry->rev.data));
}

static PinnedPackage *resolve_registry_dependency(Collect *collect, const Manifest *declaring, const Dependency *dep,
                                                  const LockEntry *lock_entry, bool selected, String *out_error) {
    const Registry *registry = manifest_find_registry(declaring, dep->registry.data);
    if (!registry) {
        string_append_fmt(out_error, "dependency `%s` uses registry `%s`, which is not declared in [registries]", dep->name.data, dep->registry.data);
        return NULL;
    }
    String source = string_create(NULL);
    string_append_fmt(&source, "registry+%s", dep->registry.data);

    String index_path = string_create(NULL);
    if (!cache_path("index", registry->name.data, registry->url.data, &index_path, out_error)) {
        string_free(&source);
        string_free(&index_path);
        return NULL;
    }
    bool index_existed = fs_exists(index_path.data);
    String ensured_path = string_create(NULL);
    if (!ensure_index(dep->name.data, registry->name.data, registry->url.data, collect->offline, &ensured_path, out_error)) {
        string_free(&source);
        string_free(&index_path);
        string_free(&ensured_path);
        return NULL;
    }
    string_free(&index_path);
    index_path = ensured_path;

    bool fetched = false;
    if (selected && !collect->offline) {
        if (!fetch_index(dep->name.data, index_path.data, registry->url.data, out_error)) {
            string_free(&source);
            string_free(&index_path);
            return NULL;
        }
        fetched = true;
    }

    Index index;
    String load_error = string_create(NULL);
    if (!index_load(index_path.data, dep->name.data, &index, &load_error)) {
        if (index_existed && !fetched && !collect->offline) {
            string_clear(&load_error);
            if (!fetch_index(dep->name.data, index_path.data, registry->url.data, &load_error) ||
                !index_load(index_path.data, dep->name.data, &index, &load_error)) {
                string_append_str(out_error, load_error.data);
                string_free(&load_error);
                string_free(&source);
                string_free(&index_path);
                return NULL;
            }
            fetched = true;
        } else {
            string_append_str(out_error, load_error.data);
            string_free(&load_error);
            string_free(&source);
            string_free(&index_path);
            return NULL;
        }
    }
    string_free(&load_error);

    bool any_version = dep->version.len == 0;
    bool lock_source_ok = lock_entry && string_equals(&lock_entry->source, source.data);
    int lock_vs_manifest = lock_entry ? version_compare(lock_entry->version.data, dep->version.data) : 2;
    bool lock_version_ok = lock_source_ok && (any_version || lock_vs_manifest == 0 || lock_vs_manifest == 1 ||
                                              (lock_vs_manifest == 2 && string_equals(&lock_entry->version, dep->version.data)));

    String chosen = string_create(NULL);
    String report_from = string_create(NULL);
    bool lock_used = false;
    if (selected) {
        const char *baseline = lock_version_ok ? lock_entry->version.data : dep->version.data;
        string_append_str(&chosen, baseline);
        if (version_parseable(baseline)) {
            for (size_t i = 0; i < index.entries.len; i++) {
                const IndexEntry *entry = (const IndexEntry *)array_get(&index.entries, i);
                if (version_compare(entry->version.data, chosen.data) == 1) {
                    string_clear(&chosen);
                    string_append_str(&chosen, entry->version.data);
                }
            }
        }
        if (any_version && !lock_version_ok) {
            string_clear(&chosen);
            for (size_t i = 0; i < index.entries.len; i++) {
                const IndexEntry *entry = (const IndexEntry *)array_get(&index.entries, i);
                if (chosen.len == 0 || version_compare(entry->version.data, chosen.data) == 1) {
                    string_clear(&chosen);
                    string_append_str(&chosen, entry->version.data);
                }
            }
        }
        if (!string_equals(&chosen, baseline)) string_append_str(&report_from, baseline);
        lock_used = lock_version_ok && string_equals(&chosen, lock_entry->version.data);
    } else if (lock_entry && collect->mode == REGISTRY_BUILD) {
        if (!lock_version_ok) {
            String detail = string_create(NULL);
            string_append_fmt(&detail, "lock has %s %s, manifest asks for version %s from registry `%s`",
                              lock_entry->source.data, lock_entry->version.data, dep->version.data, dep->registry.data);
            lock_mismatch(out_error, dep->name.data, detail.data);
            string_free(&detail);
            string_free(&chosen);
            string_free(&report_from);
            string_free(&source);
            string_free(&index_path);
            index_free(&index);
            return NULL;
        }
        string_append_str(&chosen, lock_entry->version.data);
        lock_used = true;
    } else if (lock_version_ok && index_find(&index, lock_entry->version.data)) {
        const IndexEntry *entry = index_find(&index, lock_entry->version.data);
        if (lock_matches_entry(lock_entry, &index, entry)) {
            string_append_str(&chosen, lock_entry->version.data);
            lock_used = true;
        } else {
            string_append_str(&chosen, dep->version.data);
        }
    } else if (any_version) {
        for (size_t i = 0; i < index.entries.len; i++) {
            const IndexEntry *entry = (const IndexEntry *)array_get(&index.entries, i);
            if (chosen.len == 0 || version_compare(entry->version.data, chosen.data) == 1) {
                string_clear(&chosen);
                string_append_str(&chosen, entry->version.data);
            }
        }
    } else {
        string_append_str(&chosen, dep->version.data);
    }

    const IndexEntry *entry = index_find(&index, chosen.data);
    if (!entry && index_existed && !fetched && !collect->offline) {
        Index refreshed;
        String refresh_error = string_create(NULL);
        if (fetch_index(dep->name.data, index_path.data, registry->url.data, &refresh_error) &&
            index_load(index_path.data, dep->name.data, &refreshed, &refresh_error)) {
            index_free(&index);
            index = refreshed;
            entry = index_find(&index, chosen.data);
            fetched = true;
        }
        string_free(&refresh_error);
    }
    if (!entry) {
        if (lock_used) {
            String detail = string_create(NULL);
            string_append_fmt(&detail, "locked version %s is not in registry `%s`", chosen.data, dep->registry.data);
            lock_mismatch(out_error, dep->name.data, detail.data);
            string_free(&detail);
        } else {
            string_append_fmt(out_error, "dependency `%s` version %s is not in registry `%s` index at `%s`",
                              dep->name.data, chosen.data, dep->registry.data, index_path.data);
        }
        string_free(&chosen);
        string_free(&report_from);
        string_free(&source);
        string_free(&index_path);
        index_free(&index);
        return NULL;
    }
    if (lock_used && !selected && !lock_matches_entry(lock_entry, &index, entry)) {
        String detail = string_create(NULL);
        string_append_fmt(&detail, "lock pins %s tag %s rev %s, index pins %s tag %s rev %s",
                          lock_entry->git.data, lock_entry->tag.len > 0 ? lock_entry->tag.data : "none", lock_entry->rev.data,
                          index.git.data, entry->tag.len > 0 ? entry->tag.data : "none",
                          entry->rev.len > 0 ? entry->rev.data : "none");
        lock_mismatch(out_error, dep->name.data, detail.data);
        string_free(&detail);
        string_free(&chosen);
        string_free(&report_from);
        string_free(&source);
        string_free(&index_path);
        index_free(&index);
        return NULL;
    }

    String git_url = string_clone(&index.git);
    String tag = string_clone(&entry->tag);
    String rev = string_clone(&entry->rev);
    Recipe index_recipe;
    recipe_clone(&entry->recipe, &index_recipe);
    index_free(&index);
    string_free(&index_path);

    String bare_path = string_create(NULL);
    PinnedPackage *pkg = NULL;
    bool bare_ok = ensure_bare(dep->name.data, git_url.data, collect->offline, &bare_path, out_error);
    if (bare_ok && selected && !collect->offline) {
        bare_ok = fetch_bare(dep->name.data, bare_path.data, git_url.data, out_error);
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
        bool resolved_ok = resolve_rev_with_fetch(dep->name.data, bare_path.data, git_url.data, spec.data,
                                                  collect->offline, &resolved, &fetch_error);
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
        } else if (lock_used && !selected && !string_equals(&resolved, lock_entry->rev.data)) {
            String detail = string_create(NULL);
            string_append_fmt(&detail, "lock pins rev %s, but tag `%s` now resolves to rev %s",
                              lock_entry->rev.data, tag.data, resolved.data);
            lock_mismatch(out_error, dep->name.data, detail.data);
            string_free(&detail);
        } else {
            pkg = finish_pinned(collect, declaring, dep, source.data, chosen.data, git_url.data, tag.data, resolved.data,
                                bare_path.data, &index_recipe, lock_used, lock_entry, report_from.data, out_error);
        }
        string_free(&resolved);
        string_free(&fetch_error);
    }
    string_free(&bare_path);
    recipe_free(&index_recipe);
    string_free(&git_url);
    string_free(&tag);
    string_free(&rev);
    string_free(&chosen);
    string_free(&report_from);
    string_free(&source);
    return pkg;
}

static bool tag_lock_ok(const Dependency *dep, const LockEntry *lock_entry) {
    if (!lock_entry || !string_equals(&lock_entry->source, "git")) return false;
    if (!string_equals(&lock_entry->git, dep->git.data)) return false;
    if (lock_entry->tag.len == 0) return false;
    if (string_equals(&lock_entry->tag, dep->tag.data)) return true;
    String lock_prefix = string_create(NULL);
    String lock_version = string_create(NULL);
    String dep_prefix = string_create(NULL);
    String dep_version = string_create(NULL);
    bool ok = tag_version_parts(lock_entry->tag.data, &lock_prefix, &lock_version) &&
              tag_version_parts(dep->tag.data, &dep_prefix, &dep_version) &&
              string_equals(&lock_prefix, dep_prefix.data) &&
              version_compare(lock_version.data, dep_version.data) >= 0 &&
              version_compare(lock_version.data, dep_version.data) != 2;
    string_free(&lock_prefix);
    string_free(&lock_version);
    string_free(&dep_prefix);
    string_free(&dep_version);
    return ok;
}

static PinnedPackage *resolve_git_dependency(Collect *collect, const Dependency *dep,
                                             const LockEntry *lock_entry, bool selected, String *out_error) {
    String bare_path = string_create(NULL);
    if (!ensure_bare(dep->name.data, dep->git.data, collect->offline, &bare_path, out_error)) {
        string_free(&bare_path);
        return NULL;
    }
    String target_tag = string_create(NULL);
    String target_spec = string_create(NULL);
    String expected_rev = string_create(NULL);
    String report_from = string_create(NULL);
    bool lock_used = false;

    if (dep->rev.len > 0) {
        string_append_str(&target_spec, dep->rev.data);
        bool lock_ok = lock_entry && string_equals(&lock_entry->source, "git") &&
                       string_equals(&lock_entry->git, dep->git.data) && lock_entry->tag.len == 0 &&
                       strncmp(lock_entry->rev.data, dep->rev.data, dep->rev.len) == 0;
        if (lock_entry && collect->mode == REGISTRY_BUILD && !lock_ok) {
            String detail = string_create(NULL);
            string_append_fmt(&detail, "lock pins %s rev %s, manifest asks for git `%s` rev %s",
                              lock_entry->git.data, lock_entry->rev.data, dep->git.data, dep->rev.data);
            lock_mismatch(out_error, dep->name.data, detail.data);
            string_free(&detail);
            string_free(&bare_path);
            string_free(&target_tag);
            string_free(&target_spec);
            string_free(&expected_rev);
            string_free(&report_from);
            return NULL;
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
            if (tag_version_parts(baseline, &baseline_prefix, &baseline_version)) {
                if (!collect->offline) {
                    String fetch_error = string_create(NULL);
                    bool fetched = fetch_bare(dep->name.data, bare_path.data, dep->git.data, &fetch_error);
                    if (!fetched) {
                        string_append_str(out_error, fetch_error.data);
                        string_free(&fetch_error);
                        string_free(&baseline_prefix);
                        string_free(&baseline_version);
                        string_free(&bare_path);
                        string_free(&target_tag);
                        string_free(&target_spec);
                        string_free(&expected_rev);
                        string_free(&report_from);
                        return NULL;
                    }
                    string_free(&fetch_error);
                }
                Array tags;
                if (list_tags(bare_path.data, &tags)) {
                    String best_version = string_clone(&baseline_version);
                    for (size_t i = 0; i < tags.len; i++) {
                        const char *tag = (const char *)array_get(&tags, i);
                        String prefix = string_create(NULL);
                        String version = string_create(NULL);
                        if (tag_version_parts(tag, &prefix, &version) && string_equals(&prefix, baseline_prefix.data) &&
                            version_compare(version.data, best_version.data) == 1) {
                            string_clear(&target_tag);
                            string_append_str(&target_tag, tag);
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
                String detail = string_create(NULL);
                string_append_fmt(&detail, "lock pins %s tag %s, manifest asks for git `%s` tag %s",
                                  lock_entry->git.data, lock_entry->tag.data, dep->git.data, dep->tag.data);
                lock_mismatch(out_error, dep->name.data, detail.data);
                string_free(&detail);
                string_free(&bare_path);
                string_free(&target_tag);
                string_free(&target_spec);
                string_free(&expected_rev);
                string_free(&report_from);
                return NULL;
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
    bool resolved_ok = resolve_rev_with_fetch(dep->name.data, bare_path.data, dep->git.data, target_spec.data,
                                              collect->offline, &resolved, &fetch_error);
    PinnedPackage *pkg = NULL;
    if (!resolved_ok) {
        if (dep->tag.len > 0) {
            string_append_fmt(out_error, "dependency `%s`: tag `%s` not found in `%s`", dep->name.data, target_tag.data, dep->git.data);
        } else {
            string_append_fmt(out_error, "dependency `%s`: rev `%s` not found in `%s`", dep->name.data, dep->rev.data, dep->git.data);
        }
        if (fetch_error.len > 0) string_append_fmt(out_error, " (%s)", fetch_error.data);
    } else if (expected_rev.len > 0 && !string_equals(&resolved, expected_rev.data)) {
        String detail = string_create(NULL);
        string_append_fmt(&detail, "lock pins rev %s, but `%s` now resolves to rev %s", expected_rev.data,
                          target_tag.len > 0 ? target_tag.data : dep->rev.data, resolved.data);
        lock_mismatch(out_error, dep->name.data, detail.data);
        string_free(&detail);
    } else {
        pkg = finish_pinned(collect, NULL, dep, "git", "", dep->git.data, target_tag.data, resolved.data,
                            bare_path.data, NULL, lock_used, lock_entry, report_from.data, out_error);
    }
    string_free(&resolved);
    string_free(&fetch_error);
    string_free(&bare_path);
    string_free(&target_tag);
    string_free(&target_spec);
    string_free(&expected_rev);
    string_free(&report_from);
    return pkg;
}

static PinnedPackage *resolve_pinned(Collect *collect, const Manifest *declaring, const Dependency *dep, String *out_error) {
    const LockEntry *lock_entry = lock_find(&collect->lock_entries, dep->name.data);
    if (collect->mode == REGISTRY_BUILD && collect->lock_exists && !lock_entry) {
        lock_mismatch(out_error, dep->name.data, "the lock has no entry for it");
        return NULL;
    }
    bool selected = collect->mode == REGISTRY_UPDATE &&
                    (!collect->update_name || strcmp(collect->update_name, dep->name.data) == 0);
    if (dep->kind == DEP_REGISTRY) {
        return resolve_registry_dependency(collect, declaring, dep, lock_entry, selected, out_error);
    }
    return resolve_git_dependency(collect, dep, lock_entry, selected, out_error);
}

static bool collect_path_dependency(Collect *collect, const Dependency *dep, const char *dir, String *out_error) {
    String dep_dir = string_create(NULL);
    if (fs_path_is_absolute(dep->path.data)) {
        string_append_str(&dep_dir, dep->path.data);
    } else {
        fs_path_join(dir, dep->path.data, &dep_dir);
    }
    String canonical = string_create(NULL);
    if (!fs_canonical_path(dep_dir.data, &canonical)) {
        string_append_fmt(out_error, "dependency `%s` path `%s` does not exist", dep->name.data, dep_dir.data);
        string_free(&dep_dir);
        string_free(&canonical);
        return false;
    }
    string_free(&dep_dir);
    String identity = string_create(NULL);
    string_append_fmt(&identity, "path|%s", canonical.data);
    String desc = string_create(NULL);
    string_append_fmt(&desc, "path `%s`", canonical.data);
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
        string_free(&manifest_path);
        string_free(&load_error);
        string_free(&canonical);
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
    if (!is_library_target(dep_manifest.package.target_type.data)) {
        string_append_fmt(out_error, "dependency `%s` has target_type `%s`, expected a library target (staticlib or dylib)",
                          dep->name.data, dep_manifest.package.target_type.data);
        manifest_free(&dep_manifest);
        string_free(&canonical);
        return false;
    }
    string_array_push(&collect->stack_names, dep->name.data);
    bool ok = collect_manifest(&dep_manifest, canonical.data, collect, out_error);
    free(array_get(&collect->stack_names, collect->stack_names.len - 1));
    collect->stack_names.len--;
    manifest_free(&dep_manifest);
    string_free(&canonical);
    return ok;
}

static bool collect_manifest(const Manifest *manifest, const char *dir, Collect *collect, String *out_error) {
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
        free(array_get(&collect->stack_names, collect->stack_names.len - 1));
        collect->stack_names.len--;
        if (!ok) return false;
    }
    return true;
}

static String package_display(const char *version, const char *tag, const char *rev) {
    if (version[0] != 0) return string_create(version);
    if (tag[0] != 0) return string_create(tag);
    char short_rev[8];
    memcpy(short_rev, rev, 7);
    short_rev[7] = 0;
    return string_create(short_rev);
}

bool registry_collect(const Manifest *root, const char *root_dir, bool offline, RegistryMode mode,
                      const char *update_name, RegistryResolution *out_resolution,
                      Array *out_changes, String *out_error) {
    out_resolution->packages = array_create(4);
    *out_changes = string_array_create();

    Collect collect;
    collect.root_dir = root_dir;
    collect.offline = offline;
    collect.mode = mode;
    collect.update_name = update_name;
    collect.packages = &out_resolution->packages;
    collect.seen = array_create(8);
    collect.stack_names = string_array_create();
    collect.update_found = false;
    if (!lock_load(root_dir, &collect.lock_entries, &collect.lock_exists, out_error)) {
        array_free(&collect.seen);
        string_array_free(&collect.stack_names);
        registry_resolution_free(out_resolution);
        out_resolution->packages = array_create(0);
        return false;
    }

    String root_identity = string_create(NULL);
    string_append_fmt(&root_identity, "root|%s", root_dir);
    seen_check(&collect, root->package.name.data, root_identity.data, "the root package", out_error);
    string_free(&root_identity);
    string_array_push(&collect.stack_names, root->package.name.data);

    bool ok = collect_manifest(root, root_dir, &collect, out_error);

    if (ok && mode == REGISTRY_UPDATE && update_name && !collect.update_found) {
        string_append_fmt(out_error, "dependency `%s` not found in the dependency graph", update_name);
        ok = false;
    }
    if (ok && mode == REGISTRY_BUILD && collect.lock_exists) {
        for (size_t i = 0; ok && i < collect.lock_entries.len; i++) {
            const LockEntry *entry = (const LockEntry *)array_get(&collect.lock_entries, i);
            if (!registry_find(out_resolution, entry->name.data)) {
                String detail = string_create(NULL);
                string_append_fmt(&detail, "the lock also pins `%s`, which is no longer a dependency", entry->name.data);
                lock_mismatch(out_error, entry->name.data, detail.data);
                string_free(&detail);
                ok = false;
            }
        }
    }
    if (ok && mode == REGISTRY_BUILD && !collect.lock_exists && out_resolution->packages.len > 0) {
        ok = lock_write(root_dir, &out_resolution->packages, out_error);
    }
    if (ok && mode == REGISTRY_UPDATE) {
        if (out_resolution->packages.len > 1) {
            qsort(out_resolution->packages.items, out_resolution->packages.len, sizeof(void *), compare_packages);
        }
        for (size_t i = 0; i < out_resolution->packages.len; i++) {
            const PinnedPackage *pkg = (const PinnedPackage *)array_get(&out_resolution->packages, i);
            String display = package_display(pkg->version.data, pkg->tag.data, pkg->rev.data);
            const LockEntry *old = lock_find(&collect.lock_entries, pkg->name.data);
            bool changed = false;
            String from = string_create(NULL);
            if (pkg->report_from.len > 0 && !string_equals(&pkg->report_from, display.data)) {
                changed = true;
                string_append_str(&from, pkg->report_from.data);
            } else if (old && (!string_equals(&old->source, pkg->source.data) || !string_equals(&old->git, pkg->git.data) ||
                               !string_equals(&old->version, pkg->version.data) || !string_equals(&old->tag, pkg->tag.data) ||
                               !string_equals(&old->rev, pkg->rev.data) || !string_equals(&old->recipe_hash, pkg->recipe_hash.data))) {
                changed = true;
                String old_display = package_display(old->version.data, old->tag.data, old->rev.data);
                string_append_str(&from, old_display.data);
                string_free(&old_display);
            }
            if (changed) {
                String line = string_create(NULL);
                string_append_fmt(&line, "Updating %s %s -> %s", pkg->name.data, from.data, display.data);
                string_array_push(out_changes, line.data);
                string_free(&line);
            }
            string_free(&from);
            string_free(&display);
        }
        for (size_t i = 0; i < collect.lock_entries.len; i++) {
            const LockEntry *old = (const LockEntry *)array_get(&collect.lock_entries, i);
            if (!registry_find(out_resolution, old->name.data)) {
                String display = package_display(old->version.data, old->tag.data, old->rev.data);
                String line = string_create(NULL);
                string_append_fmt(&line, "Removing %s %s", old->name.data, display.data);
                string_array_push(out_changes, line.data);
                string_free(&line);
                string_free(&display);
            }
        }
        if (out_resolution->packages.len > 0) {
            ok = lock_write(root_dir, &out_resolution->packages, out_error);
        } else if (collect.lock_exists) {
            String path = string_create(NULL);
            fs_path_join(root_dir, "Cast.lock", &path);
            if (remove(path.data) != 0) {
                string_append_fmt(out_error, "could not remove stale lockfile `%s`", path.data);
                ok = false;
            }
            string_free(&path);
        }
    }

    string_array_free(&collect.stack_names);
    for (size_t i = 0; i < collect.seen.len; i++) {
        SeenDependency *seen = (SeenDependency *)array_get(&collect.seen, i);
        string_free(&seen->name);
        string_free(&seen->identity);
        string_free(&seen->desc);
        free(seen);
    }
    array_free(&collect.seen);
    for (size_t i = 0; i < collect.lock_entries.len; i++) {
        lock_entry_free((LockEntry *)array_get(&collect.lock_entries, i));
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
