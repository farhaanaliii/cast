#include "fs.h"
#include "fs_internal.h"
#include "str.h"
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <dirent.h>
#include <unistd.h>
#include <ctype.h>
#ifndef _WIN32
#include <limits.h>
#endif

bool cast_fs_path_is_sep(char c) {
    return c == '/' || c == '\\';
}

bool fs_target_dir_unsafe(const char *target) {
    return !target || target[0] == '\0' || strcmp(target, ".") == 0 ||
           strcmp(target, "/") == 0 || strstr(target, "..") != NULL ||
           target[0] == '/' || target[0] == '\\';
}

void fs_path_join(const char *base, const char *child, String *out_path) {
    string_clear(out_path);
    if (!base || strlen(base) == 0) {
        string_append_str(out_path, child);
        return;
    }
    if (!child || strlen(child) == 0) {
        string_append_str(out_path, base);
        return;
    }

    string_append_str(out_path, base);
    char last = out_path->data[out_path->len - 1];
    if (!cast_fs_path_is_sep(last)) {
        string_append_char(out_path, '/');
    }
    if (cast_fs_path_is_sep(child[0])) {
        string_append_str(out_path, child + 1);
    } else {
        string_append_str(out_path, child);
    }
}

void fs_path_generated_dir(const char *project_dir, const char *target_dir, bool release, String *out_path) {
    String profile_dir = string_create(NULL);
    fs_path_join(project_dir, target_dir, &profile_dir);
    String target = string_create(NULL);
    fs_path_join(profile_dir.data, release ? "release" : "debug", &target);
    string_free(&profile_dir);
    fs_path_join(target.data, "generated", out_path);
    string_free(&target);
}

bool fs_ensure_parent_dir(const char *path, const char *kind, String *out_error) {
    String parent = string_create(NULL);
    bool ok = true;
    if (fs_path_parent(path, &parent)) {
        String reason = string_create(NULL);
        if (!fs_mkdir_p_error(parent.data, &reason)) {
            string_append_fmt(out_error, "could not create %s directory %s", kind, reason.data);
            ok = false;
        }
        string_free(&reason);
    }
    string_free(&parent);
    return ok;
}

bool fs_path_parent(const char *path, String *out_parent) {
    string_clear(out_parent);
    if (!path) return false;
    const char *slash = strrchr(path, '/');
    const char *backslash = strrchr(path, '\\');
    const char *cut = slash > backslash ? slash : backslash;
    if (!cut || cut == path) return false;
    string_append_fmt(out_parent, "%.*s", (int)(cut - path), path);
    return true;
}

void fs_path_basename(const char *path, String *out_base) {
    string_clear(out_base);
    if (!path) return;
    String parent = string_create(NULL);
    if (fs_path_parent(path, &parent)) {
        string_append_str(out_base, path + parent.len + 1);
    } else {
        string_append_str(out_base, path);
    }
    string_free(&parent);
}

void fs_path_file_stem(const char *path, String *out_stem) {
    String base = string_create(NULL);
    fs_path_basename(path, &base);

    char *dot = strrchr(base.data, '.');
    if (dot && dot != base.data) {
        *dot = '\0';
        base.len = strlen(base.data);
    }

    string_clear(out_stem);
    string_append_str(out_stem, base.data);
    string_free(&base);
}

void fs_path_extension(const char *path, String *out_ext) {
    string_clear(out_ext);
    if (!path) return;
    const char *dot = strrchr(path, '.');
    if (dot && dot != path) {
        string_append_str(out_ext, dot + 1);
    }
}

