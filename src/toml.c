#include "toml.h"
#include "colors.h"
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>
#include <stdio.h>

static char *trim_str(char *str) {
    while (isspace((unsigned char)*str)) str++;
    if (*str == 0) return str;
    char *end = str + strlen(str) - 1;
    while (end > str && isspace((unsigned char)*end)) end--;
    end[1] = '\0';
    return str;
}

static bool is_bare_key_char(char c) {
    return isalnum((unsigned char)c) || c == '_' || c == '-';
}

static bool valid_bare_key(const char *key) {
    if (*key == '\0') return false;
    for (const char *p = key; *p; p++) {
        if (!is_bare_key_char(*p)) return false;
    }
    return true;
}

static bool valid_section_name(const char *name) {
    if (*name == '\0') return false;
    const char *segment = name;
    for (const char *p = name; ; p++) {
        if (*p == '.' || *p == '\0') {
            if (p == segment) return false;
            for (const char *q = segment; q < p; q++) {
                if (!is_bare_key_char(*q)) return false;
            }
            if (*p == '\0') return true;
            segment = p + 1;
        }
    }
}

/* Parses one quoted string at *cursor and advances past it. Returns NULL on
   success or a plain reason string on failure. */
static const char *parse_string_at(const char **cursor, char **out_value) {
    const char *p = *cursor;
    if (*p != '"') return "expected a quoted string";
    p++;
    String s = string_create(NULL);
    while (*p && *p != '"') {
        if (*p == '\\') {
            p++;
            if (*p == 'n') string_append_char(&s, '\n');
            else if (*p == 't') string_append_char(&s, '\t');
            else if (*p == 'r') string_append_char(&s, '\r');
            else if (*p == '"' || *p == '\\') string_append_char(&s, *p);
            else {
                string_free(&s);
                return "unsupported escape in string";
            }
        } else {
            string_append_char(&s, *p);
        }
        p++;
    }
    if (*p != '"') {
        string_free(&s);
        return "unclosed string";
    }
    *cursor = p + 1;
    *out_value = s.data ? s.data : strdup("");
    return NULL;
}

static const char *parse_array_value(const char *raw, Array *out_value) {
    const char *p = raw + 1;
    Array arr = string_array_create();
    while (true) {
        while (isspace((unsigned char)*p)) p++;
        if (*p == ']') {
            p++;
            break;
        }
        char *item = NULL;
        const char *reason = parse_string_at(&p, &item);
        if (reason) {
            string_array_free(&arr);
            return reason;
        }
        string_array_push(&arr, item);
        free(item);
        while (isspace((unsigned char)*p)) p++;
        if (*p == ',') {
            p++;
            continue;
        }
        if (*p == ']') {
            p++;
            break;
        }
        string_array_free(&arr);
        return "expected ',' or ']' in array";
    }
    while (isspace((unsigned char)*p)) p++;
    if (*p != '\0') {
        string_array_free(&arr);
        return "unexpected text after array";
    }
    *out_value = arr;
    return NULL;
}

static const char *parse_value(const char *raw, TomlPair *pair) {
    if (raw[0] == '"') {
        const char *cursor = raw;
        const char *reason = parse_string_at(&cursor, &pair->s_val);
        if (reason) return reason;
        while (isspace((unsigned char)*cursor)) cursor++;
        if (*cursor != '\0') {
            free(pair->s_val);
            pair->s_val = NULL;
            return "unexpected text after string";
        }
        pair->type = TOML_STRING;
        return NULL;
    }
    if (raw[0] == '[') {
        pair->type = TOML_ARRAY;
        return parse_array_value(raw, &pair->a_val);
    }
    if (strcmp(raw, "true") == 0 || strcmp(raw, "false") == 0) {
        pair->type = TOML_BOOL;
        pair->b_val = (strcmp(raw, "true") == 0);
        return NULL;
    }
    const char *p = raw;
    if (*p == '-' || *p == '+') p++;
    if (*p == '\0') return "missing value";
    for (; *p; p++) {
        if (!isdigit((unsigned char)*p)) {
            return "invalid value, expected a quoted string, an array of strings, a boolean, or an integer";
        }
    }
    errno = 0;
    char *end = NULL;
    long value = strtol(raw, &end, 10);
    if (errno != 0 || !end || *end != '\0') return "integer value out of range";
    pair->type = TOML_NUMBER;
    pair->n_val = value;
    return NULL;
}

/* True when the array starting at raw has its closing bracket on this text,
   ignoring brackets inside quoted strings. */
static bool array_closed(const char *raw) {
    bool in_quote = false;
    for (const char *p = raw; *p; p++) {
        if (in_quote && *p == '\\') {
            p++;
            if (*p == '\0') return false;
        } else if (*p == '"') {
            in_quote = !in_quote;
        } else if (*p == ']' && !in_quote) {
            return true;
        }
    }
    return false;
}

