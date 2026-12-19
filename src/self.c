#include "self.h"
#include "colors.h"
#include "fs.h"
#include "process.h"
#include "registry_internal.h"
#include "version.h"
#include <ctype.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <dirent.h>
#include <unistd.h>
#ifdef _WIN32
#include <windows.h>
#include <io.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#include <limits.h>
#else
#include <limits.h>
#endif

/* SHA-256 (FIPS 180-4), small enough to carry instead of linking a
 * crypto library for one checksum. */
typedef struct {
    uint32_t state[8];
    uint64_t bits;
    unsigned char block[64];
    size_t block_len;
} Sha256;

static const uint32_t sha256_k[64] = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
    0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
    0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
    0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
    0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
    0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
    0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
    0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u
};

static uint32_t rotr32(uint32_t x, unsigned n) {
    return (x >> n) | (x << (32u - n));
}

static void sha256_transform(Sha256 *ctx, const unsigned char *data) {
    uint32_t w[64];
    for (int i = 0; i < 16; i++) {
        w[i] = ((uint32_t)data[i * 4] << 24) | ((uint32_t)data[i * 4 + 1] << 16) |
               ((uint32_t)data[i * 4 + 2] << 8) | (uint32_t)data[i * 4 + 3];
    }
    for (int i = 16; i < 64; i++) {
        uint32_t s0 = rotr32(w[i - 15], 7) ^ rotr32(w[i - 15], 18) ^ (w[i - 15] >> 3);
        uint32_t s1 = rotr32(w[i - 2], 17) ^ rotr32(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    uint32_t a = ctx->state[0], b = ctx->state[1], c = ctx->state[2], d = ctx->state[3];
    uint32_t e = ctx->state[4], f = ctx->state[5], g = ctx->state[6], h = ctx->state[7];
    for (int i = 0; i < 64; i++) {
        uint32_t s1 = rotr32(e, 6) ^ rotr32(e, 11) ^ rotr32(e, 25);
        uint32_t ch = (e & f) ^ (~e & g);
        uint32_t t1 = h + s1 + ch + sha256_k[i] + w[i];
        uint32_t s0 = rotr32(a, 2) ^ rotr32(a, 13) ^ rotr32(a, 22);
        uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        uint32_t t2 = s0 + maj;
        h = g; g = f; f = e; e = d + t1;
        d = c; c = b; b = a; a = t1 + t2;
    }
    ctx->state[0] += a; ctx->state[1] += b; ctx->state[2] += c; ctx->state[3] += d;
    ctx->state[4] += e; ctx->state[5] += f; ctx->state[6] += g; ctx->state[7] += h;
}

static void sha256_init(Sha256 *ctx) {
    ctx->state[0] = 0x6a09e667u; ctx->state[1] = 0xbb67ae85u;
    ctx->state[2] = 0x3c6ef372u; ctx->state[3] = 0xa54ff53au;
    ctx->state[4] = 0x510e527fu; ctx->state[5] = 0x9b05688cu;
    ctx->state[6] = 0x1f83d9abu; ctx->state[7] = 0x5be0cd19u;
    ctx->bits = 0;
    ctx->block_len = 0;
}

static void sha256_update(Sha256 *ctx, const unsigned char *data, size_t len) {
    ctx->bits += (uint64_t)len * 8u;
    while (len > 0) {
        size_t take = 64 - ctx->block_len;
        if (take > len) take = len;
        memcpy(ctx->block + ctx->block_len, data, take);
        ctx->block_len += take;
        data += take;
        len -= take;
        if (ctx->block_len == 64) {
            sha256_transform(ctx, ctx->block);
            ctx->block_len = 0;
        }
    }
}

static void sha256_final(Sha256 *ctx, unsigned char digest[32]) {
    uint64_t bits = ctx->bits;
    unsigned char pad = 0x80;
    sha256_update(ctx, &pad, 1);
    unsigned char zero = 0;
    while (ctx->block_len != 56) sha256_update(ctx, &zero, 1);
    unsigned char len_bytes[8];
    for (int i = 0; i < 8; i++) len_bytes[i] = (unsigned char)(bits >> (56 - i * 8));
    /* Feed the length without counting it in ctx->bits again. */
    for (int i = 0; i < 8; i++) {
        ctx->block[ctx->block_len++] = len_bytes[i];
        if (ctx->block_len == 64) {
            sha256_transform(ctx, ctx->block);
            ctx->block_len = 0;
        }
    }
    for (int i = 0; i < 8; i++) {
        digest[i * 4] = (unsigned char)(ctx->state[i] >> 24);
        digest[i * 4 + 1] = (unsigned char)(ctx->state[i] >> 16);
        digest[i * 4 + 2] = (unsigned char)(ctx->state[i] >> 8);
        digest[i * 4 + 3] = (unsigned char)ctx->state[i];
    }
}

void cast_sha256_hex(const unsigned char *data, size_t len, String *out_hex) {
    Sha256 ctx;
    sha256_init(&ctx);
    sha256_update(&ctx, data, len);
    unsigned char digest[32];
    sha256_final(&ctx, digest);
    string_clear(out_hex);
    for (int i = 0; i < 32; i++) string_append_fmt(out_hex, "%02x", digest[i]);
}

static bool sha256_file_hex(const char *path, String *out_hex) {
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    Sha256 ctx;
    sha256_init(&ctx);
    unsigned char buf[65536];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) sha256_update(&ctx, buf, n);
    bool ok = ferror(f) == 0;
    fclose(f);
    if (!ok) return false;
    unsigned char digest[32];
    sha256_final(&ctx, digest);
    string_clear(out_hex);
    for (int i = 0; i < 32; i++) string_append_fmt(out_hex, "%02x", digest[i]);
    return true;
}

/* Minimal GitHub releases JSON reader: find each "tag_name", then the
 * first "draft" and "prerelease" booleans after it, which GitHub
 * emits before the release body. Channel rule: a prerelease build
 * follows prereleases and stable, a stable build follows stable
 * only, so beta users land on v0.1.0 and never get pushed back onto
 * a later beta. Drafts never count. */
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

static bool self_exe_path(String *out_path) {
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
    if (!self_exe_path(&exe)) {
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
    String dir = string_create(exe.data);
    char *slash = strrchr(dir.data, '/');
    char *backslash = strrchr(dir.data, '\\');
    char *cut = slash > backslash ? slash : backslash;
    String base = string_create(NULL);
    fs_path_basename(exe.data, &base);
    if (cut && cut != dir.data) {
        *cut = '\0';
        dir.len = strlen(dir.data);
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

static const char *self_asset_name(void) {
#if defined(_WIN32) && defined(__x86_64__)
    return "cast-x86_64-pc-windows-gnu.zip";
#elif defined(__linux__) && defined(__x86_64__)
    return "cast-x86_64-unknown-linux-gnu.tar.gz";
#else
    return NULL;
#endif
}

static const char *self_binary_name(void) {
#ifdef _WIN32
    return "cast.exe";
#else
    return "cast";
#endif
}

static long self_pid(void) {
#ifdef _WIN32
    return (long)GetCurrentProcessId();
#else
    return (long)getpid();
#endif
}

/* Prefer the OS-shipped curl.exe/tar.exe on Windows: an MSYS2 PATH
 * puts GNU tar first, which cannot read the release zip. */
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

static bool download_file(const char *url, const char *dst, bool github_api, String *out_error) {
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

static void join_url(const char *base, const char *child, String *out_url) {
    string_clear(out_url);
    string_append_str(out_url, base);
    if (out_url->len > 0 && out_url->data[out_url->len - 1] != '/') {
        string_append_char(out_url, '/');
    }
    string_append_str(out_url, child[0] == '/' ? child + 1 : child);
}

static bool expected_checksum(const char *sums_path, const char *asset, String *out_hex) {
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

static bool extract_archive(const char *archive, const char *dir, String *out_error) {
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

static bool downloaded_version_matches(const char *binary, const char *tag) {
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

static void installer_hint(void) {
#ifdef _WIN32
    print_help_hint("rerun the installer: irm https://raw.githubusercontent.com/farhaanaliii/cast/main/install.ps1 | iex");
#else
    print_help_hint("rerun the installer: curl -LsSf https://raw.githubusercontent.com/farhaanaliii/cast/main/install.sh | sh");
#endif
}

static bool dir_writable(const char *dir) {
    String probe = string_create(NULL);
    fs_path_join(dir, ".cast-update-probe", &probe);
    string_append_fmt(&probe, "-%ld", self_pid());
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

static bool replace_binary(const char *downloaded, const char *exe, String *out_error) {
    String dir = string_create(exe);
    char *slash = strrchr(dir.data, '/');
    char *backslash = strrchr(dir.data, '\\');
    char *cut = slash > backslash ? slash : backslash;
    if (!cut || cut == dir.data) {
        string_append_fmt(out_error, "cannot find the directory of `%s`", exe);
        string_free(&dir);
        return false;
    }
    *cut = '\0';
    dir.len = strlen(dir.data);

    String staging = string_create(NULL);
    fs_path_join(dir.data, ".cast-new", &staging);
    string_append_fmt(&staging, "-%ld", self_pid());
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
        string_append_fmt(&old, "%s.old-%ld", exe, self_pid());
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

bool cmd_self_update(bool check_only) {
    const char *asset = self_asset_name();
    if (!asset) {
        print_error("no prebuilt cast for this platform, build from source instead");
        return false;
    }
    const char *repo = getenv("CAST_REPO");
    if (!repo || repo[0] == '\0') repo = "farhaanaliii/cast";
    const char *base = getenv("CAST_SELF_UPDATE_BASE");
    if (base && base[0] == '\0') base = NULL;

    String exe = string_create(NULL);
    if (!self_exe_path(&exe)) {
        print_error("cannot find the running cast binary");
        string_free(&exe);
        return false;
    }
    String exe_dir = string_create(exe.data);
    char *slash = strrchr(exe_dir.data, '/');
    char *backslash = strrchr(exe_dir.data, '\\');
    char *cut = slash > backslash ? slash : backslash;
    if (cut && cut != exe_dir.data) {
        *cut = '\0';
        exe_dir.len = strlen(exe_dir.data);
    }
    if (!check_only && !dir_writable(exe_dir.data)) {
        print_error("cannot write to `%s`, self update needs a writable install directory", exe_dir.data);
        installer_hint();
        string_free(&exe_dir);
        string_free(&exe);
        return false;
    }

    const char *temp_base = getenv("TMPDIR");
    if (!temp_base || temp_base[0] == '\0') temp_base = getenv("TEMP");
    if (!temp_base || temp_base[0] == '\0') temp_base = getenv("TMP");
    if (!temp_base || temp_base[0] == '\0') temp_base = exe_dir.data;
    String tmp = string_create(NULL);
    fs_path_join(temp_base, ".cast-update", &tmp);
    string_append_fmt(&tmp, "-%ld", self_pid());
    (void)fs_remove_all(tmp.data);
    String err = string_create(NULL);
    if (!fs_mkdir_p_error(tmp.data, &err)) {
        print_error("could not create update directory %s", err.data);
        string_free(&err);
        string_free(&tmp);
        string_free(&exe_dir);
        string_free(&exe);
        return false;
    }
    string_free(&err);

    bool ok = false;
    String tag = string_create(NULL);
    String api_url = string_create(NULL);
    if (base) {
        join_url(base, "releases.json", &api_url);
    } else {
        string_append_fmt(&api_url, "https://api.github.com/repos/%s/releases?per_page=30", repo);
    }

    print_status("Checking", COLOR_BOLD_CYAN, "for updates");
    String releases_path = string_create(NULL);
    fs_path_join(tmp.data, "releases.json", &releases_path);
    err = string_create(NULL);
    if (!download_file(api_url.data, releases_path.data, base == NULL, &err)) {
        print_error("%s", err.data);
        goto done;
    }
    String json = string_create(NULL);
    if (!fs_read_file(releases_path.data, &json)) {
        print_error("could not read the release list");
        string_free(&json);
        goto done;
    }
    bool selected = cast_self_select_release(json.data, CAST_VERSION, &tag);
    string_free(&json);
    if (!selected) {
        print_error("no cast release found for this channel");
        goto done;
    }
    if (cast_version_compare(tag.data, CAST_VERSION) != 1) {
        print_status("Finished", COLOR_BOLD_GREEN, "cast is up to date (v%s)", CAST_VERSION);
        ok = true;
        goto done;
    }
    if (check_only) {
        print_status("Available", COLOR_BOLD_CYAN, "cast %s (run `cast self update`)", tag.data);
        ok = true;
        goto done;
    }

    String download_base = string_create(NULL);
    if (base) {
        join_url(base, tag.data, &download_base);
    } else {
        string_append_fmt(&download_base, "https://github.com/%s/releases/download/%s", repo, tag.data);
    }
    String asset_url = string_create(NULL);
    join_url(download_base.data, asset, &asset_url);
    String sums_url = string_create(NULL);
    join_url(download_base.data, "SHA256SUMS.txt", &sums_url);
    string_free(&download_base);

    print_status("Downloading", COLOR_BOLD_CYAN, "cast %s", tag.data);
    String archive_path = string_create(NULL);
    fs_path_join(tmp.data, asset, &archive_path);
    String sums_path = string_create(NULL);
    fs_path_join(tmp.data, "SHA256SUMS.txt", &sums_path);
    string_clear(&err);
    if (!download_file(asset_url.data, archive_path.data, false, &err) ||
        !download_file(sums_url.data, sums_path.data, false, &err)) {
        print_error("%s", err.data);
        string_free(&asset_url);
        string_free(&sums_url);
        string_free(&archive_path);
        string_free(&sums_path);
        goto done;
    }
    string_free(&asset_url);
    string_free(&sums_url);

    String expected = string_create(NULL);
    String actual = string_create(NULL);
    if (!expected_checksum(sums_path.data, asset, &expected)) {
        print_error("`%s` not found in SHA256SUMS.txt", asset);
        string_free(&expected);
        string_free(&actual);
        string_free(&archive_path);
        string_free(&sums_path);
        goto done;
    }
    if (!sha256_file_hex(archive_path.data, &actual) || !string_equals(&actual, expected.data)) {
        print_error("checksum mismatch for `%s`, not installing", asset);
        string_free(&expected);
        string_free(&actual);
        string_free(&archive_path);
        string_free(&sums_path);
        goto done;
    }
    string_free(&expected);
    string_free(&actual);
    string_free(&sums_path);

    string_clear(&err);
    if (!extract_archive(archive_path.data, tmp.data, &err)) {
        print_error("%s", err.data);
        string_free(&archive_path);
        goto done;
    }
    string_free(&archive_path);

    String downloaded = string_create(NULL);
    fs_path_join(tmp.data, self_binary_name(), &downloaded);
    if (!fs_is_file(downloaded.data)) {
        print_error("release archive does not contain `%s`", self_binary_name());
        string_free(&downloaded);
        goto done;
    }
#ifndef _WIN32
    (void)chmod(downloaded.data, 0755);
#endif
    if (!downloaded_version_matches(downloaded.data, tag.data)) {
        print_error("downloaded binary does not report version %s, not installing", tag.data);
        string_free(&downloaded);
        goto done;
    }

    print_status("Installing", COLOR_BOLD_GREEN, "cast %s", tag.data);
    string_clear(&err);
    if (!replace_binary(downloaded.data, exe.data, &err)) {
        print_error("%s", err.data);
        installer_hint();
        string_free(&downloaded);
        goto done;
    }
    string_free(&downloaded);
    print_status("Finished", COLOR_BOLD_GREEN, "cast updated to %s", tag.data);
    ok = true;

done:
    string_free(&err);
    string_free(&releases_path);
    string_free(&api_url);
    string_free(&tag);
    (void)fs_remove_all(tmp.data);
    string_free(&tmp);
    string_free(&exe_dir);
    string_free(&exe);
    return ok;
}
