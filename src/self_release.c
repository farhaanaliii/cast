#include "self_internal.h"
#include "fs.h"
#include "process.h"
#include "registry_internal.h"
#include "version.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#endif

/* Minimal GitHub releases JSON reader: find each "tag_name", then the
 * first "draft" and "prerelease" booleans after it, which GitHub
 * emits before the release body. Channel rule: a prerelease build
 * follows prereleases and stable, a stable build follows stable
 * only, so beta users land on v0.1.0 and never get pushed back onto */
static bool json_bool_after(const char *from, const char *limit, const char *key, bool *out) {
    String needle = string_create(NULL);
    string_append_fmt(&needle, "\"%s\"", key);
    const char *hit = strstr(from, needle.data);
    string_free(&needle);
    if (!hit || (limit && hit >= limit)) return false;
    const char *colon = strchr(hit, ':');
    if (!colon || (limit && colon >= limit)) return false;
    colon++;
    while (*colon == ' ' || *colon == '\t' || *colon == '\n' || *colon == '\r') colon++;
    if (strncmp(colon, "true", 4) == 0) {
        *out = true;
        return true;
    }
    if (strncmp(colon, "false", 5) == 0) {
        *out = false;
        return true;
    }
    return false;
}

bool cast_self_select_release(const char *json, const char *current_version, String *out_tag) {
    string_clear(out_tag);
    if (!json || !current_version) return false;
    bool prerelease_channel = strchr(current_version, '-') != NULL;
    const char *cursor = json;
    while (true) {
        const char *hit = strstr(cursor, "\"tag_name\"");
        if (!hit) break;
        const char *colon = strchr(hit, ':');
        if (!colon) break;
        const char *quote = strchr(colon, '"');
        if (!quote) break;
        const char *end = strchr(quote + 1, '"');
        if (!end) break;
        String tag = string_create(NULL);
        for (const char *p = quote + 1; p < end; p++) string_append_char(&tag, *p);
        const char *next = strstr(end, "\"tag_name\"");
        bool draft = false;
        bool prerelease = false;
        bool have_draft = json_bool_after(end, next, "draft", &draft);
        bool have_prerelease = json_bool_after(end, next, "prerelease", &prerelease);
        cursor = end;
        if (!have_draft || !have_prerelease || draft) {
            string_free(&tag);
            continue;
        }
        if (prerelease && !prerelease_channel) {
            string_free(&tag);
            continue;
        }
        if (!cast_version_parseable(tag.data)) {
            string_free(&tag);
            continue;
        }
        if (out_tag->len == 0 || cast_version_compare(tag.data, out_tag->data) == 1) {
            string_clear(out_tag);
            string_append_str(out_tag, tag.data);
        }
        string_free(&tag);
    }
    return out_tag->len > 0;
}

static bool find_tool(const char *name, String *out_path) {
#ifdef _WIN32
    char system_dir[MAX_PATH];
    UINT len = GetSystemDirectoryA(system_dir, sizeof(system_dir));
    if (len > 0 && len < sizeof(system_dir)) {
        String candidate = string_create(NULL);
        fs_path_join(system_dir, name, &candidate);
        string_append_str(&candidate, ".exe");
        if (fs_is_file(candidate.data)) {
            string_clear(out_path);
            string_append_str(out_path, candidate.data);
            string_free(&candidate);
            return true;
        }
        string_free(&candidate);
    }
#endif
    return fs_which(name, out_path);
}

bool cast_self_download(const char *url, const char *dst, bool github_api, String *out_error) {
    String curl = string_create(NULL);
    if (!find_tool("curl", &curl)) {
        string_append_str(out_error, "curl not found on PATH, Cast self update downloads with system curl; install curl or rerun the installer");
        string_free(&curl);
        return false;
    }
    Array args = string_array_create();
    string_array_push(&args, "-LsSf");
    string_array_push(&args, "--retry");
    string_array_push(&args, "2");
    string_array_push(&args, "-A");
    string_array_push(&args, "cast/" CAST_VERSION);
    if (github_api) {
        string_array_push(&args, "-H");
        string_array_push(&args, "Accept: application/vnd.github+json");
    }
    string_array_push(&args, "-o");
    string_array_push(&args, dst);
    string_array_push(&args, url);
    ProcessResult result = process_run(curl.data, &args);
    string_array_free(&args);
    string_free(&curl);
    if (result.exit_code != 0) {
        String detail = string_clone(&result.stderr_buf);
        string_trim(&detail);
        string_append_fmt(out_error, "download failed for `%s`", url);
        if (detail.len > 0) string_append_fmt(out_error, ": %s", detail.data);
        string_free(&detail);
        process_result_free(&result);
        return false;
    }
    process_result_free(&result);
    return true;
}

void cast_self_join_url(const char *base, const char *child, String *out_url) {
    string_clear(out_url);
    string_append_str(out_url, base);
    if (out_url->len > 0 && out_url->data[out_url->len - 1] != '/') {
        string_append_char(out_url, '/');
    }
    string_append_str(out_url, child[0] == '/' ? child + 1 : child);
}

bool cast_self_expected_checksum(const char *sums_path, const char *asset, String *out_hex) {
    String content = string_create(NULL);
    if (!fs_read_file(sums_path, &content)) {
        string_free(&content);
        return false;
    }
    bool found = false;
    char *saveptr = NULL;
    for (char *line = strtok_r(content.data, "\r\n", &saveptr); line;
         line = strtok_r(NULL, "\r\n", &saveptr)) {
        char *space = strchr(line, ' ');
        if (!space) continue;
        const char *name = space;
        while (*name == ' ' || *name == '*') name++;
        if (strcmp(name, asset) != 0) continue;
        string_clear(out_hex);
        for (char *p = line; p < space; p++) {
            string_append_char(out_hex, (char)tolower((unsigned char)*p));
        }
        found = out_hex->len == 64;
        break;
    }
    string_free(&content);
    return found;
}

bool cast_self_extract(const char *archive, const char *dir, String *out_error) {
    String tar = string_create(NULL);
    if (!find_tool("tar", &tar)) {
        string_append_str(out_error, "tar not found on PATH, Cast self update extracts with system tar; install tar or rerun the installer");
        string_free(&tar);
        return false;
    }
    Array args = string_array_create();
    string_array_push(&args, "-xf");
    string_array_push(&args, archive);
    string_array_push(&args, "-C");
    string_array_push(&args, dir);
    ProcessResult result = process_run(tar.data, &args);
    string_array_free(&args);
    string_free(&tar);
    if (result.exit_code != 0) {
        String detail = string_clone(&result.stderr_buf);
        string_trim(&detail);
        string_append_str(out_error, "could not extract the downloaded release archive");
        if (detail.len > 0) string_append_fmt(out_error, ": %s", detail.data);
        string_free(&detail);
        process_result_free(&result);
        return false;
    }
    process_result_free(&result);
    return true;
}

bool cast_self_version_matches(const char *binary, const char *tag) {
    Array args = string_array_create();
    string_array_push(&args, "--version");
    ProcessResult result = process_run(binary, &args);
    string_array_free(&args);
    const char *version = tag[0] == 'v' || tag[0] == 'V' ? tag + 1 : tag;
    String want = string_create(NULL);
    string_append_fmt(&want, "cast %s", version);
    bool ok = result.exit_code == 0 && strstr(result.stdout_buf.data, want.data) != NULL;
    string_free(&want);
    process_result_free(&result);
    return ok;
}