static TomlSection *create_section(const char *name, int line, bool array_table) {
    TomlSection *sec = malloc(sizeof(TomlSection));
    sec->name = strdup(name);
    sec->line = line;
    sec->array_table = array_table;
    sec->pairs = array_create(8);
    return sec;
}

static void free_pair(void *p) {
    TomlPair *pair = (TomlPair *)p;
    if (!pair) return;
    if (pair->key) free(pair->key);
    if (pair->type == TOML_STRING && pair->s_val) {
        free(pair->s_val);
    } else if (pair->type == TOML_ARRAY) {
        string_array_free(&pair->a_val);
    }
    free(pair);
}

static void free_section(void *s) {
    TomlSection *sec = (TomlSection *)s;
    if (!sec) return;
    if (sec->name) free(sec->name);
    array_free_elements(&sec->pairs, free_pair);
    free(sec);
}

static void strip_comment(char *line) {
    bool in_quote = false;
    for (char *p = line; *p; p++) {
        if (in_quote && *p == '\\') {
            p++;
            if (*p == '\0') break;
        } else if (*p == '"') {
            in_quote = !in_quote;
        } else if (*p == '#' && !in_quote) {
            *p = '\0';
            break;
        }
    }
}

static bool fail_at(String *out_error, int line, const char *message) {
    string_append_fmt(out_error, "line %d: %s", line, message);
    return false;
}

static bool add_pair(TomlSection *sec, const char *key, const char *raw_value, int line, String *out_error) {
    if (!valid_bare_key(key)) {
        string_append_fmt(out_error, "line %d: invalid key `%s`", line, key);
        return false;
    }
    if (toml_find_pair(sec, key)) {
        string_append_fmt(out_error, "line %d: duplicate key `%s` in section [%s]", line, key, sec->name);
        return false;
    }
    if (*raw_value == '\0') {
        string_append_fmt(out_error, "line %d: missing value for key `%s`", line, key);
        return false;
    }
    TomlPair *pair = malloc(sizeof(TomlPair));
    pair->key = strdup(key);
    pair->line = line;
    pair->s_val = NULL;
    const char *reason = parse_value(raw_value, pair);
    if (reason) {
        string_append_fmt(out_error, "line %d: invalid value for key `%s`: %s", line, key, reason);
        free(pair->key);
        free(pair);
        return false;
    }
    array_push(&sec->pairs, pair);
    return true;
}

bool toml_parse(const char *content, TomlDoc *out_doc, String *out_error) {
    TomlDoc doc = { .sections = array_create(4) };
    *out_doc = doc;
    if (!content) return fail_at(out_error, 1, "manifest is empty");

    TomlSection *current_sec = create_section("", 0, false);
    array_push(&doc.sections, current_sec);

    const char *p = content;
    String line = string_create(NULL);
    bool accumulating_array = false;
    String array_buf = string_create(NULL);
    String array_key = string_create(NULL);
    int array_line = 0;
    int line_number = 0;
    bool ok = true;

    while (ok && *p) {
        line_number++;
        string_clear(&line);
        while (*p && *p != '\n' && *p != '\r') {
            string_append_char(&line, *p++);
        }
        while (*p == '\r' || *p == '\n') p++;

        strip_comment(line.data);
        char *trimmed = trim_str(line.data);
        if (*trimmed == '\0') continue;

        if (accumulating_array) {
            string_append_char(&array_buf, ' ');
            string_append_str(&array_buf, trimmed);
            if (array_closed(array_buf.data)) {
                accumulating_array = false;
                ok = add_pair(current_sec, array_key.data, trim_str(array_buf.data), array_line, out_error);
                string_clear(&array_buf);
                string_clear(&array_key);
            }
            continue;
        }

        if (trimmed[0] == '[') {
            size_t len = strlen(trimmed);
            bool array_table = len >= 2 && trimmed[1] == '[';
            if (array_table) {
                if (len < 4 || trimmed[len - 1] != ']' || trimmed[len - 2] != ']') {
                    ok = fail_at(out_error, line_number, "unclosed array-of-tables header, expected [[section]]");
                    break;
                }
                trimmed[len - 2] = '\0';
            } else {
                if (len < 2 || trimmed[len - 1] != ']') {
                    ok = fail_at(out_error, line_number, "unclosed section header, expected [section]");
                    break;
                }
                trimmed[len - 1] = '\0';
            }
            char *sec_name = trim_str(trimmed + (array_table ? 2 : 1));
            if (!valid_section_name(sec_name)) {
                string_append_fmt(out_error, "line %d: invalid section header `[%s]`", line_number, sec_name);
                ok = false;
                break;
            }
            /* Subtables of an array table, for example
             * [versions.generate] after each [[versions]], repeat
             * once per array element. */
            if (!array_table && strncmp(sec_name, "versions.", 9) != 0 && toml_get_section(&doc, sec_name)) {
                string_append_fmt(out_error, "line %d: duplicate section [%s]", line_number, sec_name);
                ok = false;
                break;
            }
            if (array_table) {
                const TomlSection *existing = toml_get_section(&doc, sec_name);
                if (existing && !existing->array_table) {
                    string_append_fmt(out_error, "line %d: section [%s] already declared, cannot also be [[%s]]", line_number, sec_name, sec_name);
                    ok = false;
                    break;
                }
            }
            current_sec = create_section(sec_name, line_number, array_table);
            array_push(&doc.sections, current_sec);
            continue;
        }

        char *eq = strchr(trimmed, '=');
        if (!eq) {
            string_append_fmt(out_error, "line %d: expected `key = value` or [section], got `%s`", line_number, trimmed);
            ok = false;
            break;
        }
        *eq = '\0';
        char *key = trim_str(trimmed);
        char *val = trim_str(eq + 1);

        if (val[0] == '[' && !array_closed(val)) {
            if (!valid_bare_key(key)) {
                string_append_fmt(out_error, "line %d: invalid key `%s`", line_number, key);
                ok = false;
                break;
            }
            accumulating_array = true;
            array_line = line_number;
            string_clear(&array_key);
            string_append_str(&array_key, key);
            string_clear(&array_buf);
            string_append_str(&array_buf, val);
            continue;
        }

        ok = add_pair(current_sec, key, val, line_number, out_error);
    }

    if (ok && accumulating_array) {
        string_append_fmt(out_error, "line %d: unclosed array for key `%s`", array_line, array_key.data);
        ok = false;
    }

    string_free(&line);
    string_free(&array_buf);
    string_free(&array_key);
    *out_doc = doc;
    if (!ok) {
        toml_free(out_doc);
        out_doc->sections = (Array){ .items = NULL, .len = 0, .cap = 0 };
    }
    return ok;
}

