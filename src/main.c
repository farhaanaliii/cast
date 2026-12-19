#include "commands.h"
#include "array.h"
#include "process.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>

static void print_main_help(void) {
    printf("Cast is a build tool for C and C++ projects. It automates compiler toolchain detection, manifest configuration via `Cast.toml`, incremental compilation tracking source and header modifications, test runner execution, syntax validation, and code formatting.\n\n");
    printf("Usage: cast [OPTIONS] <COMMAND>\n\n");
    printf("Commands:\n");
    printf("  new    Create a new C or C++ project directory\n");
    printf("  init   Create a new C or C++ project in the current working directory\n");
    printf("  build  Compile the C/C++ project package\n");
    printf("  run    Build and execute the binary target\n");
    printf("  test   Discover, build, and execute unit tests under `tests/`\n");
    printf("  check  Check project code for compilation and syntax errors without linking\n");
    printf("  update Update git and registry dependencies in Cast.lock\n");
    printf("  clean  Remove target build directory and generated object artifacts\n");
    printf("  fmt    Format source code files using `clang-format`\n");
    printf("  info   Inspect project package metadata and toolchain configuration\n");
    printf("  help   Print this message or the help of the given subcommand\n\n");
    printf("Options:\n");
    printf("  -v, --verbose  Use verbose output\n");
    printf("  -h, --help     Print help\n");
    printf("  -V, --version  Print version\n");
}

static bool is_command(const char *cmd) {
    const char *commands[] = { "new", "init", "build", "run", "test", "check", "update", "clean", "fmt", "info", "help" };
    for (size_t i = 0; i < sizeof(commands) / sizeof(commands[0]); i++) {
        if (strcmp(cmd, commands[i]) == 0) return true;
    }
    return false;
}