static void walk_dir_recursive(const char *dir_path, const char **ext_filter, size_t ext_count, Array *out_files) {
    DIR *dir = opendir(dir_path);
    if (!dir) return;

    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) {
            continue;
        }

        String child_path = string_create(NULL);
        fs_path_join(dir_path, entry->d_name, &child_path);

        struct stat st;
        if (lstat(child_path.data, &st) != 0) {
            string_free(&child_path);
            continue;
        }

        if (S_ISDIR(st.st_mode) && !S_ISLNK(st.st_mode)) {
            walk_dir_recursive(child_path.data, ext_filter, ext_count, out_files);
        } else if (S_ISREG(st.st_mode)) {
            if (ext_count == 0) {
                string_array_push(out_files, child_path.data);
            } else {
                String ext = string_create(NULL);
                fs_path_extension(child_path.data, &ext);

                string_to_lower(&ext);

                for (size_t i = 0; i < ext_count; i++) {
                    if (strcmp(ext.data, ext_filter[i]) == 0) {
                        string_array_push(out_files, child_path.data);
                        break;
                    }
                }
                string_free(&ext);
            }
        }

        string_free(&child_path);
    }

    closedir(dir);
}

Array fs_walk_dir(const char *dir_path, const char **ext_filter, size_t ext_count) {
    Array files = string_array_create();
    if (!fs_exists(dir_path)) return files;
    walk_dir_recursive(dir_path, ext_filter, ext_count, &files);
    array_sort_strings(&files);
    return files;
}

bool fs_which(const char *binary_name, String *out_path) {
    string_clear(out_path);
    if (!binary_name) return false;

    if (strchr(binary_name, '/') || strchr(binary_name, '\\')) {
        if (access(binary_name, X_OK) == 0) {
            string_append_str(out_path, binary_name);
            return true;
        }
        return false;
    }

    const char *path_env = getenv("PATH");
    if (!path_env) return false;

    char *path_copy = strdup(path_env);
    if (!path_copy) return false;

#ifdef _WIN32
    const char *delim = ";";
#else
    const char *delim = ":";
#endif
    char *saveptr = NULL;
    char *dir = strtok_r(path_copy, delim, &saveptr);

    while (dir != NULL) {
#ifdef _WIN32
        const char *suffixes[] = { "", ".exe" };
#else
        const char *suffixes[] = { "" };
#endif
        for (size_t i = 0; i < sizeof(suffixes) / sizeof(suffixes[0]); i++) {
            String name = string_create(NULL);
            string_append_fmt(&name, "%s%s", binary_name, suffixes[i]);

            String test_path = string_create(NULL);
            fs_path_join(dir, name.data, &test_path);
            string_free(&name);

            if (access(test_path.data, X_OK) == 0 && fs_is_file(test_path.data)) {
                string_append_str(out_path, test_path.data);
                string_free(&test_path);
                free(path_copy);
                return true;
            }

            string_free(&test_path);
        }

        dir = strtok_r(NULL, delim, &saveptr);
    }

    free(path_copy);
    return false;
}

bool fs_canonical_path(const char *path, String *out_path) {
    string_clear(out_path);
    if (!path || !fs_exists(path)) return false;
#ifdef _WIN32
    char *resolved = _fullpath(NULL, path, 0);
#else
    char *resolved = realpath(path, NULL);
#endif
    if (!resolved) return false;
    string_append_str(out_path, resolved);
    free(resolved);
    return true;
}

bool fs_path_is_absolute(const char *path) {
    if (!path || path[0] == '\0') return false;
    if (cast_fs_path_is_sep(path[0])) return true;
    return isalpha((unsigned char)path[0]) && path[1] == ':' && cast_fs_path_is_sep(path[2]);
}

/* Split an absolute path into root identity plus components.
 * Root is "C:" for a drive, "//server/share" for UNC, "" for POSIX.
 * "." components drop out and ".." pops, as canonical paths carry
 * neither but joined paths can. */
