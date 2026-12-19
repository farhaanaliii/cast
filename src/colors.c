#include "colors.h"
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <io.h>
#include <windows.h>
#else
#include <unistd.h>
#endif

bool colors_env_allows(const char *no_color, const char *term) {
    if (no_color) return false;
    if (term && strcmp(term, "dumb") == 0) return false;
    return true;
}

static bool stream_is_tty(FILE *stream) {
#ifdef _WIN32
    return _isatty(_fileno(stream)) != 0;
#else
    return isatty(fileno(stream)) != 0;
#endif
}

#ifdef _WIN32
static void enable_virtual_terminal(FILE *stream) {
    HANDLE handle = (HANDLE)_get_osfhandle(_fileno(stream));
    DWORD mode = 0;
    if (handle == INVALID_HANDLE_VALUE || !GetConsoleMode(handle, &mode)) return;
    (void)SetConsoleMode(handle, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
}
#endif

bool colors_use_color_for(FILE *stream) {
    if (!colors_env_allows(getenv("NO_COLOR"), getenv("TERM"))) return false;
    if (!stream_is_tty(stream)) return false;
#ifdef _WIN32
    enable_virtual_terminal(stream);
#endif
    return true;
}

bool colors_use_color(void) {
    return colors_use_color_for(stdout);
}

/* Cargo sends status to stderr, keeping stdout for the program or
 * machine-readable output. Headers are right-aligned in 12 columns. */
void print_status(const char *header, const char *color, const char *fmt, ...) {
    if (colors_use_color_for(stderr)) {
        fprintf(stderr, "%s%12s%s ", color, header, COLOR_RESET);
    } else {
        fprintf(stderr, "%12s ", header);
    }
    va_list args;
    va_start(args, fmt);
    vfprintf(stderr, fmt, args);
    va_end(args);
    fputc('\n', stderr);
    fflush(stderr);
}

static void print_label(const char *label, const char *color, const char *fmt, va_list args) {
    if (colors_use_color_for(stderr)) {
        fprintf(stderr, "%s%s%s: ", color, label, COLOR_RESET);
    } else {
        fprintf(stderr, "%s: ", label);
    }
    vfprintf(stderr, fmt, args);
    fputc('\n', stderr);
    fflush(stderr);
}

void print_error(const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    print_label("error", COLOR_BOLD_RED, fmt, args);
    va_end(args);
}

void print_error_string(const String *error) {
    print_error("%s", error->data);
}

void print_warning(const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    print_label("warning", COLOR_BOLD_YELLOW, fmt, args);
    va_end(args);
}

void print_note(const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    print_label("note", COLOR_BOLD_CYAN, fmt, args);
    va_end(args);
}

void print_help_hint(const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    print_label("help", COLOR_BOLD_CYAN, fmt, args);
    va_end(args);
}

void print_usage(const char *fmt, ...) {
    if (colors_use_color_for(stderr)) {
        fprintf(stderr, "%sUsage:%s ", COLOR_BOLD_UNDERLINE, COLOR_RESET);
    } else {
        fprintf(stderr, "Usage: ");
    }
    va_list args;
    va_start(args, fmt);
    vfprintf(stderr, fmt, args);
    va_end(args);
    fputc('\n', stderr);
    fflush(stderr);
}

void print_help_heading(const char *heading) {
    if (colors_use_color_for(stdout)) {
        printf("%s%s%s\n", COLOR_BOLD_UNDERLINE, heading, COLOR_RESET);
    } else {
        printf("%s\n", heading);
    }
}

void print_help_usage(const char *fmt, ...) {
    if (colors_use_color_for(stdout)) {
        printf("%sUsage:%s ", COLOR_BOLD_UNDERLINE, COLOR_RESET);
    } else {
        printf("Usage: ");
    }
    va_list args;
    va_start(args, fmt);
    vprintf(fmt, args);
    va_end(args);
    printf("\n\n");
}