static void print_command_help(const char *cmd) {
    if (strcmp(cmd, "new") == 0) {
        printf("Create a new C or C++ project directory.\n\n");
        printf("Usage: cast new [OPTIONS] <PATH>\n\n");
        printf("Arguments:\n");
        printf("  <PATH>  Directory to create the project in\n\n");
        printf("Options:\n");
        printf("      --c       Create a C project\n");
        printf("      --cpp     Create a C++ project (default)\n");
        printf("      --cxx     Alias for --cpp\n");
        printf("      --lib     Create a static library project\n");
        printf("      --dylib   Create a dynamic library project\n");
        printf("      --shared  Alias for --dylib\n");
        printf("  -v, --verbose Use verbose output\n");
        printf("  -h, --help    Print help\n");
    } else if (strcmp(cmd, "init") == 0) {
        printf("Create a new C or C++ project in the current working directory.\n\n");
        printf("Usage: cast init [OPTIONS]\n\n");
        printf("Options:\n");
        printf("      --c       Create a C project\n");
        printf("      --cpp     Create a C++ project (default)\n");
        printf("      --cxx     Alias for --cpp\n");
        printf("      --lib     Create a static library project\n");
        printf("      --dylib   Create a dynamic library project\n");
        printf("      --shared  Alias for --dylib\n");
        printf("  -v, --verbose Use verbose output\n");
        printf("  -h, --help    Print help\n");
    } else if (strcmp(cmd, "build") == 0) {
        printf("Compile the C/C++ project package.\n\n");
        printf("Usage: cast build [OPTIONS]\n\n");
        printf("Options:\n");
        printf("  -r, --release Build in release mode\n");
        printf("  -j, --jobs <N> Compile with N parallel jobs (default: CPU count)\n");
        printf("      --offline Use only the dependency cache, no fetching\n");
        printf("  -v, --verbose Use verbose output\n");
        printf("  -h, --help    Print help\n");
    } else if (strcmp(cmd, "run") == 0) {
        printf("Build and execute the binary target.\n\n");
        printf("Usage: cast run [OPTIONS] [-- <ARGS>...]\n\n");
        printf("Arguments:\n");
        printf("  <ARGS>...  Arguments passed to the program, after `--`\n\n");
        printf("Options:\n");
        printf("  -r, --release Build in release mode\n");
        printf("  -j, --jobs <N> Compile with N parallel jobs (default: CPU count)\n");
        printf("      --offline Use only the dependency cache, no fetching\n");
        printf("  -v, --verbose Use verbose output\n");
        printf("  -h, --help    Print help\n");
    } else if (strcmp(cmd, "test") == 0) {
        printf("Discover, build, and execute unit tests under `tests/`.\n\n");
        printf("Usage: cast test [OPTIONS]\n\n");
        printf("Options:\n");
        printf("  -r, --release Build in release mode\n");
        printf("  -j, --jobs <N> Compile with N parallel jobs (default: CPU count)\n");
        printf("      --offline Use only the dependency cache, no fetching\n");
        printf("  -v, --verbose Use verbose output\n");
        printf("  -h, --help    Print help\n");
    } else if (strcmp(cmd, "check") == 0) {
        printf("Check project code for compilation and syntax errors without linking.\n\n");
        printf("Usage: cast check [OPTIONS]\n\n");
        printf("Options:\n");
        printf("  -r, --release Check in release mode\n");
        printf("  -j, --jobs <N> Check with N parallel jobs (default: CPU count)\n");
        printf("      --offline Use only the dependency cache, no fetching\n");
        printf("  -v, --verbose Use verbose output\n");
        printf("  -h, --help    Print help\n");
    } else if (strcmp(cmd, "update") == 0) {
        printf("Update git and registry dependencies in Cast.lock.\n\n");
        printf("Usage: cast update [OPTIONS] [NAME]\n\n");
        printf("Arguments:\n");
        printf("  [NAME]  Update only this dependency\n\n");
        printf("Options:\n");
        printf("      --offline Use only the dependency cache, no fetching\n");
        printf("  -v, --verbose Use verbose output\n");
        printf("  -h, --help    Print help\n");
    } else if (strcmp(cmd, "clean") == 0) {
        printf("Remove target build directory and generated object artifacts.\n\n");
        printf("Usage: cast clean [OPTIONS]\n\n");
        printf("Options:\n");
        printf("  -v, --verbose Use verbose output\n");
        printf("  -h, --help    Print help\n");
    } else if (strcmp(cmd, "fmt") == 0) {
        printf("Format source code files using `clang-format`.\n\n");
        printf("Usage: cast fmt [OPTIONS]\n\n");
        printf("Options:\n");
        printf("      --check   Check formatting without changing files\n");
        printf("  -v, --verbose Use verbose output\n");
        printf("  -h, --help    Print help\n");
    } else if (strcmp(cmd, "info") == 0) {
        printf("Inspect project package metadata and toolchain configuration.\n\n");
        printf("Usage: cast info [OPTIONS]\n\n");
        printf("Options:\n");
        printf("      --json    Print machine-readable JSON\n");
        printf("  -v, --verbose Use verbose output\n");
        printf("  -h, --help    Print help\n");
    } else if (strcmp(cmd, "help") == 0) {
        printf("Print help for Cast or for one subcommand.\n\n");
        printf("Usage: cast help [COMMAND]\n");
    }
}

static int error_unexpected(const char *cmd, const char *arg) {
    (void)fprintf(stderr, "error: unexpected argument `%s` for `cast %s`\n", arg, cmd);
    (void)fprintf(stderr, "Usage: cast %s [OPTIONS]\n", cmd);
    (void)fprintf(stderr, "Run `cast help %s` for more information.\n", cmd);
    return 1;
}

static bool is_help_flag(const char *arg) {
    return strcmp(arg, "-h") == 0 || strcmp(arg, "--help") == 0;
}

static bool is_verbose_flag(const char *arg) {
    return strcmp(arg, "-v") == 0 || strcmp(arg, "--verbose") == 0;
}

typedef struct {
    bool is_c;
    bool is_cpp;
    bool is_lib;
    bool is_dylib;
} ScaffoldOptions;

