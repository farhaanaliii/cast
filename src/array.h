#ifndef CAST_ARRAY_H
#define CAST_ARRAY_H

#include "str.h"
#include <stddef.h>
#include <stdbool.h>

typedef struct {
    void **items;
    size_t len;
    size_t cap;
} Array;

Array array_create(size_t initial_cap);
void array_free(Array *arr);
void array_free_elements(Array *arr, void (*free_fn)(void *));
void array_push(Array *arr, void *item);
void *array_get(const Array *arr, size_t index);
void array_sort_strings(Array *arr);
void array_dedup_strings(Array *arr);

Array string_array_create(void);
void string_array_push(Array *arr, const char *str);
void string_array_push_fmt(Array *arr, const char *fmt, ...) __attribute__((format(CAST_PRINTF_ARCHETYPE, 2, 3)));
/* Push every argument up to a NULL terminator. */
void string_array_push_many(Array *arr, ...);
void string_array_append_all(Array *dst, const Array *src);
void string_array_append_unique(Array *dst, const char *str);
void string_array_merge_unique(Array *dst, const Array *src);
/* Push a manifest lib entry: "-lfoo" as-is, "foo" as "-lfoo". */
void string_array_push_lib(Array *dst, const char *lib);
void string_array_pop(Array *arr);
void string_array_free(Array *arr);
bool string_array_contains(const Array *arr, const char *str);
const char *string_array_get(const Array *arr, size_t index);

#endif
