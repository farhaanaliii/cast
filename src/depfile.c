#include "depfile.h"
#include "fs.h"
#include <ctype.h>
#include <string.h>

bool cast_depfile_parse_text(const char *content_text, Array *out_deps) {
    if (!content_text) return false;
    const char *p = content_text;
    bool found_rule = false;
    while (*p) {
        if (*p == '\\' && p[1] != '\0') {
            p += 2;
            continue;
        }
        if (*p == ':' && (p[1] == ' ' || p[1] == '\t' || p[1] == '\n' || p[1] == '\r' || (p[1] == '\\' && (p[2] == '\n' || p[2] == '\r')))) {
            p++;
            found_rule = true;
            break;
        }
        p++;
    }

    if (!found_rule) {
        return false;
    }

    String token = string_create(NULL);
    while (*p) {
        if (*p == '\\' && (p[1] == '\n' || p[1] == '\r')) {
            p++;
            while (*p == '\n' || *p == '\r') p++;
            continue;
        }
        if (isspace((unsigned char)*p)) {
            if (token.len > 0) {
                if (token.data[token.len - 1] != ':') {
                    string_array_push(out_deps, token.data);
                }
                string_clear(&token);
            }
            p++;
            continue;
        }
        if (*p == '\\' && p[1] != '\0') {
            if (p[1] == ' ' || p[1] == '\t' || p[1] == '#' || p[1] == ':' || p[1] == '$' || p[1] == '\\') {
                string_append_char(&token, p[1]);
                p += 2;
            } else {
                string_append_char(&token, *p);
                p++;
            }
            continue;
        }
        if (*p == '$' && p[1] == '$') {
            string_append_char(&token, '$');
            p += 2;
            continue;
        }
        string_append_char(&token, *p);
        p++;
    }
    if (token.len > 0 && token.data[token.len - 1] != ':') {
        string_array_push(out_deps, token.data);
    }
    string_free(&token);
    return out_deps->len > 0;
}

bool cast_depfile_parse_file(const char *depfile_path, Array *out_deps) {
    String content = string_create(NULL);
    if (!fs_read_file(depfile_path, &content)) {
        string_free(&content);
        return false;
    }
    bool ok = cast_depfile_parse_text(content.data, out_deps);
    string_free(&content);
    return ok;
}
