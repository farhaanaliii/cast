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
    static int cached_stdout = -1;
    static int cached_stderr = -1;
    int *cached = stream == stdout ? &cached_stdout : stream == stderr ? &cached_stderr
                                                                       : NULL;
    if (cached && *cached >= 0) return *cached != 0;
    bool ok = colors_env_allows(getenv("NO_COLOR"), getenv("TERM")) && stream_is_tty(stream);
#ifdef _WIN32
    if (ok) enable_virtual_terminal(stream);
#endif
    if (cached) *cached = ok ? 1 : 0;
    return ok;
}

bool colors_use_color(void) {
    return colors_use_color_for(stdout);
}

/* Cargo sends status to stderr, keeping stdout for the program or
 * machine-readable output. Headers are right-aligned in 12 columns. */
static void print_colored(FILE *stream, const char *color, int width, const char *prefix, const char *suffix, const char *fmt, va_list args) {
    bool color_ok = colors_use_color_for(stream);
    if (color_ok) fprintf(stream, "%s", color);
    fprintf(stream, "%*s", width, prefix);
    if (color_ok) fprintf(stream, "%s", COLOR_RESET);
    fprintf(stream, "%s", suffix);
    vfprintf(stream, fmt, args);
    fputc('\n', stream);
    fflush(stream);
}

void print_status(const char *header, const char *color, const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    print_colored(stderr, color, 12, header, " ", fmt, args);
    va_end(args);
}

static void print_label(const char *label, const char *color, const char *fmt, va_list args) {
    print_colored(stderr, color, 0, label, ": ", fmt, args);
}

#define PRINT_LABEL(name, label, color) \
    void name(const char *fmt, ...) { \
        va_list args; \
        va_start(args, fmt); \
        print_label(label, color, fmt, args); \
        va_end(args); \
    }
PRINT_LABEL(print_error, "error", COLOR_BOLD_RED)
PRINT_LABEL(print_warning, "warning", COLOR_BOLD_YELLOW)
PRINT_LABEL(print_note, "note", COLOR_BOLD_CYAN)
PRINT_LABEL(print_help_hint, "help", COLOR_BOLD_CYAN)
#undef PRINT_LABEL

void print_error_string(const String *error) {
    print_error("%s", error->data);
}

static void print_usage_to(FILE *stream, const char *fmt, va_list args) {
    print_colored(stream, COLOR_BOLD_UNDERLINE, 0, "Usage:", " ", fmt, args);
}

void print_usage(const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    print_usage_to(stderr, fmt, args);
    va_end(args);
}

void print_help_heading(const char *heading) {
    if (colors_use_color_for(stdout)) printf("%s%s%s\n", COLOR_BOLD_UNDERLINE, heading, COLOR_RESET);
    else printf("%s\n", heading);
}

void print_help_usage(const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    print_usage_to(stdout, fmt, args);
    va_end(args);
    printf("\n");
}
