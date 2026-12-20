#include "array.h"
#include "str.h"
#include "colors.h"
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <stdio.h>

Array array_create(size_t initial_cap) {
    size_t cap = initial_cap > 0 ? initial_cap : 8;
    Array arr = {
        .items = (void **)malloc(cap * sizeof(void *)),
        .len = 0,
        .cap = cap
    };
    if (!arr.items) {
        print_error("out of memory");
        exit(1);
    }
    return arr;
}

void array_free(Array *arr) {
    if (arr->items) {
        free((void *)arr->items);
        arr->items = NULL;
    }
    arr->len = 0;
    arr->cap = 0;
}

void array_free_elements(Array *arr, void (*free_fn)(void *)) {
    if (!arr->items) return;
    for (size_t i = 0; i < arr->len; i++) {
        if (arr->items[i] && free_fn) {
            free_fn(arr->items[i]);
        }
    }
    array_free(arr);
}

void array_push(Array *arr, void *item) {
    if (arr->len >= arr->cap) {
        size_t new_cap = arr->cap > 0 ? arr->cap * 2 : 8;
        void **new_items = (void **)realloc(arr->items, new_cap * sizeof(void *));
        if (!new_items) {
            print_error("out of memory");
            exit(1);
        }
        arr->items = new_items;
        arr->cap = new_cap;
    }
    arr->items[arr->len++] = item;
}

void *array_get(const Array *arr, size_t index) {
    if (index >= arr->len) return NULL;
    return arr->items[index];
}

static int string_compare_cb(const void *a, const void *b) {
    const char *sa = *(const char *const *)a;
    const char *sb = *(const char *const *)b;
    return strcmp(sa, sb);
}

void array_sort_strings(Array *arr) {
    if (!arr->items || arr->len < 2) return;
    qsort((void *)arr->items, arr->len, sizeof(void *), string_compare_cb);
}

void array_dedup_strings(Array *arr) {
    if (!arr->items || arr->len < 2) return;
    size_t write_idx = 0;
    for (size_t read_idx = 0; read_idx < arr->len; read_idx++) {
        if (read_idx == 0 || strcmp((char *)arr->items[read_idx], (char *)arr->items[write_idx - 1]) != 0) {
            arr->items[write_idx++] = arr->items[read_idx];
        } else {
            free(arr->items[read_idx]);
        }
    }
    arr->len = write_idx;
}

Array string_array_create(void) {
    return array_create(8);
}

void string_array_push(Array *arr, const char *str) {
    if (!str) return;
    char *copy = strdup(str);
    if (!copy) {
        print_error("out of memory");
        exit(1);
    }
    array_push(arr, copy);
}

void string_array_push_fmt(Array *arr, const char *fmt, ...) {
    String text = string_create(NULL);
    va_list args;
    va_start(args, fmt);
    string_append_vfmt(&text, fmt, args);
    va_end(args);
    string_array_push(arr, text.data);
    string_free(&text);
}

void string_array_push_many(Array *arr, ...) {
    va_list args;
    va_start(args, arr);
    const char *value;
    while ((value = va_arg(args, const char *)) != NULL) string_array_push(arr, value);
    va_end(args);
}

static void string_array_append_many(Array *dst, const Array *src, bool unique) {
    for (size_t i = 0; i < src->len; i++) {
        const char *item = (const char *)array_get(src, i);
        if (!unique || !string_array_contains(dst, item)) string_array_push(dst, item);
    }
}

void string_array_append_all(Array *dst, const Array *src) {
    string_array_append_many(dst, src, false);
}

void string_array_append_unique(Array *dst, const char *str) {
    if (!string_array_contains(dst, str)) string_array_push(dst, str);
}

void string_array_merge_unique(Array *dst, const Array *src) {
    string_array_append_many(dst, src, true);
}

void string_array_push_lib(Array *dst, const char *lib) {
    if (lib[0] == '-') string_array_push(dst, lib);
    else string_array_push_fmt(dst, "-l%s", lib);
}

void string_array_pop(Array *arr) {
    free(array_get(arr, arr->len - 1));
    arr->len--;
}

void string_array_free(Array *arr) {
    array_free_elements(arr, free);
}

const char *string_array_get(const Array *arr, size_t index) {
    const char *item = index < arr->len ? (const char *)arr->items[index] : NULL;
    if (!item) {
        print_error("internal string array index out of bounds");
        exit(1);
    }
    return item;
}

bool string_array_contains(const Array *arr, const char *str) {
    if (!arr->items || !str) return false;
    for (size_t i = 0; i < arr->len; i++) {
        const char *item = (const char *)arr->items[i];
        if (item && strcmp(item, str) == 0) return true;
    }
    return false;
}
