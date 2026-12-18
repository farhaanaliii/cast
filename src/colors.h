#ifndef CAST_COLORS_H
#define CAST_COLORS_H

#include <stdbool.h>

#define COLOR_RESET "\033[0m"
#define COLOR_BOLD_GREEN "\033[1;32m"
#define COLOR_BOLD_CYAN "\033[1;36m"
#define COLOR_BOLD_YELLOW "\033[1;33m"
#define COLOR_BOLD_RED "\033[1;31m"

#ifndef CAST_PRINTF_ARCHETYPE
#ifdef __MINGW32__
#define CAST_PRINTF_ARCHETYPE gnu_printf
#else
#define CAST_PRINTF_ARCHETYPE printf
#endif
#endif

bool colors_use_color(void);
void print_status(const char *header, const char *color, const char *fmt, ...) __attribute__((format(CAST_PRINTF_ARCHETYPE, 3, 4)));

#endif
