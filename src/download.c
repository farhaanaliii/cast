#include "download.h"
#include "fs.h"
#include "process.h"
#include "version.h"
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#endif

bool cast_find_system_tool(const char *name, String *out_path) {
#ifdef _WIN32
    char system_dir[MAX_PATH];
    UINT len = GetSystemDirectoryA(system_dir, sizeof(system_dir));
    if (len > 0 && len < sizeof(system_dir)) {
        String candidate = fs_path_join(system_dir, name);
        string_append_str(&candidate, ".exe");
        if (fs_is_file(candidate.data)) {
            string_assign(out_path, candidate.data);
            string_free(&candidate);
            return true;
        }
        string_free(&candidate);
    }
#endif
    return fs_which(name, out_path);
}

static bool url_scheme_is(const char *url, const char *scheme) {
    size_t len = strlen(scheme);
    return strncmp(url, scheme, len) == 0 && strncmp(url + len, "://", 3) == 0;
}

bool cast_download_args(const char *url, const char *dst, uint64_t max_bytes, Array *out_args,
                        String *out_error) {
    bool https = url_scheme_is(url, "https");
    bool file = url_scheme_is(url, "file");
    if (!https && !file) {
        string_append_fmt(out_error, "refusing to download `%s`: only https URLs are allowed", url);
        return false;
    }
    const char *authority = strstr(url, "://") + 3;
    const char *path = strchr(authority, '/');
    if (https && path && memchr(authority, '@', (size_t)(path - authority)) != NULL) {
        string_append_str(out_error, "refusing to download a URL with embedded credentials");
        return false;
    }
    for (const char *p = url; *p; p++) {
        if ((unsigned char)*p <= ' ' || *p == 0x7f) {
            string_append_str(out_error, "refusing to download a URL with whitespace or control characters");
            return false;
        }
    }
    string_array_push_many(out_args, "--disable", "--fail", "--location", "--silent",
                           "--show-error", "--globoff", NULL);
    string_array_push_many(out_args, "--proto", https ? "=https" : "=file", "--proto-redir",
                           https ? "=https" : "=file", NULL);
    if (https) string_array_push(out_args, "--tlsv1.2");
    string_array_push_many(out_args, "--connect-timeout", "15", "--max-time", "300", "--retry",
                           "2", "--retry-max-time", "120", NULL);
    String cap = string_create_fmt("%llu", (unsigned long long)max_bytes);
    string_array_push_many(out_args, "--max-filesize", cap.data, "-A", "cast/" CAST_VERSION,
                           "-o", dst, "--", url, NULL);
    string_free(&cap);
    return true;
}

bool cast_download_file(const char *url, const char *dst, uint64_t max_bytes, String *out_error) {
    Array args = string_array_create();
    if (!cast_download_args(url, dst, max_bytes, &args, out_error)) {
        string_array_free(&args);
        return false;
    }
    String curl = string_create(NULL);
    if (!cast_find_system_tool("curl", &curl)) {
        string_append_str(out_error,
                          "curl not found, Cast downloads with the system curl; install curl or rerun the installer");
        string_array_free(&args);
        string_free(&curl);
        return false;
    }
    ProcessResult result = process_run(curl.data, &args);
    string_array_free(&args);
    string_free(&curl);
    if (result.exit_code != 0) {
        (void)fs_remove_file(dst);
        String detail = string_clone(&result.stderr_buf);
        string_trim(&detail);
        if (result.exit_code == 28) {
            string_append_fmt(out_error, "download timed out for `%s`", url);
        } else if (result.exit_code == 63) {
            string_append_fmt(out_error, "download for `%s` exceeds the %llu byte limit", url,
                              (unsigned long long)max_bytes);
        } else {
            string_append_fmt(out_error, "download failed for `%s`", url);
            if (detail.len > 0) string_append_fmt(out_error, ": %s", detail.data);
            if (strstr(url, "github.com") != NULL && strstr(detail.data, "403") != NULL) {
                string_append_str(out_error,
                                  " (GitHub refused the download, rate limit or the release asset is not published yet; try again later or rerun the installer)");
            }
        }
        string_free(&detail);
        process_result_free(&result);
        return false;
    }
    process_result_free(&result);
    size_t files = 0;
    uint64_t bytes = 0;
    fs_tree_stats(dst, &files, &bytes);
    if (files != 1 || bytes > max_bytes) {
        (void)fs_remove_file(dst);
        string_append_fmt(out_error, "download for `%s` exceeds the %llu byte limit", url,
                          (unsigned long long)max_bytes);
        return false;
    }
    return true;
}
