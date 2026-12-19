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
String string_with_capacity(size_t cap);
void string_free(String *str);
void string_append_str(String *str, const char *other);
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
void string_append_vfmt(String *str, const char *fmt, va_list args) __attribute__((format(CAST_PRINTF_ARCHETYPE, 2, 0)));
void string_clear(String *str);
bool string_equals(const String *str, const char *other);
bool string_starts_with(const String *str, const char *prefix);
bool string_ends_with(const String *str, const char *suffix);
String string_clone(const String *str);
void string_trim(String *str);
void string_replace_char(String *str, char old_ch, char new_ch);

#endif