bool toml_parse_content(String *content, const char *path, const char *what, const char *suffix,
                        TomlDoc *out_doc, String *out_error) {
    String parse_error = string_create(NULL);
    bool parsed = toml_parse(content->data, out_doc, &parse_error);
    string_free(content);
    if (!parsed) {
        string_append_fmt(out_error, "invalid %s in `%s`: %s%s", what, path, parse_error.data, suffix);
    }
    string_free(&parse_error);
    return parsed;
}

void toml_free(TomlDoc *doc) {
    array_free_elements(&doc->sections, free_section);
}

const TomlSection *toml_get_section(const TomlDoc *doc, const char *section_name) {
    for (size_t i = 0; i < doc->sections.len; i++) {
        TomlSection *sec = (TomlSection *)array_get(&doc->sections, i);
        if (sec && sec->name && strcmp(sec->name, section_name) == 0) {
            return sec;
        }
    }
    return NULL;
}

const TomlPair *toml_find_pair(const TomlSection *sec, const char *key) {
    if (!sec) return NULL;
    for (size_t i = 0; i < sec->pairs.len; i++) {
        TomlPair *pair = (TomlPair *)array_get(&sec->pairs, i);
        if (pair && strcmp(pair->key, key) == 0) {
            return pair;
        }
    }
    return NULL;
}

const TomlPair *toml_require_pair(const TomlSection *sec, const char *key) {
    const TomlPair *pair = toml_find_pair(sec, key);
    if (!pair) {
        print_error("missing required key `%s` in section [%s]", key, sec && sec->name ? sec->name : "");
        exit(1);
    }
    return pair;
}

const char *toml_get_string(const TomlSection *sec, const char *key, const char *default_val) {
    const TomlPair *pair = toml_find_pair(sec, key);
    if (pair && pair->type == TOML_STRING) return pair->s_val;
    return default_val;
}

long toml_get_number(const TomlSection *sec, const char *key, long default_val) {
    const TomlPair *pair = toml_find_pair(sec, key);
    if (pair && pair->type == TOML_NUMBER) return pair->n_val;
    return default_val;
}

bool toml_get_bool(const TomlSection *sec, const char *key, bool default_val) {
    const TomlPair *pair = toml_find_pair(sec, key);
    if (pair && pair->type == TOML_BOOL) return pair->b_val;
    return default_val;
}

Array toml_get_string_array(const TomlSection *sec, const char *key) {
    const TomlPair *pair = toml_find_pair(sec, key);
    Array clone = string_array_create();
    if (pair && pair->type == TOML_ARRAY) {
        for (size_t j = 0; j < pair->a_val.len; j++) {
            string_array_push(&clone, (const char *)array_get(&pair->a_val, j));
        }
    }
    return clone;
}
