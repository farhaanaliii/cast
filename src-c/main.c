#include "commands.h"
#include "str.h"
#include "array.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void print_main_help(void) {
    printf("Cast is a modern build manager for C and C++ projects. It automates compiler toolchain detection, manifest configuration via `Cast.toml`, incremental compilation tracking source and header modifications, test runner execution, syntax validation, and code formatting.\n\n");
    printf("Usage: cast [OPTIONS] <COMMAND>\n\n");
    printf("Commands:\n");
    printf("  new    Create a new C or C++ project directory\n");
    printf("  init   Create a new C or C++ project in the current working directory\n");
    printf("  build  Compile the C/C++ project package\n");
    printf("  run    Build and execute the binary target\n");
    printf("  test   Discover, build, and execute unit tests under `tests/` \n");
    printf("  check  Check project code for compilation and syntax errors without linking\n");
    printf("  clean  Remove target build directory and generated object artifacts\n");
    printf("  fmt    Format source code files using `clang-format` \n");
    printf("  info   Inspect project package metadata and toolchain configuration\n");
    printf("  help   Print this message or the help of the given subcommand(s)\n\n");
    printf("Options:\n");
    printf("  -v, --verbose  Use verbose output\n");
    printf("  -h, --help     Print help (see a summary with '-h')\n");
    printf("  -V, --version  Print version\n");
}

int main(int argc, char **argv) {
    if (argc < 2) {
        print_main_help();
        return 1;
    }

    bool verbose = false;
    int cmd_index = -1;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-v") == 0 || strcmp(argv[i], "--verbose") == 0) {
            verbose = true;
        } else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            print_main_help();
            return 0;
        } else if (strcmp(argv[i], "-V") == 0 || strcmp(argv[i], "--version") == 0) {
            printf("cast 0.1.0\n");
            return 0;
        } else if (argv[i][0] != '-') {
            cmd_index = i;
            break;
        }
    }

    if (cmd_index == -1) {
        print_main_help();
        return 1;
    }

    const char *cmd = argv[cmd_index];

    if (strcmp(cmd, "help") == 0) {
        print_main_help();
        return 0;
    }

    if (strcmp(cmd, "new") == 0) {
        const char *name = NULL;
        bool is_c = false;
        bool is_cpp = false;
        bool is_lib = false;
        bool is_dylib = false;

        for (int i = cmd_index + 1; i < argc; i++) {
            if (strcmp(argv[i], "--c") == 0) is_c = true;
            else if (strcmp(argv[i], "--cpp") == 0 || strcmp(argv[i], "--cxx") == 0) is_cpp = true;
            else if (strcmp(argv[i], "--lib") == 0) is_lib = true;
            else if (strcmp(argv[i], "--dylib") == 0 || strcmp(argv[i], "--shared") == 0) is_dylib = true;
            else if (argv[i][0] != '-' && !name) name = argv[i];
        }

        if (!name) {
            fprintf(stderr, "error: standard argument PATH required for `cast new`\n");
            return 1;
        }

        bool lang_cpp = !is_c || is_cpp;
        const char *target_type = is_dylib ? "dylib" : (is_lib ? "staticlib" : "bin");
        return cmd_new(name, lang_cpp, target_type) ? 0 : 1;
    }

    if (strcmp(cmd, "init") == 0) {
        bool is_c = false;
        bool is_cpp = false;
        bool is_lib = false;
        bool is_dylib = false;

        for (int i = cmd_index + 1; i < argc; i++) {
            if (strcmp(argv[i], "--c") == 0) is_c = true;
            else if (strcmp(argv[i], "--cpp") == 0 || strcmp(argv[i], "--cxx") == 0) is_cpp = true;
            else if (strcmp(argv[i], "--lib") == 0) is_lib = true;
            else if (strcmp(argv[i], "--dylib") == 0 || strcmp(argv[i], "--shared") == 0) is_dylib = true;
        }

        bool lang_cpp = !is_c || is_cpp;
        const char *target_type = is_dylib ? "dylib" : (is_lib ? "staticlib" : "bin");
        return cmd_init(lang_cpp, target_type) ? 0 : 1;
    }

    if (strcmp(cmd, "build") == 0) {
        bool release = false;
        for (int i = cmd_index + 1; i < argc; i++) {
            if (strcmp(argv[i], "-r") == 0 || strcmp(argv[i], "--release") == 0) release = true;
            else if (strcmp(argv[i], "-v") == 0 || strcmp(argv[i], "--verbose") == 0) verbose = true;
        }
        return cmd_build(release, verbose) ? 0 : 1;
    }

    if (strcmp(cmd, "run") == 0) {
        bool release = false;
        Array trailing_args = string_array_create();

        int i = cmd_index + 1;
        for (; i < argc; i++) {
            if (strcmp(argv[i], "--") == 0) {
                i++;
                break;
            }
            if (strcmp(argv[i], "-r") == 0 || strcmp(argv[i], "--release") == 0) release = true;
            else if (strcmp(argv[i], "-v") == 0 || strcmp(argv[i], "--verbose") == 0) verbose = true;
            else if (argv[i][0] != '-') {
                string_array_push(&trailing_args, argv[i]);
            }
        }

        for (; i < argc; i++) {
            string_array_push(&trailing_args, argv[i]);
        }

        bool ok = cmd_run(release, verbose, &trailing_args);
        string_array_free(&trailing_args);
        return ok ? 0 : 1;
    }

    if (strcmp(cmd, "test") == 0) {
        bool release = false;
        for (int i = cmd_index + 1; i < argc; i++) {
            if (strcmp(argv[i], "-r") == 0 || strcmp(argv[i], "--release") == 0) release = true;
            else if (strcmp(argv[i], "-v") == 0 || strcmp(argv[i], "--verbose") == 0) verbose = true;
        }
        return cmd_test(release, verbose) ? 0 : 1;
    }

    if (strcmp(cmd, "check") == 0) {
        bool release = false;
        for (int i = cmd_index + 1; i < argc; i++) {
            if (strcmp(argv[i], "-r") == 0 || strcmp(argv[i], "--release") == 0) release = true;
            else if (strcmp(argv[i], "-v") == 0 || strcmp(argv[i], "--verbose") == 0) verbose = true;
        }
        return cmd_check(release, verbose) ? 0 : 1;
    }

    if (strcmp(cmd, "clean") == 0) {
        return cmd_clean() ? 0 : 1;
    }

    if (strcmp(cmd, "fmt") == 0) {
        bool check_only = false;
        for (int i = cmd_index + 1; i < argc; i++) {
            if (strcmp(argv[i], "--check") == 0) check_only = true;
        }
        return cmd_fmt(check_only) ? 0 : 1;
    }

    if (strcmp(cmd, "info") == 0) {
        bool json = false;
        for (int i = cmd_index + 1; i < argc; i++) {
            if (strcmp(argv[i], "--json") == 0) json = true;
        }
        return cmd_info(json) ? 0 : 1;
    }

    fprintf(stderr, "error: unrecognized subcommand `%s`\n", cmd);
    return 1;
}
