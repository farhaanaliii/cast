#include "commands_internal.h"
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

/* Line-based Cast.toml edits for cast add/remove. The manifest is
 * user text: comments, ordering, and formatting outside the edited
 * dependency stay exactly as written. */

typedef struct {
    Array lines;
    bool crlf;
} TextLines;

static void text_split(const char *content, TextLines *out) {
    out->lines = string_array_create();
    out->crlf = strstr(content, "\r\n") != NULL;
    String line = string_create(NULL);
    for (const char *p = content;; p++) {
        if (*p == '\n' || *p == '\0') {
            if (line.len > 0 && line.data[line.len - 1] == '\r') {
                line.len--;
                line.data[line.len] = '\0';
            }
            if (*p == '\n' || line.len > 0) string_array_push(&out->lines, line.data);
            string_clear(&line);
            if (*p == '\0') break;
        } else {
            string_append_char(&line, *p);
        }
    }
    string_free(&line);
}

static void text_join(const TextLines *text, String *out) {
    string_clear(out);
    const char *newline = text->crlf ? "\r\n" : "\n";
    for (size_t i = 0; i < text->lines.len; i++) {
        string_append_str(out, string_array_get(&text->lines, i));
        string_append_str(out, newline);
    }
}

static void text_free(TextLines *text) {
    string_array_free(&text->lines);
}

static void line_insert(TextLines *text, size_t index, const char *line) {
    array_push(&text->lines, NULL);
    for (size_t i = text->lines.len - 1; i > index; i--) {
        text->lines.items[i] = text->lines.items[i - 1];
    }
    text->lines.items[index] = strdup(line);
}

static void line_remove(TextLines *text, size_t index) {
    free(text->lines.items[index]);
    for (size_t i = index + 1; i < text->lines.len; i++) {
        text->lines.items[i - 1] = text->lines.items[i];
    }
    text->lines.len--;
}

static void line_replace(TextLines *text, size_t index, const char *line) {
    free(text->lines.items[index]);
    text->lines.items[index] = strdup(line);
}

static const char *skip_space(const char *p) {
    while (*p == ' ' || *p == '\t') p++;
    return p;
}

/* Section name of a `[section]` header line, or NULL. The returned
 * String is caller-owned. */
static bool section_name(const char *line, String *out_name) {
    string_clear(out_name);
    const char *p = skip_space(line);
    if (p[0] != '[' || p[1] == '[') return false;
    const char *close = strchr(p, ']');
    if (!close) return false;
    const char *start = skip_space(p + 1);
    const char *end = close;
    while (end > start && (end[-1] == ' ' || end[-1] == '\t')) end--;
    if (end == start) return false;
    string_append_fmt(out_name, "%.*s", (int)(end - start), start);
    return true;
}

static bool key_is(const char *line, const char *key) {
    const char *p = skip_space(line);
    size_t len = strlen(key);
    if (strncmp(p, key, len) != 0) return false;
    p = skip_space(p + len);
    return *p == '=';
}

/* Range [start, end) of a section: header line to the line before
 * the next header. Returns false when absent. */
static bool section_range(const TextLines *text, const char *name, size_t *out_start, size_t *out_end) {
    String current = string_create(NULL);
    bool found = false;
    for (size_t i = 0; i < text->lines.len; i++) {
        if (!section_name(string_array_get(&text->lines, i), &current)) continue;
        if (!found && string_equals(&current, name)) {
            *out_start = i;
            found = true;
        } else if (found) {
            *out_end = i;
            string_free(&current);
            return true;
        }
    }
    string_free(&current);
    if (found) *out_end = text->lines.len;
    return found;
}

static bool dependency_pair_index(const TextLines *text, const char *name, size_t *out_index) {
    size_t start = 0;
    size_t end = 0;
    if (!section_range(text, "dependencies", &start, &end)) return false;
    for (size_t i = start + 1; i < end; i++) {
        if (key_is(string_array_get(&text->lines, i), name)) {
            *out_index = i;
            return true;
        }
    }
    return false;
}

