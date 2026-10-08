#include "toml.h"
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdio.h>

static char *trim_str(char *str) {
    while (isspace((unsigned char)*str)) str++;
    if (*str == 0) return str;
    char *end = str + strlen(str) - 1;
    while (end > str && isspace((unsigned char)*end)) end--;
    end[1] = '\0';
    return str;
}

static char *parse_quoted_string(const char *raw) {
    if (!raw) return strdup("");
    while (isspace((unsigned char)*raw)) raw++;
    if (*raw != '"') return strdup(raw);
    raw++; // Skip opening quote
    String s = string_create(NULL);
    while (*raw && *raw != '"') {
        if (*raw == '\\' && raw[1] != '\0') {
            raw++;
            if (*raw == 'n') string_append_char(&s, '\n');
            else if (*raw == 't') string_append_char(&s, '\t');
            else if (*raw == 'r') string_append_char(&s, '\r');
            else string_append_char(&s, *raw);
        } else {
            string_append_char(&s, *raw);
        }
        raw++;
    }
    return s.data ? s.data : strdup("");
}

static Array parse_array_of_strings(const char *raw) {
    Array arr = string_array_create();
    const char *p = strchr(raw, '[');
    if (!p) return arr;
    p++;

    String item = string_create(NULL);
    bool in_quotes = false;

    while (*p && *p != ']') {
        if (*p == '"' && (p == raw || *(p - 1) != '\\')) {
            in_quotes = !in_quotes;
            if (!in_quotes) {
                string_array_push(&arr, item.data ? item.data : "");
                string_clear(&item);
            }
        } else if (in_quotes) {
            string_append_char(&item, *p);
        }
        p++;
    }

    string_free(&item);
    return arr;
}

static TomlSection *create_section(const char *name) {
    TomlSection *sec = malloc(sizeof(TomlSection));
    sec->name = strdup(name);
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
        if (*p == '"' && (p == line || *(p - 1) != '\\')) {
            in_quote = !in_quote;
        } else if (*p == '#' && !in_quote) {
            *p = '\0';
            break;
        }
    }
}

TomlDoc toml_parse(const char *content) {
    TomlDoc doc = { .sections = array_create(4) };
    if (!content) return doc;

    TomlSection *current_sec = create_section("");
    array_push(&doc.sections, current_sec);

    const char *p = content;
    String line = string_create(NULL);
    bool accumulating_array = false;
    String array_buf = string_create(NULL);

    while (*p) {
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
            if (strchr(trimmed, ']')) {
                accumulating_array = false;
                char *eq = strchr(array_buf.data, '=');
                if (eq) {
                    *eq = '\0';
                    char *key = trim_str(array_buf.data);
                    char *val = trim_str(eq + 1);
                    TomlPair *pair = malloc(sizeof(TomlPair));
                    if (pair) {
                        pair->key = strdup(key);
                        pair->type = TOML_ARRAY;
                        pair->a_val = parse_array_of_strings(val);
                        array_push(&current_sec->pairs, pair);
                    }
                }
                string_clear(&array_buf);
            }
            continue;
        }

        if (trimmed[0] == '[' && trimmed[strlen(trimmed) - 1] == ']') {
            trimmed[strlen(trimmed) - 1] = '\0';
            char *sec_name = trim_str(trimmed + 1);
            current_sec = create_section(sec_name);
            array_push(&doc.sections, current_sec);
        } else {
            char *eq = strchr(trimmed, '=');
            if (eq) {
                *eq = '\0';
                char *key = trim_str(trimmed);
                char *val = trim_str(eq + 1);

                if (val[0] == '[' && !strchr(val, ']')) {
                    accumulating_array = true;
                    string_clear(&array_buf);
                    string_append_str(&array_buf, key);
                    string_append_str(&array_buf, " = ");
                    string_append_str(&array_buf, val);
                    continue;
                }

                TomlPair *pair = malloc(sizeof(TomlPair));
                if (!pair) continue;
                pair->key = strdup(key);

                if (val[0] == '"') {
                    pair->type = TOML_STRING;
                    pair->s_val = parse_quoted_string(val);
                } else if (val[0] == '[') {
                    pair->type = TOML_ARRAY;
                    pair->a_val = parse_array_of_strings(val);
                } else if (strcmp(val, "true") == 0 || strcmp(val, "false") == 0) {
                    pair->type = TOML_BOOL;
                    pair->b_val = (strcmp(val, "true") == 0);
                } else {
                    pair->type = TOML_NUMBER;
                    pair->n_val = strtol(val, NULL, 10);
                }

                array_push(&current_sec->pairs, pair);
            }
        }
    }

    string_free(&line);
    string_free(&array_buf);
    return doc;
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

const char *toml_get_string(const TomlSection *sec, const char *key, const char *default_val) {
    if (!sec) return default_val;
    for (size_t i = 0; i < sec->pairs.len; i++) {
        TomlPair *pair = (TomlPair *)array_get(&sec->pairs, i);
        if (pair && strcmp(pair->key, key) == 0 && pair->type == TOML_STRING) {
            return pair->s_val;
        }
    }
    return default_val;
}

long toml_get_number(const TomlSection *sec, const char *key, long default_val) {
    if (!sec) return default_val;
    for (size_t i = 0; i < sec->pairs.len; i++) {
        TomlPair *pair = (TomlPair *)array_get(&sec->pairs, i);
        if (pair && strcmp(pair->key, key) == 0 && pair->type == TOML_NUMBER) {
            return pair->n_val;
        }
    }
    return default_val;
}

bool toml_get_bool(const TomlSection *sec, const char *key, bool default_val) {
    if (!sec) return default_val;
    for (size_t i = 0; i < sec->pairs.len; i++) {
        TomlPair *pair = (TomlPair *)array_get(&sec->pairs, i);
        if (pair && strcmp(pair->key, key) == 0 && pair->type == TOML_BOOL) {
            return pair->b_val;
        }
    }
    return default_val;
}

Array toml_get_string_array(const TomlSection *sec, const char *key) {
    if (!sec) return string_array_create();
    for (size_t i = 0; i < sec->pairs.len; i++) {
        TomlPair *pair = (TomlPair *)array_get(&sec->pairs, i);
        if (pair && strcmp(pair->key, key) == 0 && pair->type == TOML_ARRAY) {
            Array clone = string_array_create();
            for (size_t j = 0; j < pair->a_val.len; j++) {
                string_array_push(&clone, (const char *)array_get(&pair->a_val, j));
            }
            return clone;
        }
    }
    return string_array_create();
}
