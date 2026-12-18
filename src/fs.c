#include "fs.h"
#include "buf.h"
#include "str.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <dirent.h>
#include <unistd.h>
#include <errno.h>
#include <ctype.h>
#ifndef _WIN32
#include <limits.h>
#endif

bool fs_exists(const char *path) {
    if (!path) return false;
    struct stat st;
    return stat(path, &st) == 0;
}

bool fs_is_dir(const char *path) {
    if (!path) return false;
    struct stat st;
    if (stat(path, &st) != 0) return false;
    return S_ISDIR(st.st_mode);
}

bool fs_is_file(const char *path) {
    if (!path) return false;
    struct stat st;
    if (stat(path, &st) != 0) return false;
    return S_ISREG(st.st_mode);
}

#ifdef _WIN32
#define lstat(p, s) stat(p, s)
#ifndef S_ISLNK
#define S_ISLNK(m) 0
#endif
#endif

bool fs_mkdir_p(const char *path) {
    if (!path || *path == '\0') return true;
    if (fs_exists(path)) return fs_is_dir(path);

    char *temp = strdup(path);
    if (!temp) return false;
    size_t len = strlen(temp);

    if (len > 0 && (temp[len - 1] == '/' || temp[len - 1] == '\\')) {
        temp[len - 1] = '\0';
    }

    for (char *p = temp + 1; *p; p++) {
        if (*p == '/' || *p == '\\') {
            char sep = *p;
            *p = '\0';
            if (!fs_exists(temp)) {
#ifdef _WIN32
                if (mkdir(temp) != 0 && errno != EEXIST) {
                    free(temp);
                    return false;
                }
#else
                if (mkdir(temp, 0755) != 0 && errno != EEXIST) {
                    free(temp);
                    return false;
                }
#endif
            }
            *p = sep;
        }
    }

    bool res = true;
    if (!fs_exists(temp)) {
#ifdef _WIN32
        if (mkdir(temp) != 0 && errno != EEXIST) res = false;
#else
        if (mkdir(temp, 0755) != 0 && errno != EEXIST) res = false;
#endif
    }

    free(temp);
    return res;
}

bool fs_remove_all(const char *path) {
    if (!path) return true;

    struct stat st;
    if (lstat(path, &st) != 0) return true;

    if (S_ISLNK(st.st_mode) || !S_ISDIR(st.st_mode)) {
        return remove(path) == 0;
    }

    DIR *dir = opendir(path);
    if (!dir) return false;

    struct dirent *entry;
    bool success = true;

    while ((entry = readdir(dir)) != NULL) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) {
            continue;
        }

        String child = string_create(NULL);
        fs_path_join(path, entry->d_name, &child);

        struct stat cst;
        if (lstat(child.data, &cst) == 0) {
            if (S_ISLNK(cst.st_mode) || !S_ISDIR(cst.st_mode)) {
                if (remove(child.data) != 0) success = false;
            } else {
                if (!fs_remove_all(child.data)) success = false;
            }
        } else {
            success = false;
        }

        string_free(&child);
    }

    closedir(dir);
    if (rmdir(path) != 0) success = false;

    return success;
}

bool fs_read_file(const char *path, String *out_content) {
    FILE *f = fopen(path, "rb");
    if (!f) return false;

    (void)fseek(f, 0, SEEK_END);
    long size = ftell(f);
    (void)fseek(f, 0, SEEK_SET);

    if (size < 0) {
        (void)fclose(f);
        return false;
    }

    Buffer buf = buffer_create((size_t)size + 1);
    if (!buf.data) {
        (void)fclose(f);
        return false;
    }

    size_t read_bytes = fread(buf.data, 1, (size_t)size, f);
    (void)fclose(f);

    buf.data[read_bytes] = '\0';
    string_free(out_content);
    out_content->data = (char *)buf.data;
    out_content->len = read_bytes;
    out_content->cap = buf.cap;
    return true;
}

bool fs_write_file(const char *path, const char *content) {
    FILE *f = fopen(path, "wb");
    if (!f) return false;

    if (content) {
        size_t len = strlen(content);
        if (fwrite(content, 1, len, f) != len) {
            (void)fclose(f);
            return false;
        }
    }

    (void)fclose(f);
    return true;
}

bool fs_get_mtime(const char *path, time_t *out_mtime) {
    struct stat st;
    if (stat(path, &st) != 0) return false;
    *out_mtime = st.st_mtime;
    return true;
}

bool fs_get_mtime_ns(const char *path, int64_t *out_mtime_ns) {
    struct stat st;
    if (stat(path, &st) != 0) return false;
#ifdef _WIN32
    *out_mtime_ns = (int64_t)st.st_mtime * 1000000000LL;
#elif defined(__APPLE__)
    *out_mtime_ns = (int64_t)st.st_mtimespec.tv_sec * 1000000000LL + (int64_t)st.st_mtimespec.tv_nsec;
#else
    *out_mtime_ns = (int64_t)st.st_mtim.tv_sec * 1000000000LL + (int64_t)st.st_mtim.tv_nsec;
#endif
    return true;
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
    if (last != '/' && last != '\\') {
        string_append_char(out_path, '/');
    }
    if (child[0] == '/' || child[0] == '\\') {
        string_append_str(out_path, child + 1);
    } else {
        string_append_str(out_path, child);
    }
}

void fs_path_basename(const char *path, String *out_base) {
    string_clear(out_base);
    if (!path) return;
    const char *last_slash1 = strrchr(path, '/');
    const char *last_slash2 = strrchr(path, '\\');
    const char *last_slash = (last_slash1 > last_slash2) ? last_slash1 : last_slash2;
    if (last_slash) {
        string_append_str(out_base, last_slash + 1);
    } else {
        string_append_str(out_base, path);
    }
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

                for (size_t i = 0; i < ext.len; i++) {
                    ext.data[i] = (char)tolower((unsigned char)ext.data[i]);
                }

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

    if (strchr(binary_name, '/')) {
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
    if (path[0] == '/' || path[0] == '\\') return true;
    return isalpha((unsigned char)path[0]) && path[1] == ':' && (path[2] == '/' || path[2] == '\\');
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