static void append_dependency_section(TextLines *text, const char *name, const char *version, const char *registry_name) {
    if (text->lines.len > 0 && string_array_get(&text->lines, text->lines.len - 1)[0] != '\0') {
        line_insert(text, text->lines.len, "");
    }
    String line = string_create(NULL);
    string_append_fmt(&line, "[dependencies.%s]", name);
    line_insert(text, text->lines.len, line.data);
    string_clear(&line);
    string_append_fmt(&line, "version = \"%s\"", version);
    line_insert(text, text->lines.len, line.data);
    if (strcmp(registry_name, CAST_DEFAULT_REGISTRY_NAME) != 0) {
        string_clear(&line);
        string_append_fmt(&line, "registry = \"%s\"", registry_name);
        line_insert(text, text->lines.len, line.data);
    }
    string_free(&line);
}

bool cast_manifest_text_add_dependency(String *content, const char *name, const char *version, const char *registry_name) {
    TextLines text;
    text_split(content->data, &text);
    bool shorthand = strcmp(registry_name, CAST_DEFAULT_REGISTRY_NAME) == 0 && cast_version_shorthand(version);
    String section = string_create(NULL);
    string_append_fmt(&section, "dependencies.%s", name);
    size_t start = 0;
    size_t end = 0;
    String line = string_create(NULL);
    if (section_range(&text, section.data, &start, &end)) {
        /* Update version and registry in place, keeping any recipe. */
        size_t version_index = 0;
        size_t registry_index = 0;
        bool has_version = false;
        bool has_registry = false;
        for (size_t i = start + 1; i < end; i++) {
            const char *current = string_array_get(&text.lines, i);
            if (key_is(current, "version")) {
                version_index = i;
                has_version = true;
            } else if (key_is(current, "registry")) {
                registry_index = i;
                has_registry = true;
            }
        }
        string_append_fmt(&line, "version = \"%s\"", version);
        if (has_version) {
            line_replace(&text, version_index, line.data);
        } else {
            line_insert(&text, start + 1, line.data);
            if (has_registry) registry_index++;
            version_index = start + 1;
        }
        if (strcmp(registry_name, CAST_DEFAULT_REGISTRY_NAME) == 0) {
            if (has_registry) line_remove(&text, registry_index);
        } else {
            string_clear(&line);
            string_append_fmt(&line, "registry = \"%s\"", registry_name);
            if (has_registry) {
                line_replace(&text, registry_index, line.data);
            } else {
                line_insert(&text, version_index + 1, line.data);
            }
        }
    } else {
        size_t pair_index = 0;
        bool has_pair = dependency_pair_index(&text, name, &pair_index);
        if (shorthand) {
            string_append_fmt(&line, "%s = \"%s\"", name, version);
            if (has_pair) {
                line_replace(&text, pair_index, line.data);
            } else if (section_range(&text, "dependencies", &start, &end)) {
                line_insert(&text, end, line.data);
            } else {
                if (text.lines.len > 0 && string_array_get(&text.lines, text.lines.len - 1)[0] != '\0') {
                    line_insert(&text, text.lines.len, "");
                }
                line_insert(&text, text.lines.len, "[dependencies]");
                line_insert(&text, text.lines.len, line.data);
            }
        } else {
            if (has_pair) line_remove(&text, pair_index);
            append_dependency_section(&text, name, version, registry_name);
        }
    }
    string_free(&line);
    string_free(&section);
    text_join(&text, content);
    text_free(&text);
    return true;
}

bool cast_manifest_text_remove_dependency(String *content, const char *name) {
    TextLines text;
    text_split(content->data, &text);
    bool removed = false;
    size_t pair_index = 0;
    if (dependency_pair_index(&text, name, &pair_index)) {
        line_remove(&text, pair_index);
        removed = true;
    }
    String section = string_create(NULL);
    string_append_fmt(&section, "dependencies.%s", name);
    String prefix = string_create(NULL);
    string_append_fmt(&prefix, "dependencies.%s.", name);
    size_t i = 0;
    while (i < text.lines.len) {
        String current = string_create(NULL);
        bool is_section = section_name(string_array_get(&text.lines, i), &current);
        bool match = is_section && (string_equals(&current, section.data) ||
                                    strncmp(current.data, prefix.data, prefix.len) == 0);
        string_free(&current);
        if (!match) {
            i++;
            continue;
        }
        removed = true;
        line_remove(&text, i);
        while (i < text.lines.len) {
            String next = string_create(NULL);
            bool next_is_section = section_name(string_array_get(&text.lines, i), &next);
            string_free(&next);
            if (next_is_section) break;
            line_remove(&text, i);
        }
    }
    string_free(&section);
    string_free(&prefix);
    if (removed) text_join(&text, content);
    text_free(&text);
    return removed;
}
