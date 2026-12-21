#include "fs.h"
#include "fs_internal.h"
#include "colors.h"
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

static bool stat_path(const char *path, struct stat *out_st) {
    return path && stat(path, out_st) == 0;
}

bool fs_exists(const char *path) {
    struct stat st;
    return stat_path(path, &st);
}

bool fs_is_dir(const char *path) {
    struct stat st;
    return stat_path(path, &st) && S_ISDIR(st.st_mode);
}

bool fs_is_file(const char *path) {
    struct stat st;
    return stat_path(path, &st) && S_ISREG(st.st_mode);
}

long fs_process_id(void) {
#ifdef _WIN32
    return (long)GetCurrentProcessId();
#else
    return (long)getpid();
#endif
}

static size_t path_component_end(const char *path, size_t start) {
    size_t i = start;
    while (path[i] && !cast_fs_path_is_sep(path[i])) i++;
    return i;
}

static bool path_starts_unc_keyword(const char *path, size_t start) {
    if (strlen(path) < start + 4) return false;
    return (path[start] == 'U' || path[start] == 'u') &&
           (path[start + 1] == 'N' || path[start + 1] == 'n') &&
           (path[start + 2] == 'C' || path[start + 2] == 'c') &&
           cast_fs_path_is_sep(path[start + 3]);
}

/* Length of the root prefix mkdir -p must never try to create:
 * "/", "C:" / "C:\", "\\server\share", and the extended-length
 * forms "\\?\C:\" and "\\?\UNC\server\share". An incomplete UNC
 * path (no share) returns its whole length. */
static size_t root_prefix_len(const char *path, bool *out_complete) {
    *out_complete = true;
    if (!path || path[0] == '\0') return 0;
    size_t len = strlen(path);

    if (cast_fs_path_is_sep(path[0]) && cast_fs_path_is_sep(path[1])) {
        size_t start = 2;
        if ((path[2] == '?' || path[2] == '.') && cast_fs_path_is_sep(path[3])) {
            /* Extended-length or device namespace: the root is
             * whatever follows the "\\?\" / "\\.\" prefix. */
            start = 4;
            if (path_starts_unc_keyword(path, start)) {
                start += 4;
            } else if (start + 1 < len && isalpha((unsigned char)path[start]) && path[start + 1] == ':') {
                size_t root = start + 2;
                if (cast_fs_path_is_sep(path[root])) root++;
                return root;
            } else {
                /* e.g. "\\?\Volume{...}\dir": the volume component
                 * is the root. */
                size_t root = path_component_end(path, start);
                if (root == start) *out_complete = false;
                return root == start ? len : root;
            }
        }
        /* UNC: server and share together form the root. */
        size_t server_end = path_component_end(path, start);
        if (server_end == start || server_end >= len) {
            *out_complete = false;
            return len;
        }
        size_t share_end = path_component_end(path, server_end + 1);
        if (share_end == server_end + 1) {
            *out_complete = false;
            return len;
        }
        return share_end;
    }

    if (isalpha((unsigned char)path[0]) && path[1] == ':') {
        /* "C:dir" is drive-relative, "C:\dir" drive-absolute;
         * neither may create the drive itself. */
        return cast_fs_path_is_sep(path[2]) ? 3 : 2;
    }
    if (cast_fs_path_is_sep(path[0])) return 1;
    return 0;
}

size_t fs_path_root_prefix_len(const char *path) {
    bool complete = false;
    return root_prefix_len(path, &complete);
}

static void mkdir_error(String *out_error, const char *path, const char *reason) {
    if (out_error) string_append_fmt(out_error, "`%s`: %s", path, reason);
}

/* Append "`path`: <OS reason>" for a captured error code: a Windows
 * error code on Windows, errno elsewhere. Callers capture the code
 * immediately after the failing call. */
