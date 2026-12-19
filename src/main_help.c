#include "main_internal.h"
#include "version.h"
#include "colors.h"
#include <stdio.h>
#include <string.h>

#ifndef CAST_BUILD_COMMIT
#define CAST_BUILD_COMMIT "unknown"
#endif

static const char *build_host(void) {
#if defined(_WIN32) && defined(__x86_64__) && defined(__MINGW32__)
    return "x86_64-pc-windows-gnu";
#elif defined(_WIN32) && defined(__aarch64__) && defined(__MINGW32__)
    return "aarch64-pc-windows-gnu";
#elif defined(_WIN32) && defined(_M_X64)
    return "x86_64-pc-windows-msvc";
#elif defined(_WIN32) && defined(_M_ARM64)
    return "aarch64-pc-windows-msvc";
#elif defined(__APPLE__) && defined(__x86_64__)
    return "x86_64-apple-darwin";
#elif defined(__APPLE__) && defined(__aarch64__)
    return "aarch64-apple-darwin";
#elif defined(__linux__) && defined(__x86_64__)
    return "x86_64-unknown-linux-gnu";
#elif defined(__linux__) && defined(__aarch64__)
    return "aarch64-unknown-linux-gnu";
#elif defined(__linux__) && defined(__i386__)
    return "i686-unknown-linux-gnu";
#elif defined(__linux__) && defined(__arm__)
    return "arm-unknown-linux-gnueabihf";
#else
    return "unknown";
#endif
}

void cast_print_version(void) {
    printf("cast %s\n", CAST_VERSION);
    printf("commit: %s\n", CAST_BUILD_COMMIT);
    printf("host: %s\n", build_host());
#ifdef NDEBUG
    printf("profile: release\n");
#else
    printf("profile: debug\n");
#endif
}

void cast_print_main_help(void) {
    printf("Cast is a build tool for C and C++ projects. It automates compiler toolchain detection, manifest configuration via `Cast.toml`, incremental compilation tracking source and header modifications, test runner execution, syntax validation, and code formatting.\n\n");
    print_help_usage("cast [OPTIONS] <COMMAND>");
    print_help_heading("Commands:");
    printf("  new    Create a new C or C++ project directory\n");
    printf("  init   Create a new C or C++ project in the current working directory\n");
    printf("  build  Compile the C/C++ project package\n");
    printf("  run    Build and execute the binary target\n");
    printf("  test   Discover, build, and execute unit tests under `tests/`\n");
    printf("  check  Check project code for compilation and syntax errors without linking\n");
    printf("  update Update git and registry dependencies in Cast.lock\n");
    printf("  clean  Remove target build directory, or the global cache with --cache\n");
    printf("  self   Manage the cast binary itself\n");
    printf("  fmt    Format source code files using `clang-format`\n");
    printf("  info   Inspect project package metadata and toolchain configuration\n");
    printf("  help   Print this message or the help of the given subcommand\n\n");
    print_help_heading("Options:");
    printf("  -v, --verbose  Use verbose output\n");
    printf("  -h, --help     Print help\n");
    printf("  -V, --version  Print version\n");
}

static void print_verbose_help_options(void) {
    printf("  -v, --verbose Use verbose output\n");
    printf("  -h, --help    Print help\n");
}

static void print_scaffold_options(void) {
    print_help_heading("Options:");
    printf("      --c       Create a C project\n");
    printf("      --cpp     Create a C++ project (default)\n");
    printf("      --cxx     Alias for --cpp\n");
    printf("      --lib     Create a static library project\n");
    printf("      --dylib   Create a dynamic library project\n");
    printf("      --shared  Alias for --dylib\n");
    print_verbose_help_options();
}

static void print_build_options(const char *release_text, const char *jobs_text) {
    print_help_heading("Options:");
    printf("  -r, --release %s\n", release_text);
    printf("  -j, --jobs <N> %s\n", jobs_text);
    printf("      --offline Use only the dependency cache, no fetching\n");
    print_verbose_help_options();
}

