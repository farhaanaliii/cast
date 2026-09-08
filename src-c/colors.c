#include "colors.h"
#include <stdio.h>
#include <stdarg.h>
#include <unistd.h>

void print_status(const char *header, const char *color, const char *fmt, ...) {
    bool use_color = isatty(fileno(stdout));
    if (use_color) {
        printf("%s%12s%s ", color, header, COLOR_RESET);
    } else {
        printf("%12s ", header);
    }

    va_list args;
    va_start(args, fmt);
    vprintf(fmt, args);
    va_end(args);

    printf("\n");
}
