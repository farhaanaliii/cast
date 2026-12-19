#include "registry_internal.h"
#include "fs.h"
#include "process.h"
#include "toml.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdint.h>

void cast_lock_entry_free(CastLockEntry *entry) {
    string_free(&entry->name);
    string_free(&entry->source);
    string_free(&entry->version);
    string_free(&entry->git);
    string_free(&entry->tag);
    string_free(&entry->rev);
    string_free(&entry->recipe_hash);
    free(entry);
}

bool cast_lock_load(const char *root_dir, Array *out_entries, bool *out_exists, String *out_error) {
    *out_entries = array_create(4);
    String path = string_create(NULL);
    fs_path_join(root_dir, "Cast.lock", &path);
    *out_exists = fs_exists(path.data);
    if (!*out_exists) {
        string_free(&path);
        return true;
    }
    String content = string_create(NULL);
    if (!fs_read_file(path.data, &content)) {
        string_append_fmt(out_error, "could not read lockfile `%s`", path.data);
        string_free(&content);
        string_free(&path);
        array_free(out_entries);
        *out_entries = (Array){ 0 };
        return false;
    }
    TomlDoc doc;
    String parse_error = string_create(NULL);
    bool parsed = toml_parse(content.data, &doc, &parse_error);
    string_free(&content);
    if (!parsed) {
        string_append_fmt(out_error, "invalid lockfile in `%s`: %s, run `cast update` to rewrite it", path.data, parse_error.data);
        string_free(&parse_error);
        string_free(&path);
        array_free(out_entries);
        *out_entries = (Array){ 0 };
        return false;
    }
    string_free(&parse_error);

    bool ok = true;
    static const char *const keys[] = { "name", "source", "version", "git", "tag", "rev", "recipe_hash" };
    for (size_t i = 0; ok && i < doc.sections.len; i++) {
        const TomlSection *sec = (const TomlSection *)array_get(&doc.sections, i);
        if (sec->name[0] == 0) {
            if (sec->pairs.len > 0) {
                const TomlPair *pair = (const TomlPair *)array_get(&sec->pairs, 0);
                string_append_fmt(out_error, "invalid lockfile in `%s`: line %d: key `%s` is outside [[package]], run `cast update` to rewrite it", path.data, pair->line, pair->key);
                ok = false;
            }
            continue;
        }
        if (!sec->array_table || strcmp(sec->name, "package") != 0) {
            string_append_fmt(out_error, "invalid lockfile in `%s`: line %d: unknown section [%s], expected [[package]], run `cast update` to rewrite it", path.data, sec->line, sec->name);
            ok = false;
            break;
        }
        for (size_t j = 0; ok && j < sec->pairs.len; j++) {
            const TomlPair *pair = (const TomlPair *)array_get(&sec->pairs, j);
            bool known = false;
            for (size_t k = 0; k < sizeof(keys) / sizeof(keys[0]); k++) {
                if (strcmp(pair->key, keys[k]) == 0) known = true;
            }
            if (!known) {
                string_append_fmt(out_error, "invalid lockfile in `%s`: line %d: unknown key `%s` in [[package]], run `cast update` to rewrite it", path.data, pair->line, pair->key);
                ok = false;
            } else if (pair->type != TOML_STRING || pair->s_val[0] == 0) {
                string_append_fmt(out_error, "invalid lockfile in `%s`: line %d: key `%s` in [[package]] must be a non-empty string, run `cast update` to rewrite it", path.data, pair->line, pair->key);
                ok = false;
            }
        }
        if (!ok) break;
        static const char *const required[] = { "name", "source", "git", "rev", "recipe_hash" };
        for (size_t k = 0; ok && k < sizeof(required) / sizeof(required[0]); k++) {
            if (!toml_find_pair(sec, required[k])) {
                string_append_fmt(out_error, "invalid lockfile in `%s`: line %d: [[package]] entry is missing required key `%s`, run `cast update` to rewrite it", path.data, sec->line, required[k]);
                ok = false;
            }
        }
        if (!ok) break;
        const char *source = toml_require_pair(sec, "source")->s_val;
        bool is_git = strcmp(source, "git") == 0;
        bool is_registry = strncmp(source, "registry+", 9) == 0 && source[9] != 0;
        if (!is_git && !is_registry) {
            string_append_fmt(out_error, "invalid lockfile in `%s`: line %d: source `%s` must be \"git\" or \"registry+<name>\", run `cast update` to rewrite it", path.data, sec->line, source);
            ok = false;
            break;
        }
        if (is_registry && !toml_find_pair(sec, "version")) {
            string_append_fmt(out_error, "invalid lockfile in `%s`: line %d: registry package is missing required key `version`, run `cast update` to rewrite it", path.data, sec->line);
            ok = false;
            break;
        }
        if (is_git && toml_find_pair(sec, "version")) {
            string_append_fmt(out_error, "invalid lockfile in `%s`: line %d: git package must not set `version`, run `cast update` to rewrite it", path.data, sec->line);
            ok = false;
            break;
        }
        if (!cast_valid_rev(toml_require_pair(sec, "rev")->s_val, true)) {
            string_append_fmt(out_error, "invalid lockfile in `%s`: line %d: key `rev` in [[package]] must be a full commit hash, run `cast update` to rewrite it", path.data, toml_require_pair(sec, "rev")->line);
            ok = false;
            break;
        }
        const char *hash = toml_require_pair(sec, "recipe_hash")->s_val;
        bool hash_ok = strlen(hash) == 16;
        for (size_t k = 0; hash_ok && k < 16; k++) {
            if (!isxdigit((unsigned char)hash[k])) hash_ok = false;
        }
        if (!hash_ok) {
            string_append_fmt(out_error, "invalid lockfile in `%s`: line %d: key `recipe_hash` in [[package]] must be 16 hex characters, run `cast update` to rewrite it", path.data, toml_require_pair(sec, "recipe_hash")->line);
            ok = false;
            break;
        }
        for (size_t j = 0; j < out_entries->len; j++) {
            const CastLockEntry *existing = (const CastLockEntry *)array_get(out_entries, j);
            if (string_equals(&existing->name, toml_require_pair(sec, "name")->s_val)) {
                string_append_fmt(out_error, "invalid lockfile in `%s`: line %d: duplicate package `%s`, run `cast update` to rewrite it", path.data, sec->line, existing->name.data);
                ok = false;
            }
        }
        if (!ok) break;
        CastLockEntry *entry = malloc(sizeof(CastLockEntry));
        entry->name = string_create(toml_require_pair(sec, "name")->s_val);
        entry->source = string_create(source);
        entry->version = string_create(toml_get_string(sec, "version", ""));
        entry->git = string_create(toml_require_pair(sec, "git")->s_val);
        entry->tag = string_create(toml_get_string(sec, "tag", ""));
        entry->rev = string_create(toml_require_pair(sec, "rev")->s_val);
        entry->recipe_hash = string_create(hash);
        array_push(out_entries, entry);
    }
    toml_free(&doc);
    string_free(&path);
    if (!ok) {
        for (size_t i = 0; i < out_entries->len; i++) cast_lock_entry_free((CastLockEntry *)array_get(out_entries, i));
        array_free(out_entries);
        *out_entries = (Array){ 0 };
    }
    return ok;
}