void cast_print_command_help(const char *cmd) {
    if (strcmp(cmd, "new") == 0) {
        printf("Create a new C or C++ project directory.\n\n");
        print_help_usage("cast new [OPTIONS] <PATH>");
        print_help_heading("Arguments:");
        printf("  <PATH>  Directory to create the project in\n\n");
        print_scaffold_options();
    } else if (strcmp(cmd, "init") == 0) {
        printf("Create a new C or C++ project in the current working directory.\n\n");
        print_help_usage("cast init [OPTIONS]");
        print_scaffold_options();
    } else if (strcmp(cmd, "build") == 0) {
        printf("Compile the C/C++ project package.\n\n");
        print_help_usage("cast build [OPTIONS]");
        print_build_options("Build in release mode", "Compile with N parallel jobs (default: CPU count)");
    } else if (strcmp(cmd, "run") == 0) {
        printf("Build and execute the binary target.\n\n");
        print_help_usage("cast run [OPTIONS] [-- <ARGS>...]");
        print_help_heading("Arguments:");
        printf("  <ARGS>...  Arguments passed to the program, after `--`\n\n");
        print_build_options("Build in release mode", "Compile with N parallel jobs (default: CPU count)");
    } else if (strcmp(cmd, "test") == 0) {
        printf("Discover, build, and execute unit tests under `tests/`.\n\n");
        print_help_usage("cast test [OPTIONS]");
        print_build_options("Build in release mode", "Compile with N parallel jobs (default: CPU count)");
    } else if (strcmp(cmd, "check") == 0) {
        printf("Check project code for compilation and syntax errors without linking.\n\n");
        print_help_usage("cast check [OPTIONS]");
        print_build_options("Check in release mode", "Check with N parallel jobs (default: CPU count)");
    } else if (strcmp(cmd, "update") == 0) {
        printf("Update git and registry dependencies in Cast.lock.\n\n");
        print_help_usage("cast update [OPTIONS] [NAME]");
        print_help_heading("Arguments:");
        printf("  [NAME]  Update only this dependency\n\n");
        print_help_heading("Options:");
        printf("      --offline Use only the dependency cache, no fetching\n");
        print_verbose_help_options();
    } else if (strcmp(cmd, "clean") == 0) {
        printf("Remove the target build directory, the global dependency cache, or both.\n\n");
        print_help_usage("cast clean [OPTIONS]");
        print_help_heading("Options:");
        printf("      --cache   Remove only the global dependency cache (CAST_HOME/cache)\n");
        printf("      --all     Remove the target build directory and the global cache\n");
        print_verbose_help_options();
    } else if (strcmp(cmd, "fmt") == 0) {
        printf("Format source code files using `clang-format`.\n\n");
        print_help_usage("cast fmt [OPTIONS]");
        print_help_heading("Options:");
        printf("      --check   Check formatting without changing files\n");
        print_verbose_help_options();
    } else if (strcmp(cmd, "info") == 0) {
        printf("Inspect project package metadata and toolchain configuration.\n\n");
        print_help_usage("cast info [OPTIONS]");
        print_help_heading("Options:");
        printf("      --json    Print machine-readable JSON\n");
        print_verbose_help_options();
    } else if (strcmp(cmd, "self") == 0) {
        printf("Manage the cast binary itself.\n\n");
        print_help_usage("cast self update [OPTIONS]");
        print_help_heading("Commands:");
        printf("  update  Update cast to the newest release on its channel\n\n");
        print_help_heading("Options:");
        printf("      --check   Only report whether an update is available\n");
        print_verbose_help_options();
    } else if (strcmp(cmd, "help") == 0) {
        printf("Print help for Cast or for one subcommand.\n\n");
        print_help_usage("cast help [COMMAND]");
    }
}