static int parse_scaffold_options(const char *cmd, int argc, char **argv, int start, ScaffoldOptions *options, const char **out_name) {
    for (int i = start; i < argc; i++) {
        const char *arg = argv[i];
        if (is_help_flag(arg)) {
            print_command_help(cmd);
            return -1;
        } else if (is_verbose_flag(arg)) {
            continue;
        } else if (strcmp(arg, "--c") == 0) {
            options->is_c = true;
        } else if (strcmp(arg, "--cpp") == 0 || strcmp(arg, "--cxx") == 0) {
            options->is_cpp = true;
        } else if (strcmp(arg, "--lib") == 0) {
            options->is_lib = true;
        } else if (strcmp(arg, "--dylib") == 0 || strcmp(arg, "--shared") == 0) {
            options->is_dylib = true;
        } else if (arg[0] != '-' && arg[0] != '\0' && out_name && !*out_name) {
            *out_name = arg;
        } else {
            return error_unexpected(cmd, arg);
        }
    }

    if (options->is_c && options->is_cpp) {
        (void)fprintf(stderr, "error: `--c` and `--cpp` cannot be used together for `cast %s`\n", cmd);
        return 1;
    }
    if (options->is_lib && options->is_dylib) {
        (void)fprintf(stderr, "error: `--lib` and `--dylib` cannot be used together for `cast %s`\n", cmd);
        return 1;
    }
    return 0;
}

typedef struct {
    bool release;
    bool verbose;
    bool offline;
    size_t jobs;
} BuildOptions;

static bool parse_jobs_value(const char *cmd, const char *value, size_t *out_jobs) {
    if (!value || *value == '\0') {
        (void)fprintf(stderr, "error: `--jobs` requires a positive number for `cast %s`\n", cmd);
        return false;
    }
    for (const char *p = value; *p; p++) {
        if (!isdigit((unsigned char)*p)) {
            (void)fprintf(stderr, "error: invalid value `%s` for `--jobs` for `cast %s`: expected a positive number\n", value, cmd);
            return false;
        }
    }
    long parsed = strtol(value, NULL, 10);
    if (parsed < 1 || parsed > 256) {
        (void)fprintf(stderr, "error: invalid value `%s` for `--jobs` for `cast %s`: expected a number from 1 to 256\n", value, cmd);
        return false;
    }
    *out_jobs = (size_t)parsed;
    return true;
}

static int parse_jobs_argument(const char *cmd, int argc, char **argv, int *index, BuildOptions *options) {
    const char *arg = argv[*index];
    const char *value = NULL;
    if (strcmp(arg, "-j") == 0 || strcmp(arg, "--jobs") == 0) {
        if (*index + 1 >= argc) {
            (void)fprintf(stderr, "error: `--jobs` requires a positive number for `cast %s`\n", cmd);
            return 1;
        }
        value = argv[++(*index)];
    } else if (strncmp(arg, "--jobs=", 7) == 0) {
        value = arg + 7;
    } else if (strncmp(arg, "-j", 2) == 0 && arg[2] != '\0') {
        value = arg + 2;
    } else {
        return -1;
    }
    return parse_jobs_value(cmd, value, &options->jobs) ? 0 : 1;
}

static int parse_build_options(const char *cmd, int argc, char **argv, int start, BuildOptions *options) {
    for (int i = start; i < argc; i++) {
        const char *arg = argv[i];
        if (is_help_flag(arg)) {
            print_command_help(cmd);
            return -1;
        } else if (strcmp(arg, "-r") == 0 || strcmp(arg, "--release") == 0) {
            options->release = true;
        } else if (strcmp(arg, "--offline") == 0) {
            options->offline = true;
        } else if (is_verbose_flag(arg)) {
            options->verbose = true;
        } else {
            int jobs_parsed = parse_jobs_argument(cmd, argc, argv, &i, options);
            if (jobs_parsed > 0) return jobs_parsed;
            if (jobs_parsed < 0) return error_unexpected(cmd, arg);
        }
    }
    return 0;
}

