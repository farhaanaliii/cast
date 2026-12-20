#include "str.h"
#include "colors.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <ctype.h>
#include <stdint.h>

static bool string_ensure_capacity(String *str, size_t extra) {
    if (extra > SIZE_MAX - str->len - 1) return false;
    if (str->len + extra + 1 > str->cap) {
        size_t new_cap = (str->cap == 0) ? 16 : str->cap * 2;
        while (new_cap < str->len + extra + 1) {
            if (new_cap > SIZE_MAX / 2) {
                new_cap = str->len + extra + 1;
                break;
            }
            new_cap *= 2;
        }
        char *new_data = realloc(str->data, new_cap);
        if (!new_data) {
            print_error("out of memory");
            exit(1);
        }
        str->data = new_data;
        str->cap = new_cap;
    }
    return true;
}

String string_create(const char *initial) {
    String str = { .data = NULL, .len = 0, .cap = 0 };
    if (initial) {
        string_append_str(&str, initial);
    } else {
        if (string_ensure_capacity(&str, 0)) {
            str.data[0] = '\0';
        }
    }
    return str;
}

void string_free(String *str) {
    if (str->data) {
        free(str->data);
        str->data = NULL;
    }
    str->len = 0;
    str->cap = 0;
}

void string_free_many(String *first, ...) {
    va_list args;
    va_start(args, first);
    for (String *str = first; str; str = va_arg(args, String *)) string_free(str);
    va_end(args);
}

void string_assign(String *str, const char *other) {
    if (!other) {
        string_clear(str);
        return;
    }
    size_t other_len = strlen(other);
    if (str->data && other >= str->data && other <= str->data + str->len) {
        memmove(str->data, other, other_len);
        str->len = other_len;
        str->data[str->len] = '\0';
        return;
    }
    string_clear(str);
    string_append_str(str, other);
}

void string_replace(String *dst, String src) {
    string_free(dst);
    *dst = src;
}

void string_reserve(String *str, size_t extra) {
    (void)string_ensure_capacity(str, extra);
}

void string_append_str(String *str, const char *other) {
    if (!other) return;
    size_t other_len = strlen(other);
    if (!string_ensure_capacity(str, other_len)) return;
    memcpy(str->data + str->len, other, other_len);
    str->len += other_len;
    str->data[str->len] = '\0';
}

void string_append_bytes(String *str, const void *data, size_t size) {
    if (size == 0 || !data) return;
    if (!string_ensure_capacity(str, size)) return;
    memcpy(str->data + str->len, data, size);
    str->len += size;
    str->data[str->len] = '\0';
}

void string_append_char(String *str, char ch) {
    if (!string_ensure_capacity(str, 1)) return;
    str->data[str->len++] = ch;
    str->data[str->len] = '\0';
}

void string_append_line(String *str, const char *text) {
    string_append_str(str, text);
    string_append_char(str, '\n');
}

void string_append_vfmt(String *str, const char *fmt, va_list args) {
    va_list args_copy;
    va_copy(args_copy, args);
    int needed = vsnprintf(NULL, 0, fmt, args_copy);
    va_end(args_copy);

    if (needed <= 0) return;

    if (!string_ensure_capacity(str, (size_t)needed)) return;
    (void)vsnprintf(str->data + str->len, (size_t)needed + 1, fmt, args);
    str->len += (size_t)needed;
}

void string_append_fmt(String *str, const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    string_append_vfmt(str, fmt, args);
    va_end(args);
}

String string_create_fmt(const char *fmt, ...) {
    String str = string_create(NULL);
    va_list args;
    va_start(args, fmt);
    string_append_vfmt(&str, fmt, args);
    va_end(args);
    return str;
}

void string_assign_fmt(String *str, const char *fmt, ...) {
    string_clear(str);
    va_list args;
    va_start(args, fmt);
    string_append_vfmt(str, fmt, args);
    va_end(args);
}

void string_clear(String *str) {
    str->len = 0;
    if (str->data) {
        str->data[0] = '\0';
    }
}

bool string_equals(const String *str, const char *other) {
    if (!str->data || !other) return false;
    return strcmp(str->data, other) == 0;
}

bool string_ends_with(const String *str, const char *suffix) {
    if (!str->data || !suffix) return false;
    size_t suf_len = strlen(suffix);
    if (str->len < suf_len) return false;
    return strcmp(str->data + (str->len - suf_len), suffix) == 0;
}

String string_clone(const String *str) {
    return string_create(str->data ? str->data : "");
}

void string_trim(String *str) {
    if (!str->data || str->len == 0) return;

    size_t start = 0;
    while (start < str->len && isspace((unsigned char)str->data[start])) {
        start++;
    }

    size_t end = str->len;
    while (end > start && isspace((unsigned char)str->data[end - 1])) {
        end--;
    }

    size_t new_len = end - start;
    if (start > 0) {
        memmove(str->data, str->data + start, new_len);
    }
    str->len = new_len;
    str->data[str->len] = '\0';
}

void string_to_lower(String *str) {
    for (size_t i = 0; i < str->len; i++) {
        str->data[i] = (char)tolower((unsigned char)str->data[i]);
    }
}

void string_replace_char(String *str, char old_ch, char new_ch) {
    if (!str->data) return;
    for (size_t i = 0; i < str->len; i++) {
        if (str->data[i] == old_ch) {
            str->data[i] = new_ch;
        }
    }
}
