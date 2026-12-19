#ifndef CAST_COLORS_H
#define CAST_COLORS_H

#include <stdbool.h>
#include <stdio.h>
#include "str.h"

#define COLOR_RESET "\033[0m"
#define COLOR_BOLD "\033[1m"
#define COLOR_BOLD_GREEN "\033[1;32m"
#define COLOR_BOLD_CYAN "\033[1;36m"
#define COLOR_BOLD_YELLOW "\033[1;33m"
#define COLOR_BOLD_RED "\033[1;31m"
#define COLOR_BOLD_UNDERLINE "\033[1;4m"

#ifndef CAST_PRINTF_ARCHETYPE
#ifdef __MINGW32__
#define CAST_PRINTF_ARCHETYPE gnu_printf
#else
#define CAST_PRINTF_ARCHETYPE printf
#endif
#endif

bool colors_env_allows(const char *no_color, const char *term);
bool colors_use_color(void);
bool colors_use_color_for(FILE *stream);
void print_status(const char *header, const char *color, const char *fmt, ...) __attribute__((format(CAST_PRINTF_ARCHETYPE, 3, 4)));
void print_error(const char *fmt, ...) __attribute__((format(CAST_PRINTF_ARCHETYPE, 1, 2)));
/* Print an error String built by a callee, as print_error("%s", err.data). */
void print_error_string(const String *error);
void print_warning(const char *fmt, ...) __attribute__((format(CAST_PRINTF_ARCHETYPE, 1, 2)));
void print_note(const char *fmt, ...) __attribute__((format(CAST_PRINTF_ARCHETYPE, 1, 2)));
void print_help_hint(const char *fmt, ...) __attribute__((format(CAST_PRINTF_ARCHETYPE, 1, 2)));
void print_usage(const char *fmt, ...) __attribute__((format(CAST_PRINTF_ARCHETYPE, 1, 2)));
void print_help_heading(const char *heading);
void print_help_usage(const char *fmt, ...) __attribute__((format(CAST_PRINTF_ARCHETYPE, 1, 2)));

#endif
