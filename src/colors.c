#include "colors.h"
#include <stdio.h>
#include <stdarg.h>
#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

bool colors_use_color(void) {
#ifdef _WIN32
    return _isatty(_fileno(stdout)) != 0;
#else
    return isatty(fileno(stdout)) != 0;
#endif
}

void print_status(const char *header, const char *color, const char *fmt, ...) {
    bool use_color = colors_use_color();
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
    fflush(stdout);
}
