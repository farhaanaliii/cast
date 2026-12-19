#include "self.h"
#include "self_internal.h"
#include "fs.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <dirent.h>
#include <unistd.h>
#ifdef _WIN32
#include <windows.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#include <limits.h>
#else
#include <limits.h>
#endif

bool cast_self_exe_path(String *out_path) {
    string_clear(out_path);
#ifdef _WIN32
    DWORD cap = 1024;
    while (true) {
        char *buf = (char *)malloc(cap);
        if (!buf) return false;
        DWORD len = GetModuleFileNameA(NULL, buf, cap);
        if (len == 0) {
            free(buf);
            return false;
        }
        if (len < cap) {
            string_append_str(out_path, buf);
            free(buf);
            return true;
        }
        free(buf);
        cap *= 2;
    }
#elif defined(__APPLE__)
    char buf[PATH_MAX];
    uint32_t size = sizeof(buf);
    if (_NSGetExecutablePath(buf, &size) != 0) return false;
    return fs_canonical_path(buf, out_path);
#else
    char buf[PATH_MAX];
    ssize_t len = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    if (len <= 0) return false;
    buf[len] = '\0';
    /* A replaced binary reads back with a " (deleted)" suffix. */
    const char *deleted = " (deleted)";
    size_t deleted_len = strlen(deleted);
    if ((size_t)len > deleted_len && strcmp(buf + len - (ssize_t)deleted_len, deleted) == 0) {
        buf[len - (ssize_t)deleted_len] = '\0';
    }
    string_append_str(out_path, buf);
    return true;
#endif
}

void cast_self_cleanup_old(void) {
    String exe = string_create(NULL);
    if (!cast_self_exe_path(&exe)) {
        string_free(&exe);
        return;
    }
    if (string_ends_with(&exe, ".old")) {
        string_free(&exe);
        return;
    }
    String old = string_create(exe.data);
    string_append_str(&old, ".old");
    (void)remove(old.data);
    string_free(&old);
    /* Pid-suffixed leftovers from a rename that found .old locked. */
    String dir = string_create(NULL);
    String base = string_create(NULL);
    fs_path_basename(exe.data, &base);
    if (fs_path_parent(exe.data, &dir)) {
        String prefix = string_create(base.data);
        string_append_str(&prefix, ".old-");
        DIR *handle = opendir(dir.data);
        if (handle) {
            struct dirent *entry;
            while ((entry = readdir(handle)) != NULL) {
                if (strncmp(entry->d_name, prefix.data, prefix.len) != 0) continue;
                String path = string_create(NULL);
                fs_path_join(dir.data, entry->d_name, &path);
                (void)remove(path.data);
                string_free(&path);
            }
            closedir(handle);
        }
        string_free(&prefix);
    }
    string_free(&base);
    string_free(&dir);
    string_free(&exe);
}

const char *cast_self_asset_name(void) {
#if defined(_WIN32) && defined(__x86_64__)
    return "cast-x86_64-pc-windows-gnu.zip";
#elif defined(__linux__) && defined(__x86_64__)
    return "cast-x86_64-unknown-linux-gnu.tar.gz";
#else
    return NULL;
#endif
}

const char *cast_self_binary_name(void) {
#ifdef _WIN32
    return "cast.exe";
#else
    return "cast";
#endif
}

bool cast_self_dir_writable(const char *dir) {
    String probe = string_create(NULL);
    fs_path_join(dir, ".cast-update-probe", &probe);
    string_append_fmt(&probe, "-%ld", fs_process_id());
    FILE *f = fopen(probe.data, "wb");
    if (!f) {
        string_free(&probe);
        return false;
    }
    fclose(f);
    (void)remove(probe.data);
    string_free(&probe);
    return true;
}

bool cast_self_replace_binary(const char *downloaded, const char *exe, String *out_error) {
    String dir = string_create(NULL);
    if (!fs_path_parent(exe, &dir)) {
        string_append_fmt(out_error, "cannot find the directory of `%s`", exe);
        string_free(&dir);
        return false;
    }

    String staging = string_create(NULL);
    fs_path_join(dir.data, ".cast-new", &staging);
    string_append_fmt(&staging, "-%ld", fs_process_id());
    (void)remove(staging.data);
    if (!fs_copy_file(downloaded, staging.data)) {
        string_append_fmt(out_error, "could not stage the new binary in `%s`", dir.data);
        string_free(&staging);
        string_free(&dir);
        return false;
    }
#ifndef _WIN32
    struct stat st;
    mode_t mode = 0755;
    if (stat(exe, &st) == 0) mode = st.st_mode & 0777;
    (void)chmod(staging.data, mode);
    if (rename(staging.data, exe) != 0) {
        string_append_fmt(out_error, "could not replace `%s`: %s", exe, strerror(errno));
        (void)remove(staging.data);
        string_free(&staging);
        string_free(&dir);
        return false;
    }
#else
    String old = string_create(exe);
    string_append_str(&old, ".old");
    (void)remove(old.data);
    if (fs_exists(old.data)) {
        string_clear(&old);
        string_append_fmt(&old, "%s.old-%ld", exe, fs_process_id());
        (void)remove(old.data);
    }
    if (!MoveFileExA(exe, old.data, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        string_append_fmt(out_error, "could not move the running binary `%s` aside (Windows error %lu)",
                          exe, (unsigned long)GetLastError());
        (void)remove(staging.data);
        string_free(&old);
        string_free(&staging);
        string_free(&dir);
        return false;
    }
    if (!MoveFileExA(staging.data, exe, MOVEFILE_WRITE_THROUGH)) {
        DWORD code = GetLastError();
        (void)MoveFileExA(old.data, exe, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
        string_append_fmt(out_error, "could not install the new binary at `%s` (Windows error %lu)",
                          exe, (unsigned long)code);
        (void)remove(staging.data);
        string_free(&old);
        string_free(&staging);
        string_free(&dir);
        return false;
    }
    string_free(&old);
#endif
    string_free(&staging);
    string_free(&dir);
    return true;
}