static int cast_main(int argc, char **argv) {
    if (argc < 2) {
        print_main_help();
        return 1;
    }

    bool verbose = false;
    int cmd_index = -1;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (is_verbose_flag(arg)) {
            verbose = true;
        } else if (is_help_flag(arg)) {
            print_main_help();
            return 0;
        } else if (strcmp(arg, "-V") == 0 || strcmp(arg, "--version") == 0) {
            printf("cast 0.1.0-beta.1\n");
            return 0;
        } else if (arg[0] == '-') {
            (void)fprintf(stderr, "error: unexpected argument `%s`\n", arg);
            (void)fprintf(stderr, "Usage: cast [OPTIONS] <COMMAND>\n");
            (void)fprintf(stderr, "Run `cast --help` for more information.\n");
            return 1;
        } else {
            cmd_index = i;
            break;
        }
    }

    if (cmd_index == -1) {
        print_main_help();
        return 1;
    }

    const char *cmd = argv[cmd_index];
    int args_start = cmd_index + 1;

    if (!is_command(cmd)) {
        (void)fprintf(stderr, "error: unrecognized subcommand `%s`\n", cmd);
        (void)fprintf(stderr, "Usage: cast [OPTIONS] <COMMAND>\n");
        (void)fprintf(stderr, "Run `cast --help` for more information.\n");
        return 1;
    }

    if (strcmp(cmd, "help") == 0) {
        if (args_start == argc) {
            print_main_help();
            return 0;
        }
        if (argc - args_start > 1) {
            return error_unexpected(cmd, argv[args_start + 1]);
        }
        if (!is_command(argv[args_start])) {
            (void)fprintf(stderr, "error: unrecognized subcommand `%s`\n", argv[args_start]);
            (void)fprintf(stderr, "Run `cast --help` for more information.\n");
            return 1;
        }
        print_command_help(argv[args_start]);
        return 0;
    }

    if (strcmp(cmd, "new") == 0 || strcmp(cmd, "init") == 0) {
        ScaffoldOptions options = { .is_c = false, .is_cpp = false, .is_lib = false, .is_dylib = false };
        const char *name = NULL;
        int parsed = parse_scaffold_options(cmd, argc, argv, args_start, &options, strcmp(cmd, "new") == 0 ? &name : NULL);
        if (parsed != 0) return parsed < 0 ? 0 : parsed;

        bool lang_cpp = !options.is_c;
        const char *target_type = options.is_dylib ? "dylib" : (options.is_lib ? "staticlib" : "bin");
        if (strcmp(cmd, "new") == 0) {
            if (!name) {
                (void)fprintf(stderr, "error: the following required argument was not provided: <PATH>\n");
                (void)fprintf(stderr, "Usage: cast new [OPTIONS] <PATH>\n");
                return 1;
            }
            return cmd_new(name, lang_cpp, target_type) ? 0 : 1;
        }
        return cmd_init(lang_cpp, target_type) ? 0 : 1;
    }

    if (strcmp(cmd, "build") == 0 || strcmp(cmd, "test") == 0 || strcmp(cmd, "check") == 0) {
        BuildOptions options = { .release = false, .verbose = verbose, .offline = false, .jobs = 0 };
        int parsed = parse_build_options(cmd, argc, argv, args_start, &options);
        if (parsed != 0) return parsed < 0 ? 0 : parsed;
        if (strcmp(cmd, "build") == 0) return cmd_build(options.release, options.verbose, options.jobs, options.offline) ? 0 : 1;
        if (strcmp(cmd, "test") == 0) return cmd_test(options.release, options.verbose, options.jobs, options.offline) ? 0 : 1;
        return cmd_check(options.release, options.verbose, options.jobs, options.offline) ? 0 : 1;
    }

    if (strcmp(cmd, "run") == 0) {
        BuildOptions options = { .release = false, .verbose = verbose, .offline = false, .jobs = 0 };
        Array trailing_args = string_array_create();
        bool after_separator = false;

        for (int i = args_start; i < argc; i++) {
            const char *arg = argv[i];
            if (after_separator) {
                string_array_push(&trailing_args, arg);
            } else if (strcmp(arg, "--") == 0) {
                after_separator = true;
            } else if (is_help_flag(arg)) {
                print_command_help(cmd);
                string_array_free(&trailing_args);
                return 0;
            } else if (strcmp(arg, "-r") == 0 || strcmp(arg, "--release") == 0) {
                options.release = true;
            } else if (strcmp(arg, "--offline") == 0) {
                options.offline = true;
            } else if (is_verbose_flag(arg)) {
                options.verbose = true;
            } else if (strcmp(arg, "-j") == 0 || strcmp(arg, "--jobs") == 0 || strncmp(arg, "--jobs=", 7) == 0 || (strncmp(arg, "-j", 2) == 0 && arg[2] != '\0')) {
                int jobs_parsed = parse_jobs_argument(cmd, argc, argv, &i, &options);
                if (jobs_parsed > 0) {
                    string_array_free(&trailing_args);
                    return jobs_parsed;
                }
            } else if (arg[0] == '-' && arg[1] != '\0') {
                string_array_free(&trailing_args);
                return error_unexpected(cmd, arg);
            } else {
                string_array_push(&trailing_args, arg);
            }
        }

        bool ok = cmd_run(options.release, options.verbose, options.jobs, options.offline, &trailing_args);
        string_array_free(&trailing_args);
        return ok ? 0 : 1;
    }


    if (strcmp(cmd, "update") == 0) {
        bool offline = false;
        const char *name = NULL;
        for (int i = args_start; i < argc; i++) {
            const char *arg = argv[i];
            if (is_help_flag(arg)) {
                print_command_help(cmd);
                return 0;
            } else if (strcmp(arg, "--offline") == 0) {
                offline = true;
            } else if (is_verbose_flag(arg)) {
                continue;
            } else if (arg[0] != '-' && arg[0] != 0 && !name) {
                name = arg;
            } else {
                return error_unexpected(cmd, arg);
            }
        }
        return cmd_update(name, offline) ? 0 : 1;
    }

    if (strcmp(cmd, "clean") == 0) {
        for (int i = args_start; i < argc; i++) {
            if (is_help_flag(argv[i])) {
                print_command_help(cmd);
                return 0;
            }
            if (!is_verbose_flag(argv[i])) return error_unexpected(cmd, argv[i]);
        }
        return cmd_clean() ? 0 : 1;
    }

    if (strcmp(cmd, "fmt") == 0) {
        bool check_only = false;
        for (int i = args_start; i < argc; i++) {
            if (is_help_flag(argv[i])) {
                print_command_help(cmd);
                return 0;
            } else if (strcmp(argv[i], "--check") == 0) {
                check_only = true;
            } else if (!is_verbose_flag(argv[i])) {
                return error_unexpected(cmd, argv[i]);
            }
        }
        return cmd_fmt(check_only) ? 0 : 1;
    }

    if (strcmp(cmd, "info") == 0) {
        bool json = false;
        for (int i = args_start; i < argc; i++) {
            if (is_help_flag(argv[i])) {
                print_command_help(cmd);
                return 0;
            } else if (strcmp(argv[i], "--json") == 0) {
                json = true;
            } else if (!is_verbose_flag(argv[i])) {
                return error_unexpected(cmd, argv[i]);
            }
        }
        return cmd_info(json) ? 0 : 1;
    }

    (void)fprintf(stderr, "error: unrecognized subcommand `%s`\n", cmd);
    return 1;
}

int main(int argc, char **argv) {
    int code = cast_main(argc, argv);
    if (code != 0 && process_interrupted()) {
        return process_interrupt_exit_code();
    }
    return code;
}