static void append_os_error(String *out_error, const char *path, unsigned long code) {
#ifdef _WIN32
    char *message = NULL;
    DWORD written = FormatMessageA(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
                                       FORMAT_MESSAGE_IGNORE_INSERTS,
                                   NULL, (DWORD)code, 0, (LPSTR)&message, 0, NULL);
    if (written > 0 && message) {
        while (written > 0 && (message[written - 1] == '\r' || message[written - 1] == '\n' ||
                               message[written - 1] == ' ' || message[written - 1] == '.')) {
            message[--written] = '\0';
        }
        string_append_fmt(out_error, "`%s`: %s (error %lu)", path, message, code);
        LocalFree(message);
    } else {
        string_append_fmt(out_error, "`%s`: Windows error %lu", path, code);
    }
#else
    string_append_fmt(out_error, "`%s`: %s", path, strerror((int)code));
#endif
}

static bool mkdir_one(const char *path, String *out_error) {
    if (fs_is_dir(path)) return true;
    if (fs_exists(path)) {
        mkdir_error(out_error, path, "exists but is not a directory");
        return false;
    }
#ifdef _WIN32
    if (CreateDirectoryA(path, NULL)) return true;
    DWORD code = GetLastError();
    if (code == ERROR_ALREADY_EXISTS && fs_is_dir(path)) return true;
    if (out_error) append_os_error(out_error, path, (unsigned long)code);
    return false;
#else
    if (mkdir(path, 0755) == 0) return true;
    int code = errno;
    if (code == EEXIST && fs_is_dir(path)) return true;
    if (out_error) append_os_error(out_error, path, (unsigned long)code);
    return false;
#endif
}

bool fs_mkdir_p_error(const char *path, String *out_error) {
    if (!path || path[0] == '\0') return true;
    if (fs_is_dir(path)) return true;

    char *temp = strdup(path);
    if (!temp) {
        mkdir_error(out_error, path, "out of memory");
        return false;
    }
#ifdef _WIN32
    /* Extended-length paths reject forward slashes, and mixed
     * separators like "C:\Users\ifarh/.cast" must reach
     * CreateDirectoryA in one form. */
    for (char *p = temp; *p; p++) {
        if (*p == '/') *p = '\\';
    }
#endif
    size_t len = strlen(temp);
    bool root_complete = false;
    size_t prefix = root_prefix_len(temp, &root_complete);
    while (len > prefix && cast_fs_path_is_sep(temp[len - 1])) {
        temp[--len] = '\0';
    }

    if (len <= prefix) {
        /* Root only (drive, share, "/"): it either is a directory
         * already or cannot be created. "C:" and "\\?\C:" only
         * stat as directories with a trailing separator. */
        bool ok = root_complete && fs_is_dir(temp);
        if (!ok && root_complete) {
            String rooted = string_create(temp);
            string_append_char(&rooted, '\\');
            ok = fs_is_dir(rooted.data);
            string_free(&rooted);
        }
        if (!ok) {
            mkdir_error(out_error, path, root_complete ? "root directory does not exist or is not a directory" : "incomplete UNC path, expected \\\\server\\share");
        }
        free(temp);
        return ok;
    }

    for (size_t i = prefix; i < len; i++) {
        if (!cast_fs_path_is_sep(temp[i])) continue;
        size_t end = i;
        while (end > prefix && cast_fs_path_is_sep(temp[end - 1])) end--;
        if (end <= prefix) continue;
        char sep = temp[end];
        temp[end] = '\0';
        bool ok = mkdir_one(temp, out_error);
        temp[end] = sep;
        if (!ok) {
            free(temp);
            return false;
        }
    }

    bool ok = mkdir_one(temp, out_error);
    free(temp);
    return ok;
}

bool fs_mkdir_p(const char *path) {
    return fs_mkdir_p_error(path, NULL);
}

static void remove_error(String *out_error, const char *path) {
    if (!out_error || out_error->len > 0) return;
#ifdef _WIN32
    append_os_error(out_error, path, (unsigned long)GetLastError());
#else
    append_os_error(out_error, path, (unsigned long)errno);
#endif
}

/* Git pack files and checkouts are read-only. Windows refuses to
 * delete a read-only file, and a read-only directory refuses child
 * deletion on POSIX, so clear that bit before removing. */
