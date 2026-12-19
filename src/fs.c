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
#include <fcntl.h>
#ifdef _WIN32
#include <windows.h>
#include <io.h>
#else
#include <sys/file.h>
#endif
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

bool fs_remove_file(const char *path) {
    if (!path) return false;
    return remove(path) == 0;
}

bool fs_copy_file(const char *src, const char *dst) {
    FILE *in = fopen(src, "rb");
    if (!in) return false;
    String temp_path = string_create(NULL);
#ifdef _WIN32
    long pid = (long)GetCurrentProcessId();
#else
    long pid = (long)getpid();
#endif
    string_append_fmt(&temp_path, "%s.cast-tmp-%ld", dst, pid);
    FILE *out = fopen(temp_path.data, "wb");
    if (!out) {
        fclose(in);
        string_free(&temp_path);
        return false;
    }
    char buf[65536];
    bool ok = true;
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), in)) > 0) {
        if (fwrite(buf, 1, n, out) != n) {
            ok = false;
            break;
        }
    }
    if (ferror(in)) ok = false;
    fclose(in);
    if (fclose(out) != 0) ok = false;
    if (ok) {
#ifdef _WIN32
        ok = MoveFileExA(temp_path.data, dst, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
#else
        ok = rename(temp_path.data, dst) == 0;
#endif
    }
    if (!ok) remove(temp_path.data);
    string_free(&temp_path);
    return ok;
}

static unsigned long atomic_write_counter = 0;

bool fs_write_file(const char *path, const char *content) {
    if (!path || path[0] == '\0') return false;
    String temp_path = string_create(NULL);
#ifdef _WIN32
    long pid = (long)GetCurrentProcessId();
#else
    long pid = (long)getpid();
#endif
    string_append_fmt(&temp_path, "%s.cast-tmp-%ld-%lu", path, pid, atomic_write_counter++);

    FILE *f = fopen(temp_path.data, "wb");
    if (!f) {
        string_free(&temp_path);
        return false;
    }
    bool ok = true;
    if (content) {
        size_t len = strlen(content);
        if (len > 0 && fwrite(content, 1, len, f) != len) ok = false;
    }
    if (ok && fflush(f) != 0) ok = false;
    if (ok) {
#ifdef _WIN32
        if (_commit(_fileno(f)) != 0) ok = false;
#else
        if (fsync(fileno(f)) != 0) ok = false;
#endif
    }
    if (fclose(f) != 0) ok = false;
    if (!ok) {
        remove(temp_path.data);
        string_free(&temp_path);
        return false;
    }
#ifndef _WIN32
    struct stat st;
    if (stat(path, &st) == 0) {
        (void)chmod(temp_path.data, st.st_mode & 0777);
    }
    if (rename(temp_path.data, path) != 0) {
        remove(temp_path.data);
        string_free(&temp_path);
        return false;
    }
    /* Flush the directory entry so the rename itself survives. */
    String parent = string_create(path);
    char *slash = strrchr(parent.data, '/');
    if (slash && slash != parent.data) {
        *slash = '\0';
        int dir_fd = open(parent.data, O_RDONLY);
        if (dir_fd >= 0) {
            (void)fsync(dir_fd);
            close(dir_fd);
        }
    } else if (!slash) {
        int dir_fd = open(".", O_RDONLY);
        if (dir_fd >= 0) {
            (void)fsync(dir_fd);
            close(dir_fd);
        }
    }
    string_free(&parent);
#else
    if (!MoveFileExA(temp_path.data, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        remove(temp_path.data);
        string_free(&temp_path);
        return false;
    }
#endif
    string_free(&temp_path);
    return true;
}

bool fs_lock_acquire(const char *lock_path, FsLock *out_lock, String *out_error) {
    out_lock->fd = -1;
    out_lock->handle = NULL;
    out_lock->path = string_create(lock_path);
    String parent = string_create(lock_path);
    char *slash = strrchr(parent.data, '/');
    char *backslash = strrchr(parent.data, '\\');
    char *cut = slash > backslash ? slash : backslash;
    if (cut && cut != parent.data) {
        *cut = '\0';
        parent.len = strlen(parent.data);
        if (!fs_mkdir_p(parent.data)) {
            string_append_fmt(out_error, "could not create lock directory `%s`", parent.data);
            string_free(&parent);
            string_free(&out_lock->path);
            return false;
        }
    }
    string_free(&parent);
#ifdef _WIN32
    HANDLE handle = CreateFileA(lock_path, GENERIC_READ | GENERIC_WRITE,
                                FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                                OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (handle == INVALID_HANDLE_VALUE) {
        string_append_fmt(out_error, "could not open lock file `%s`", lock_path);
        string_free(&out_lock->path);
        return false;
    }
    OVERLAPPED overlapped;
    ZeroMemory(&overlapped, sizeof(overlapped));
    if (!LockFileEx(handle, LOCKFILE_EXCLUSIVE_LOCK, 0, MAXDWORD, MAXDWORD, &overlapped)) {
        string_append_fmt(out_error, "could not lock `%s`", lock_path);
        CloseHandle(handle);
        string_free(&out_lock->path);
        return false;
    }
    out_lock->handle = handle;
#else
    int fd = open(lock_path, O_CREAT | O_RDWR, 0644);
    if (fd < 0) {
        string_append_fmt(out_error, "could not open lock file `%s`", lock_path);
        string_free(&out_lock->path);
        return false;
    }
    while (flock(fd, LOCK_EX) != 0) {
        if (errno != EINTR) {
            string_append_fmt(out_error, "could not lock `%s`", lock_path);
            close(fd);
            string_free(&out_lock->path);
            return false;
        }
    }
    out_lock->fd = fd;
#endif
    return true;
}

void fs_lock_release(FsLock *lock) {
    if (!lock) return;
#ifdef _WIN32
    if (lock->handle) {
        OVERLAPPED overlapped;
        ZeroMemory(&overlapped, sizeof(overlapped));
        (void)UnlockFileEx((HANDLE)lock->handle, 0, MAXDWORD, MAXDWORD, &overlapped);
        CloseHandle((HANDLE)lock->handle);
        lock->handle = NULL;
    }
#else
    if (lock->fd >= 0) {
        (void)flock(lock->fd, LOCK_UN);
        close(lock->fd);
        lock->fd = -1;
    }
#endif
    string_free(&lock->path);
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
    if (path[0] == '/' || path[0] == '\\') return true;
    return isalpha((unsigned char)path[0]) && path[1] == ':' && (path[2] == '/' || path[2] == '\\');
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
