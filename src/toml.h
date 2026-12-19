#ifndef CAST_TOML_H
#define CAST_TOML_H

#include "str.h"
#include "array.h"

typedef enum {
    TOML_STRING,
    TOML_NUMBER,
    TOML_BOOL,
    TOML_ARRAY
} TomlType;

typedef struct {
    char *key;
    TomlType type;
    int line;
    union {
        char *s_val;
        long n_val;
        bool b_val;
        Array a_val;
    };
} TomlPair;

typedef struct {
    char *name;
    int line;
    bool array_table;
    Array pairs;
} TomlSection;

typedef struct {
    Array sections;
} TomlDoc;

bool toml_parse(const char *content, TomlDoc *out_doc, String *out_error);
/* Parse content (freed here) read from path; errors read
 * "invalid <what> in `<path>`: <detail><suffix>". */
bool toml_parse_content(String *content, const char *path, const char *what, const char *suffix,
                        TomlDoc *out_doc, String *out_error);
void toml_free(TomlDoc *doc);

const TomlSection *toml_get_section(const TomlDoc *doc, const char *section_name);
const TomlPair *toml_find_pair(const TomlSection *sec, const char *key);
/* Pair the caller has already validated as required. Absence is a
 * plain fatal error, never a dummy value. */
const TomlPair *toml_require_pair(const TomlSection *sec, const char *key);
const char *toml_get_string(const TomlSection *sec, const char *key, const char *default_val);
long toml_get_number(const TomlSection *sec, const char *key, long default_val);
bool toml_get_bool(const TomlSection *sec, const char *key, bool default_val);
Array toml_get_string_array(const TomlSection *sec, const char *key);

#endif
