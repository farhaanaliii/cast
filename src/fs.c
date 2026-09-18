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

bool fs_mkdir_p(const char *path) {
    if (!path || *path == '\0') return true;
    if (fs_exists(path)) return fs_is_dir(path);

    char temp[1024];
    (void)snprintf(temp, sizeof(temp), "%s", path);
    size_t len = strlen(temp);

    if (len > 0 && temp[len - 1] == '/') {
        temp[len - 1] = '\0';
    }

    for (char *p = temp + 1; *p; p++) {
        if (*p == '/') {
            *p = '\0';
            if (!fs_exists(temp)) {
#ifdef _WIN32
                if (mkdir(temp) != 0 && errno != EEXIST) return false;
#else
                if (mkdir(temp, 0755) != 0 && errno != EEXIST) return false;
#endif
            }
            *p = '/';
        }
    }

    if (!fs_exists(temp)) {
#ifdef _WIN32
        if (mkdir(temp) != 0 && errno != EEXIST) return false;
#else
        if (mkdir(temp, 0755) != 0 && errno != EEXIST) return false;
#endif
    }

    return true;
}

bool fs_remove_all(const char *path) {
    if (!fs_exists(path)) return true;

    if (fs_is_file(path)) {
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

        if (fs_is_dir(child.data)) {
            if (!fs_remove_all(child.data)) success = false;
        } else {
            if (remove(child.data) != 0) success = false;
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
    size_t read_bytes = fread(buf.data, 1, (size_t)size, f);
    (void)fclose(f);

    buf.data[read_bytes] = '\0';
    out_content->data = (char *)buf.data;
    out_content->len = read_bytes;
    out_content->cap = (size_t)size + 1;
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

        if (fs_is_dir(child_path.data)) {
            walk_dir_recursive(child_path.data, ext_filter, ext_count, out_files);
        } else if (fs_is_file(child_path.data)) {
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
    char *dir = strtok(path_copy, ":");

    while (dir != NULL) {
        String test_path = string_create(NULL);
        fs_path_join(dir, binary_name, &test_path);

        if (access(test_path.data, X_OK) == 0 && fs_is_file(test_path.data)) {
            string_append_str(out_path, test_path.data);
            string_free(&test_path);
            free(path_copy);
            return true;
        }

        string_free(&test_path);
        dir = strtok(NULL, ":");
    }

    free(path_copy);
    return false;
}

bool fs_get_cwd(String *out_cwd) {
    string_clear(out_cwd);
    char buf[1024];
    if (getcwd(buf, sizeof(buf)) != NULL) {
        string_append_str(out_cwd, buf);
        return true;
    }
    return false;
}
