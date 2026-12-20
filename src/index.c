#include "registry_internal.h"
#include "fs.h"
#include "toml.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdint.h>

void cast_index_free(CastIndex *index) {
    string_free(&index->name);
    string_free(&index->upstream);
    string_free(&index->git);
    for (size_t i = 0; i < index->entries.len; i++) {
        CastIndexEntry *entry = (CastIndexEntry *)array_get(&index->entries, i);
        string_free(&entry->version);
        string_free(&entry->tag);
        string_free(&entry->rev);
        recipe_free(&entry->recipe);
        free(entry);
    }
    array_free(&index->entries);
}

bool cast_index_load(const char *index_dir, const char *dep_name, CastIndex *out_index, String *out_error) {
    String index_sub = string_create(NULL);
    fs_path_join(index_dir, "index", &index_sub);
    String file_name = string_create(NULL);
    string_append_fmt(&file_name, "%s.toml", dep_name);
    String path = string_create(NULL);
    fs_path_join(index_sub.data, file_name.data, &path);
    string_free(&index_sub);
    string_free(&file_name);

    out_index->name = string_create(NULL);
    out_index->upstream = string_create(NULL);
    out_index->git = string_create(NULL);
    out_index->entries = array_create(4);

    String content = string_create(NULL);
    if (!fs_read_file(path.data, &content)) {
        string_append_fmt(out_error, "dependency `%s` is not in the registry index: no file `%s`", dep_name, path.data);
        string_free(&content);
        string_free(&path);
        cast_index_free(out_index);
        return false;
    }
    TomlDoc doc;
    if (!toml_parse_content(&content, path.data, "index entry", "", &doc, out_error)) {
        string_free(&path);
        cast_index_free(out_index);
        return false;
    }

    String context = string_create(NULL);
    string_append_fmt(&context, "invalid index entry in `%s`", path.data);
    bool ok = true;
    const TomlSection *root = toml_get_section(&doc, "");
    static const char *const root_keys[] = { "name", "upstream", "git" };
    for (size_t i = 0; ok && root && i < root->pairs.len; i++) {
        const TomlPair *pair = (const TomlPair *)array_get(&root->pairs, i);
        bool known = false;
        for (size_t k = 0; k < 3; k++)
            if (strcmp(pair->key, root_keys[k]) == 0) known = true;
        if (!known) {
            string_append_fmt(out_error, "%s: line %d: unknown key `%s`", context.data, pair->line, pair->key);
            ok = false;
        } else if (pair->type != TOML_STRING || pair->s_val[0] == 0) {
            string_append_fmt(out_error, "%s: line %d: key `%s` must be a non-empty string", context.data, pair->line, pair->key);
            ok = false;
        }
    }
    for (size_t k = 0; ok && k < 3; k++) {
        if (!root || !toml_find_pair(root, root_keys[k])) {
            string_append_fmt(out_error, "%s: missing required key `%s`", context.data, root_keys[k]);
            ok = false;
        }
    }
    if (ok) {
        string_free(&out_index->name);
        out_index->name = string_create(toml_require_pair(root, "name")->s_val);
        string_free(&out_index->upstream);
        out_index->upstream = string_create(toml_require_pair(root, "upstream")->s_val);
        string_free(&out_index->git);
        out_index->git = string_create(toml_require_pair(root, "git")->s_val);
        if (!string_equals(&out_index->name, dep_name)) {
            string_append_fmt(out_error, "%s: index name `%s` does not match dependency `%s`", context.data, out_index->name.data, dep_name);
            ok = false;
        } else if (!cast_valid_remote(out_index->git.data) || !cast_valid_remote(out_index->upstream.data)) {
            string_append_fmt(out_error, "%s: `git` and `upstream` must be valid git URLs or paths without credentials", context.data);
            ok = false;
        }
    }

    static const char *const entry_keys[] = { "version", "tag", "rev", "lang", "edition", "target_type",
                                              "sources", "exclude", "include_dirs", "defines", "flags", "libs", "pkg_config", "depends", "public_defines", "ldflags", "subsystem", "resources" };
    for (size_t i = 0; ok && i < doc.sections.len; i++) {
        const TomlSection *sec = (const TomlSection *)array_get(&doc.sections, i);
        if (sec->name[0] == 0) continue;
        if (!sec->array_table && strncmp(sec->name, "versions.", 9) == 0) {
            if (out_index->entries.len == 0) {
                string_append_fmt(out_error, "%s: line %d: section [%s] has no [[versions]] entry before it", context.data, sec->line, sec->name);
                ok = false;
                break;
            }
            CastIndexEntry *entry = (CastIndexEntry *)array_get(&out_index->entries, out_index->entries.len - 1);
            if (!recipe_parse_subsection(sec, "versions", context.data, &entry->recipe, out_error)) {
                ok = false;
                break;
            }
            continue;
        }
        if (!sec->array_table || strcmp(sec->name, "versions") != 0) {
            string_append_fmt(out_error, "%s: line %d: unknown section [%s], expected [[versions]]", context.data, sec->line, sec->name);
            ok = false;
            break;
        }
        for (size_t j = 0; ok && j < sec->pairs.len; j++) {
            const TomlPair *pair = (const TomlPair *)array_get(&sec->pairs, j);
            bool known = false;
            for (size_t k = 0; k < sizeof(entry_keys) / sizeof(entry_keys[0]); k++) {
                if (strcmp(pair->key, entry_keys[k]) == 0) known = true;
            }
            if (!known) {
                string_append_fmt(out_error, "%s: line %d: unknown key `%s` in [[versions]]", context.data, pair->line, pair->key);
                ok = false;
            }
        }
        if (!ok) break;
        const TomlPair *version_pair = toml_find_pair(sec, "version");
        const TomlPair *tag_pair = toml_find_pair(sec, "tag");
        const TomlPair *rev_pair = toml_find_pair(sec, "rev");
        if (!version_pair) {
            string_append_fmt(out_error, "%s: line %d: [[versions]] entry is missing required key `version`", context.data, sec->line);
            ok = false;
        } else if (version_pair->type != TOML_STRING || version_pair->s_val[0] == 0) {
            string_append_fmt(out_error, "%s: line %d: key `version` in [[versions]] must be a non-empty string", context.data, version_pair->line);
            ok = false;
        } else if (!tag_pair && !rev_pair) {
            string_append_fmt(out_error, "%s: line %d: [[versions]] entry must set `tag`, `rev`, or both", context.data, sec->line);
            ok = false;
        } else if (tag_pair && (tag_pair->type != TOML_STRING || tag_pair->s_val[0] == 0)) {
            string_append_fmt(out_error, "%s: line %d: key `tag` in [[versions]] must be a non-empty string", context.data, tag_pair->line);
            ok = false;
        } else if (rev_pair && (rev_pair->type != TOML_STRING || rev_pair->s_val[0] == 0)) {
            string_append_fmt(out_error, "%s: line %d: key `rev` in [[versions]] must be a non-empty string", context.data, rev_pair->line);
            ok = false;
        }
        if (!ok) break;
        const char *version = version_pair->s_val;
        const char *tag = tag_pair ? tag_pair->s_val : NULL;
        const char *rev = rev_pair ? rev_pair->s_val : NULL;
        if (tag && !cast_valid_tag(tag)) {
            string_append_fmt(out_error, "%s: line %d: key `tag` in [[versions]] is not a valid git tag name", context.data, tag_pair->line);
            ok = false;
            break;
        }
        if (rev && !cast_valid_rev(rev, true)) {
            string_append_fmt(out_error, "%s: line %d: key `rev` in [[versions]] must be a full commit hash", context.data, rev_pair->line);
            ok = false;
            break;
        }
        for (size_t j = 0; j < out_index->entries.len; j++) {
            const CastIndexEntry *existing = (const CastIndexEntry *)array_get(&out_index->entries, j);
            if (string_equals(&existing->version, version)) {
                string_append_fmt(out_error, "%s: line %d: duplicate version `%s` in [[versions]]", context.data, sec->line, version);
                ok = false;
            }
        }
        if (!ok) break;
        CastIndexEntry *entry = malloc(sizeof(CastIndexEntry));
        entry->version = string_create(version);
        entry->tag = string_create(tag ? tag : "");
        entry->rev = string_create(rev ? rev : "");
        string_to_lower(&entry->rev);
        entry->line = sec->line;
        if (!recipe_parse_section(sec, context.data, &entry->recipe, out_error)) {
            string_free(&entry->version);
            string_free(&entry->tag);
            string_free(&entry->rev);
            free(entry);
            ok = false;
            break;
        }
        array_push(&out_index->entries, entry);
    }
    for (size_t i = 0; ok && i < out_index->entries.len; i++) {
        const CastIndexEntry *entry = (const CastIndexEntry *)array_get(&out_index->entries, i);
        if (!recipe_validate_complete(&entry->recipe, context.data, "[[versions]]", entry->line, out_error)) ok = false;
    }
    if (ok && out_index->entries.len == 0) {
        string_append_fmt(out_error, "%s: no [[versions]] entries", context.data);
        ok = false;
    }
    string_free(&context);
    toml_free(&doc);
    string_free(&path);
    if (!ok) cast_index_free(out_index);
    return ok;
}

const CastIndexEntry *cast_index_find(const CastIndex *index, const char *version) {
    for (size_t i = 0; i < index->entries.len; i++) {
        const CastIndexEntry *entry = (const CastIndexEntry *)array_get(&index->entries, i);
        if (string_equals(&entry->version, version)) return entry;
    }
    return NULL;
}

bool cast_index_highest_version(const CastIndex *index, String *out_version) {
    string_clear(out_version);
    for (size_t i = 0; i < index->entries.len; i++) {
        const CastIndexEntry *entry = (const CastIndexEntry *)array_get(&index->entries, i);
        if (out_version->len == 0 || cast_version_compare(entry->version.data, out_version->data) == 1) {
            string_clear(out_version);
            string_append_str(out_version, entry->version.data);
        }
    }
    return out_version->len > 0;
}
