#include "dependencies_internal.h"
#include "fs.h"
#include "process.h"
#include "manifest_internal.h"
#include <string.h>
#include <ctype.h>
#include <stdlib.h>

static void split_flags(const char *text, Array *out_flags) {
    String token = string_create(NULL);
    char quote = '\0';
    for (const char *p = text; *p; p++) {
        if (quote != '\0') {
            if (*p == quote) {
                quote = '\0';
            } else if (*p == '\\' && p[1] != '\0') {
                string_append_char(&token, p[1]);
                p++;
            } else {
                string_append_char(&token, *p);
            }
        } else if (*p == '"' || *p == '\'') {
            quote = *p;
        } else if (*p == '\\' && p[1] != '\0') {
            string_append_char(&token, p[1]);
            p++;
        } else if (isspace((unsigned char)*p)) {
            if (token.len > 0) {
                string_array_push(out_flags, token.data);
                string_clear(&token);
            }
        } else {
            string_append_char(&token, *p);
        }
    }
    if (token.len > 0) string_array_push(out_flags, token.data);
    string_free(&token);
}

/* Split a pkg_config entry into package name and optional install
 * hint: "gtk4|install with: sudo apt install libgtk-4-dev". */
static void pkg_config_entry_parts(const char *entry, String *out_name, String *out_hint) {
    const char *bar = strchr(entry, '|');
    if (bar) {
        *out_name = string_create(NULL);
        string_append_fmt(out_name, "%.*s", (int)(bar - entry), entry);
        *out_hint = string_create(bar + 1);
    } else {
        *out_name = string_create(entry);
        *out_hint = string_create(NULL);
    }
}

typedef struct {
    String key;
    String cflags;
    String libs;
} PkgConfigCache;
static PkgConfigCache *pkg_cache = NULL;
static size_t pkg_cache_len = 0;

bool cast_dependencies_resolve_pkg_config(const Manifest *manifest, ResolvedDependencies *out, String *out_error) {
    if (manifest->build.pkg_config.len == 0) return true;

    String cache_key = string_create(NULL);
    String mode_output[2] = { string_create(NULL), string_create(NULL) };
    Array names = string_array_create();
    Array hints = string_array_create();
    String pkg_config_path = string_create(NULL);
    bool ok = false;
    for (size_t i = 0; i < manifest->build.pkg_config.len; i++) {
        const char *entry = (const char *)array_get(&manifest->build.pkg_config, i);
        String name, hint;
        pkg_config_entry_parts(entry, &name, &hint);
        if (!cast_valid_pkg_config_entry(name.data)) {
            string_append_fmt(out_error, "invalid pkg_config package name `%s` in Cast.toml", entry);
            string_free(&name);
            string_free(&hint);
            goto done;
        }
        string_array_push(&names, name.data);
        string_array_push(&hints, hint.data);
        string_free(&name);
        string_free(&hint);
    }

    for (size_t i = 0; i < names.len; i++) string_append_fmt(&cache_key, "%s\n", string_array_get(&names, i));
    for (size_t i = 0; i < pkg_cache_len; i++) {
        if (string_equals(&pkg_cache[i].key, cache_key.data)) {
            split_flags(pkg_cache[i].cflags.data, &out->compile_flags);
            split_flags(pkg_cache[i].libs.data, &out->link_args);
            string_append_line(&out->fingerprint_input, pkg_cache[i].cflags.data);
            string_append_line(&out->fingerprint_input, pkg_cache[i].libs.data);
            string_free(&cache_key);
            ok = true;
            goto done;
        }
    }

    if (!fs_which("pkg-config", &pkg_config_path)) {
        string_append_str(out_error, "`pkg-config` not found on PATH but Cast.toml lists pkg_config packages");
        for (size_t i = 0; i < names.len; i++) {
            const char *hint = string_array_get(&hints, i);
            if (hint[0] != 0) {
                string_append_fmt(out_error, "\n  `%s`: %s", string_array_get(&names, i), hint);
            }
        }
        goto done;
    }

    const char *modes[] = { "--cflags", "--libs" };
    for (size_t mode = 0; mode < 2; mode++) {
        Array args = string_array_create();
        string_array_push(&args, modes[mode]);
        for (size_t i = 0; i < names.len; i++) {
            string_array_push(&args, string_array_get(&names, i));
        }
        ProcessResult res = process_run(pkg_config_path.data, &args);
        string_array_free(&args);
        if (res.exit_code != 0) {
            process_result_free(&res);
            /* Name each missing package with its install hint. */
            bool named = false;
            for (size_t i = 0; i < names.len; i++) {
                Array exists_args = string_array_create();
                string_array_push_many(&exists_args, "--exists", string_array_get(&names, i), NULL);
                ProcessResult exists = process_run(pkg_config_path.data, &exists_args);
                string_array_free(&exists_args);
                bool missing = exists.exit_code != 0;
                process_result_free(&exists);
                if (!missing) continue;
                if (!named) {
                    string_append_str(out_error, "pkg-config package not found:");
                    named = true;
                }
                const char *hint = string_array_get(&hints, i);
                bool has_hint = hint[0] != 0;
                string_append_fmt(out_error, "\n  `%s`%s%s", string_array_get(&names, i),
                                  has_hint ? " - " : "", has_hint ? hint : "");
            }
            if (!named) {
                string_append_fmt(out_error, "pkg-config %s failed for package `%s`", modes[mode], string_array_get(&names, 0));
            }
            goto done;
        }
        string_append_str(&mode_output[mode], res.stdout_buf.data);
        split_flags(res.stdout_buf.data, mode == 0 ? &out->compile_flags : &out->link_args);
        string_append_line(&out->fingerprint_input, res.stdout_buf.data);
        process_result_free(&res);
    }

    pkg_cache = realloc(pkg_cache, (pkg_cache_len + 1) * sizeof(PkgConfigCache));
    pkg_cache[pkg_cache_len].key = string_clone(&cache_key);
    pkg_cache[pkg_cache_len].cflags = string_clone(&mode_output[0]);
    pkg_cache[pkg_cache_len].libs = string_clone(&mode_output[1]);
    pkg_cache_len++;
    ok = true;
done:
    string_free(&cache_key);
    string_free(&mode_output[0]);
    string_free(&mode_output[1]);
    string_free(&pkg_config_path);
    string_array_free(&names);
    string_array_free(&hints);
    return ok;
}