static bool split_absolute_path(const char *path, String *out_root, Array *out_components) {
    string_clear(out_root);
    *out_components = string_array_create();
    if (!path || !fs_path_is_absolute(path)) return false;

    String normalized = string_create(path);
    string_replace_char(&normalized, '\\', '/');
    const char *p = normalized.data;

    if (p[0] == '/' && p[1] == '/') {
        /* UNC: server and share form the root. */
        const char *server = p + 2;
        const char *share = strchr(server, '/');
        if (!share || share == server || share[1] == '\0') {
            string_free(&normalized);
            return false;
        }
        const char *rest = strchr(share + 1, '/');
        string_append_str(out_root, "//");
        string_append_fmt(out_root, "%.*s", (int)((rest ? rest : normalized.data + normalized.len) - server), server);
        p = rest ? rest + 1 : normalized.data + normalized.len;
    } else if (isalpha((unsigned char)p[0]) && p[1] == ':') {
        string_append_fmt(out_root, "%c:", p[0]);
        p += 2;
        while (*p == '/') p++;
    } else {
        while (*p == '/') p++;
    }

    while (*p) {
        const char *slash = strchr(p, '/');
        size_t len = slash ? (size_t)(slash - p) : strlen(p);
        if (len == 1 && p[0] == '.') {
            /* skip */
        } else if (len == 2 && p[0] == '.' && p[1] == '.') {
            if (out_components->len > 0) {
                free(array_get(out_components, out_components->len - 1));
                out_components->len--;
            }
        } else if (len > 0) {
            String component = string_create(NULL);
            string_append_fmt(&component, "%.*s", (int)len, p);
            string_array_push(out_components, component.data);
            string_free(&component);
        }
        if (!slash) break;
        p = slash + 1;
    }
    string_free(&normalized);
    return true;
}

static bool path_text_equal(const char *a, const char *b) {
#ifdef _WIN32
    /* Windows paths are case-insensitive and getcwd/canonical forms
     * can disagree on drive and directory case. */
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return false;
        a++;
        b++;
    }
    return *a == *b;
#else
    return strcmp(a, b) == 0;
#endif
}

void fs_path_relative_to(const char *base_dir, const char *path, String *out_path) {
    string_clear(out_path);
    if (!path) return;
    if (!fs_path_is_absolute(path) || !base_dir || !fs_path_is_absolute(base_dir)) {
        string_append_str(out_path, path);
        return;
    }

    String base_root = string_create(NULL);
    String path_root = string_create(NULL);
    Array base_components;
    Array path_components;
    bool base_ok = split_absolute_path(base_dir, &base_root, &base_components);
    bool path_ok = split_absolute_path(path, &path_root, &path_components);
    if (!base_ok || !path_ok || !path_text_equal(base_root.data, path_root.data)) {
        string_append_str(out_path, path);
        string_free(&base_root);
        string_free(&path_root);
        string_array_free(&base_components);
        string_array_free(&path_components);
        return;
    }
    string_free(&base_root);
    string_free(&path_root);

    size_t common = 0;
    while (common < base_components.len && common < path_components.len &&
           path_text_equal((const char *)array_get(&base_components, common),
                           (const char *)array_get(&path_components, common))) {
        common++;
    }

    for (size_t i = common; i < base_components.len; i++) {
        if (out_path->len > 0) string_append_char(out_path, '/');
        string_append_str(out_path, "..");
    }
    for (size_t i = common; i < path_components.len; i++) {
        if (out_path->len > 0) string_append_char(out_path, '/');
        string_append_str(out_path, (const char *)array_get(&path_components, i));
    }
    string_array_free(&base_components);
    string_array_free(&path_components);

    if (out_path->len == 0) {
        string_append_str(out_path, ".");
    } else if (out_path->data[0] == '-') {
        /* A leading dash would read as a flag to the child tool. */
        String prefixed = string_create("./");
        string_append_str(&prefixed, out_path->data);
        string_free(out_path);
        *out_path = prefixed;
    }
}

void fs_path_relative_to_cwd(const char *path, String *out_path) {
    String cwd = string_create(NULL);
    if (path && fs_path_is_absolute(path) && fs_get_cwd(&cwd)) {
        fs_path_relative_to(cwd.data, path, out_path);
    } else {
        string_clear(out_path);
        if (path) string_append_str(out_path, path);
    }
    string_free(&cwd);
}

bool fs_get_cwd(String *out_cwd) {
    string_clear(out_cwd);
    char *cwd = getcwd(NULL, 0);
    if (cwd != NULL) {
        string_append_str(out_cwd, cwd);
        free(cwd);
        return true;
    }
    return false;
}