static void clear_readonly(const char *path, bool is_dir, mode_t mode) {
#ifdef _WIN32
    DWORD attrs = GetFileAttributesA(path);
    if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_READONLY)) {
        SetFileAttributesA(path, attrs & ~(DWORD)FILE_ATTRIBUTE_READONLY);
    }
    (void)is_dir;
    (void)mode;
#else
    if ((mode & 0200) == 0 || (is_dir && (mode & 0100) == 0)) chmod(path, is_dir ? 0700 : 0600);
#endif
}

static bool remove_one(const char *path, bool is_dir, mode_t mode, String *out_error) {
    clear_readonly(path, is_dir, mode);
    if ((is_dir ? rmdir(path) : remove(path)) == 0) return true;
    clear_readonly(path, is_dir, 0);
    if ((is_dir ? rmdir(path) : remove(path)) == 0) return true;
    remove_error(out_error, path);
    return false;
}

static bool remove_all_stats(const char *path, String *out_error, size_t *out_files, uint64_t *out_bytes) {
    if (!path) return true;
    struct stat st;
    if (lstat(path, &st) != 0) return true;
    if (S_ISLNK(st.st_mode) || !S_ISDIR(st.st_mode)) {
        if (out_files) (*out_files)++;
        if (out_bytes && st.st_size > 0) *out_bytes += (uint64_t)st.st_size;
        return remove_one(path, false, st.st_mode, out_error);
    }
    clear_readonly(path, true, st.st_mode);
    DIR *dir = opendir(path);
    if (!dir) {
        remove_error(out_error, path);
        return false;
    }
    struct dirent *entry;
    bool success = true;
    while ((entry = readdir(dir)) != NULL) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) continue;
        String child = fs_path_join(path, entry->d_name);
        struct stat cst;
        if (lstat(child.data, &cst) == 0) {
            if (S_ISLNK(cst.st_mode) || !S_ISDIR(cst.st_mode)) {
                if (out_files) (*out_files)++;
                if (out_bytes && cst.st_size > 0) *out_bytes += (uint64_t)cst.st_size;
                if (!remove_one(child.data, false, cst.st_mode, out_error)) success = false;
            } else if (!remove_all_stats(child.data, out_error, out_files, out_bytes)) {
                success = false;
            }
        } else if (errno != ENOENT) {
            remove_error(out_error, child.data);
            success = false;
        }
        string_free(&child);
    }
    closedir(dir);
    if (!remove_one(path, true, st.st_mode, out_error)) success = false;
    return success;
}

bool fs_remove_all_error(const char *path, String *out_error) {
    return remove_all_stats(path, out_error, NULL, NULL);
}

bool fs_remove_all_stats(const char *path, String *out_error, size_t *out_files, uint64_t *out_bytes) {
    return remove_all_stats(path, out_error, out_files, out_bytes);
}

bool fs_remove_all(const char *path) {
    return fs_remove_all_error(path, NULL);
}

void fs_tree_stats(const char *path, size_t *out_files, uint64_t *out_bytes) {
    struct stat st;
    if (!path || lstat(path, &st) != 0) return;
    if (S_ISLNK(st.st_mode) || !S_ISDIR(st.st_mode)) {
        (*out_files)++;
        if (st.st_size > 0) *out_bytes += (uint64_t)st.st_size;
        return;
    }
    DIR *dir = opendir(path);
    if (!dir) return;
    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) continue;
        String child = fs_path_join(path, entry->d_name);
        fs_tree_stats(child.data, out_files, out_bytes);
        string_free(&child);
    }
    closedir(dir);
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

    string_replace(out_content, string_create(NULL));
    string_reserve(out_content, (size_t)size);
    size_t read_bytes = fread(out_content->data, 1, (size_t)size, f);
    (void)fclose(f);
    out_content->len = read_bytes;
    out_content->data[read_bytes] = '\0';
    return true;
}

bool fs_remove_file(const char *path) {
    if (!path) return false;
    return remove(path) == 0;
}

