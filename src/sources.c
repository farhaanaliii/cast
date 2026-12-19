#include "sources.h"
#include "fs.h"
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

static const char *source_exts[] = { "cpp", "cxx", "cc", "c", "c++" };

static bool has_source_extension(const char *path) {
    String ext = string_create(NULL);
    fs_path_extension(path, &ext);
    for (size_t i = 0; i < ext.len; i++) {
        ext.data[i] = (char)tolower((unsigned char)ext.data[i]);
    }
    bool known = false;
    for (size_t i = 0; i < sizeof(source_exts) / sizeof(source_exts[0]); i++) {
        if (strcmp(ext.data, source_exts[i]) == 0) known = true;
    }
    string_free(&ext);
    return known;
}

/* Normalize a manifest-relative path: forward slashes, no leading
 * "./", no trailing slash, no duplicate slashes. Returns false for
 * absolute paths, ".." components, and empty paths. */
static bool normalize_relative(const char *entry, String *out) {
    string_clear(out);
    if (!entry || entry[0] == '\0') return false;
    if (fs_path_is_absolute(entry)) return false;
    if (isalpha((unsigned char)entry[0]) && entry[1] == ':') return false;

    const char *p = entry;
    while (*p) {
        while (*p == '/' || *p == '\\') p++;
        if (!*p) break;
        const char *start = p;
        while (*p && *p != '/' && *p != '\\') p++;
        size_t len = (size_t)(p - start);
        if (len == 2 && start[0] == '.' && start[1] == '.') return false;
        if (len == 1 && start[0] == '.') continue;
        if (out->len > 0) string_append_char(out, '/');
        for (size_t i = 0; i < len; i++) string_append_char(out, start[i]);
    }
    return out->len > 0;
}

static bool normalize_entries(const Array *entries, const char *key, Array *out, String *out_error) {
    for (size_t i = 0; i < entries->len; i++) {
        const char *entry = (const char *)array_get(entries, i);
        String normalized = string_create(NULL);
        if (!normalize_relative(entry, &normalized)) {
            string_append_fmt(out_error, "invalid `%s` entry `%s` in [build]: expected a relative path inside the project, without `..`", key, entry);
            string_free(&normalized);
            return false;
        }
        if (string_array_contains(out, normalized.data)) {
            string_append_fmt(out_error, "duplicate `%s` entry `%s` in [build]", key, normalized.data);
            string_free(&normalized);
            return false;
        }
        string_array_push(out, normalized.data);
        string_free(&normalized);
    }
    return true;
}

static bool resolve_exact(const Manifest *manifest, const char *project_dir, bool release, Array *out_sources, String *out_error) {
    Array entries = string_array_create();
    if (!normalize_entries(&manifest->build.sources, "sources", &entries, out_error)) {
        string_array_free(&entries);
        return false;
    }
    for (size_t i = 0; i < entries.len; i++) {
        const char *rel = (const char *)array_get(&entries, i);
        if (!has_source_extension(rel)) {
            string_append_fmt(out_error, "invalid `sources` entry `%s` in [build]: not a C/C++ source file", rel);
            string_array_free(&entries);
            return false;
        }
        String generated = string_create(NULL);
        bool is_generated = manifest->build.generate_file.len > 0 &&
            normalize_relative(manifest->build.generate_file.data, &generated) &&
            strcmp(generated.data, rel) == 0;
        string_free(&generated);
        String full = string_create(NULL);
        fs_path_join(project_dir, rel, &full);
        if (is_generated && fs_is_file(full.data)) {
            string_append_fmt(out_error, "generated source `%s` listed in [build] `sources` also exists in the tree, refusing to shadow it", rel);
            string_free(&full);
            string_array_free(&entries);
            return false;
        }
        if (is_generated) {
            String generated_dir = string_create(NULL);
            fs_path_join(project_dir, manifest->build.target_dir.data, &generated_dir);
            String profile_dir = string_create(NULL);
            fs_path_join(generated_dir.data, release ? "release" : "debug", &profile_dir);
            String generated_root = string_create(NULL);
            fs_path_join(profile_dir.data, "generated", &generated_root);
            string_free(&full);
            full = string_create(NULL);
            fs_path_join(generated_root.data, rel, &full);
            string_free(&generated_dir);
            string_free(&profile_dir);
            string_free(&generated_root);
        } else if (!fs_is_file(full.data)) {
            string_append_fmt(out_error, "source file `%s` listed in [build] `sources` does not exist", rel);
            string_free(&full);
            string_array_free(&entries);
            return false;
        }
        string_array_push(out_sources, full.data);
        string_free(&full);
    }
    string_array_free(&entries);
    array_sort_strings(out_sources);
    return true;
}