const CastLockEntry *cast_lock_find(const Array *entries, const char *name) {
    for (size_t i = 0; i < entries->len; i++) {
        const CastLockEntry *entry = (const CastLockEntry *)array_get(entries, i);
        if (string_equals(&entry->name, name)) return entry;
    }
    return NULL;
}

static void append_toml_string(String *out, const char *key, const char *value) {
    string_append_fmt(out, "%s = ", key);
    string_append_char(out, 34);
    for (const char *p = value; *p; p++) {
        if (*p == 34 || *p == 92) string_append_char(out, 92);
        if ((unsigned char)*p < 0x20) {
            string_append_fmt(out, "\\u%04x", (unsigned char)*p);
        } else {
            string_append_char(out, *p);
        }
    }
    string_append_char(out, 34);
    string_append_char(out, 10);
}

static int compare_packages(const void *a, const void *b) {
    const PinnedPackage *pa = *(PinnedPackage *const *)a;
    const PinnedPackage *pb = *(PinnedPackage *const *)b;
    return strcmp(pa->name.data, pb->name.data);
}

bool cast_lock_write(const char *root_dir, Array *packages, String *out_error) {
    if (packages->len > 1) qsort(packages->items, packages->len, sizeof(void *), compare_packages);
    String out = string_create(NULL);
    string_append_str(&out, "# Generated by Cast. Do not edit.");
    string_append_char(&out, 10);
    for (size_t i = 0; i < packages->len; i++) {
        const PinnedPackage *pkg = (const PinnedPackage *)array_get(packages, i);
        string_append_char(&out, 10);
        string_append_str(&out, "[[package]]");
        string_append_char(&out, 10);
        append_toml_string(&out, "name", pkg->name.data);
        append_toml_string(&out, "source", pkg->source.data);
        if (pkg->version.len > 0) append_toml_string(&out, "version", pkg->version.data);
        append_toml_string(&out, "git", pkg->git.data);
        if (pkg->tag.len > 0) append_toml_string(&out, "tag", pkg->tag.data);
        append_toml_string(&out, "rev", pkg->rev.data);
        append_toml_string(&out, "recipe_hash", pkg->recipe_hash.data);
    }
    String path = string_create(NULL);
    fs_path_join(root_dir, "Cast.lock", &path);
    bool ok = fs_write_file(path.data, out.data);
    if (!ok) string_append_fmt(out_error, "could not write lockfile `%s`", path.data);
    string_free(&path);
    string_free(&out);
    return ok;
}