/* Move a fully written temp file over its target in one step. */
static bool replace_file(const char *temp_path, const char *path) {
#ifdef _WIN32
    return MoveFileExA(temp_path, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
#else
    return rename(temp_path, path) == 0;
#endif
}

#ifndef _WIN32
/* Flush a directory entry so a rename inside it survives a crash. */
static void sync_directory(const char *dir_path) {
    int dir_fd = open(dir_path, O_RDONLY);
    if (dir_fd >= 0) {
        (void)fsync(dir_fd);
        close(dir_fd);
    }
}
#endif

bool fs_copy_file(const char *src, const char *dst) {
    FILE *in = fopen(src, "rb");
    if (!in) return false;
    String temp_path = string_create_fmt("%s.cast-tmp-%ld", dst, fs_process_id());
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
    if (ok) ok = replace_file(temp_path.data, dst);
    if (!ok) remove(temp_path.data);
    string_free(&temp_path);
    return ok;
}

static unsigned long atomic_write_counter = 0;

bool fs_write_file(const char *path, const char *content) {
    if (!path || path[0] == '\0') return false;
    String temp_path = string_create_fmt("%s.cast-tmp-%ld-%lu", path, fs_process_id(), atomic_write_counter++);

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
#endif
    if (!replace_file(temp_path.data, path)) {
        remove(temp_path.data);
        string_free(&temp_path);
        return false;
    }
#ifndef _WIN32
    String parent = string_create(path);
    char *slash = strrchr(parent.data, '/');
    if (slash && slash != parent.data) {
        *slash = '\0';
        sync_directory(parent.data);
    } else if (!slash) {
        sync_directory(".");
    }
    string_free(&parent);
#endif
    string_free(&temp_path);
    return true;
}

bool fs_touch_file(const char *path) {
    FILE *f = fopen(path, "ab");
    if (!f) return false;
    return fclose(f) == 0;
}

bool fs_lock_acquire(const char *lock_path, FsLock *out_lock, String *out_error) {
    out_lock->fd = -1;
    out_lock->handle = NULL;
    out_lock->path = string_create(lock_path);
    if (!fs_ensure_parent_dir(lock_path, "lock", out_error)) {
        string_free(&out_lock->path);
        return false;
    }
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
    if (!LockFileEx(handle, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, MAXDWORD, MAXDWORD, &overlapped)) {
        print_status("Blocking", COLOR_BOLD_CYAN, "waiting for file lock on %s", lock_path);
        ZeroMemory(&overlapped, sizeof(overlapped));
        if (!LockFileEx(handle, LOCKFILE_EXCLUSIVE_LOCK, 0, MAXDWORD, MAXDWORD, &overlapped)) {
            string_append_fmt(out_error, "could not lock `%s`", lock_path);
            CloseHandle(handle);
            string_free(&out_lock->path);
            return false;
        }
    }
    out_lock->handle = handle;
#else
    int fd = open(lock_path, O_CREAT | O_RDWR, 0644);
    if (fd < 0) {
        string_append_fmt(out_error, "could not open lock file `%s`", lock_path);
        string_free(&out_lock->path);
        return false;
    }
    if (flock(fd, LOCK_EX | LOCK_NB) != 0) {
        if (errno == EWOULDBLOCK) print_status("Blocking", COLOR_BOLD_CYAN, "waiting for file lock on %s", lock_path);
        while (flock(fd, LOCK_EX) != 0) {
            if (errno != EINTR) {
                string_append_fmt(out_error, "could not lock `%s`", lock_path);
                close(fd);
                string_free(&out_lock->path);
                return false;
            }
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

bool fs_get_mtime_ns(const char *path, int64_t *out_mtime_ns) {
    struct stat st;
    if (!stat_path(path, &st)) return false;
#ifdef _WIN32
    *out_mtime_ns = (int64_t)st.st_mtime * 1000000000LL;
#elif defined(__APPLE__)
    *out_mtime_ns = (int64_t)st.st_mtimespec.tv_sec * 1000000000LL + (int64_t)st.st_mtimespec.tv_nsec;
#else
    *out_mtime_ns = (int64_t)st.st_mtim.tv_sec * 1000000000LL + (int64_t)st.st_mtim.tv_nsec;
#endif
    return true;
}