static bool path_excluded(const char *rel, const Array *excludes, bool *matched) {
    for (size_t i = 0; i < excludes->len; i++) {
        const char *entry = (const char *)array_get(excludes, i);
        size_t len = strlen(entry);
        if (strcmp(rel, entry) == 0 || (strncmp(rel, entry, len) == 0 && rel[len] == '/')) {
            matched[i] = true;
            return true;
        }
    }
    return false;
}

static bool resolve_discovery(const Manifest *manifest, const char *project_dir, Array *out_sources, String *out_error) {
    String src_dir = string_create(NULL);
    fs_path_join(project_dir, manifest->build.src_dir.data, &src_dir);
    if (!fs_is_dir(src_dir.data)) {
        string_append_fmt(out_error, "source directory `%s` does not exist", src_dir.data);
        string_free(&src_dir);
        return false;
    }

    Array excludes = string_array_create();
    if (!normalize_entries(&manifest->build.exclude, "exclude", &excludes, out_error)) {
        string_array_free(&excludes);
        string_free(&src_dir);
        return false;
    }
    bool *matched = calloc(excludes.len > 0 ? excludes.len : 1, sizeof(bool));

    Array discovered = fs_walk_dir(src_dir.data, source_exts, sizeof(source_exts) / sizeof(source_exts[0]));
    for (size_t i = 0; i < discovered.len; i++) {
        const char *full = (const char *)array_get(&discovered, i);
        const char *sub = full;
        if (strncmp(full, src_dir.data, src_dir.len) == 0) {
            sub = full + src_dir.len;
            while (*sub == '/' || *sub == '\\') sub++;
        }
        String rel = string_create(NULL);
        string_append_fmt(&rel, "%s/%s", manifest->build.src_dir.data, sub);
        String normalized = string_create(NULL);
        if (!normalize_relative(rel.data, &normalized)) {
            /* src_dir outside the project: match exclude against the
             * path under src_dir instead. */
            normalize_relative(sub, &normalized);
        }
        string_free(&rel);
        if (!path_excluded(normalized.data, &excludes, matched)) {
            string_array_push(out_sources, full);
        }
        string_free(&normalized);
    }
    string_array_free(&discovered);

    for (size_t i = 0; i < excludes.len; i++) {
        if (!matched[i]) {
            string_append_fmt(out_error, "`exclude` entry `%s` in [build] matches no source file", (const char *)array_get(&excludes, i));
            free(matched);
            string_array_free(&excludes);
            string_free(&src_dir);
            return false;
        }
    }
    free(matched);
    string_array_free(&excludes);

    if (out_sources->len == 0) {
        string_append_fmt(out_error, "no C/C++ source files found in `%s`", src_dir.data);
        string_free(&src_dir);
        return false;
    }
    string_free(&src_dir);
    array_sort_strings(out_sources);
    return true;
}

bool sources_resolve(const Manifest *manifest, const char *project_dir, bool release, Array *out_sources, String *out_error) {
    *out_sources = string_array_create();
    bool ok = manifest->build.sources.len > 0
        ? resolve_exact(manifest, project_dir, release, out_sources, out_error)
        : resolve_discovery(manifest, project_dir, out_sources, out_error);
    if (!ok) {
        string_array_free(out_sources);
        *out_sources = string_array_create();
        return false;
    }
    /* Platform-appended sources join either selection mode. */
    Array entries = string_array_create();
    if (!normalize_entries(&manifest->build.extra_sources, "sources", &entries, out_error)) {
        string_array_free(&entries);
        string_array_free(out_sources);
        *out_sources = string_array_create();
        return false;
    }
    for (size_t i = 0; i < entries.len; i++) {
        const char *rel = (const char *)array_get(&entries, i);
        if (!has_source_extension(rel)) {
            string_append_fmt(out_error, "invalid platform `sources` entry `%s`: not a C/C++ source file", rel);
            string_array_free(&entries);
            string_array_free(out_sources);
            *out_sources = string_array_create();
            return false;
        }
        String full = string_create(NULL);
        fs_path_join(project_dir, rel, &full);
        if (!fs_is_file(full.data)) {
            string_append_fmt(out_error, "platform source file `%s` does not exist", rel);
            string_free(&full);
            string_array_free(&entries);
            string_array_free(out_sources);
            *out_sources = string_array_create();
            return false;
        }
        if (string_array_contains(out_sources, full.data)) {
            string_append_fmt(out_error, "duplicate source file `%s` from platform appends", rel);
            string_free(&full);
            string_array_free(&entries);
            string_array_free(out_sources);
            *out_sources = string_array_create();
            return false;
        }
        string_array_push(out_sources, full.data);
        string_free(&full);
    }
    string_array_free(&entries);
    array_sort_strings(out_sources);
    return true;
}
