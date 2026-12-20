#ifndef CAST_STR_H
#define CAST_STR_H

#include <stddef.h>
#include <stdbool.h>
#include <stdarg.h>

typedef struct {
    char *data;
    size_t len;
    size_t cap;
} String;

String string_create(const char *initial);
void string_free(String *str);
/* Free every argument up to a NULL terminator. */
void string_free_many(String *first, ...);
/* Replace the contents with other (NULL clears). Alias-safe when
 * other points inside str. */
void string_assign(String *str, const char *other);
/* Take ownership of src, freeing the old contents of dst. */
void string_replace(String *dst, String src);
/* Grow so len + extra + 1 fits without another allocation. */
void string_reserve(String *str, size_t extra);
void string_append_str(String *str, const char *other);
void string_append_bytes(String *str, const void *data, size_t size);
void string_append_char(String *str, char ch);
/* Append text followed by a newline. */
void string_append_line(String *str, const char *text);
#ifndef CAST_PRINTF_ARCHETYPE
#ifdef __MINGW32__
#define CAST_PRINTF_ARCHETYPE gnu_printf
#else
#define CAST_PRINTF_ARCHETYPE printf
#endif
#endif

void string_append_fmt(String *str, const char *fmt, ...) __attribute__((format(CAST_PRINTF_ARCHETYPE, 2, 3)));
String string_create_fmt(const char *fmt, ...) __attribute__((format(CAST_PRINTF_ARCHETYPE, 1, 2)));
/* Replace the contents with the formatted text. The arguments
 * must not point inside str. */
void string_assign_fmt(String *str, const char *fmt, ...) __attribute__((format(CAST_PRINTF_ARCHETYPE, 2, 3)));
void string_append_vfmt(String *str, const char *fmt, va_list args) __attribute__((format(CAST_PRINTF_ARCHETYPE, 2, 0)));
void string_clear(String *str);
bool string_equals(const String *str, const char *other);
bool string_ends_with(const String *str, const char *suffix);
String string_clone(const String *str);
void string_trim(String *str);
void string_to_lower(String *str);
void string_replace_char(String *str, char old_ch, char new_ch);

#endif
