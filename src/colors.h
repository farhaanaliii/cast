#ifndef CAST_COLORS_H
#define CAST_COLORS_H

#include <stdbool.h>

#define COLOR_RESET "\033[0m"
#define COLOR_BOLD_GREEN "\033[1;32m"
#define COLOR_BOLD_CYAN "\033[1;36m"
#define COLOR_BOLD_YELLOW "\033[1;33m"
#define COLOR_BOLD_RED "\033[1;31m"

bool colors_use_color(void);
void print_status(const char *header, const char *color, const char *fmt, ...) __attribute__((format(printf, 3, 4)));

#endif
