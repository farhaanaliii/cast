#include "commands.h"
#include "self.h"
#include "version.h"
#include "colors.h"
#include "array.h"
#include "process.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>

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

static void print_version(void) {
    printf("cast %s\n", CAST_VERSION);
    printf("commit: %s\n", CAST_BUILD_COMMIT);
    printf("host: %s\n", build_host());
#ifdef NDEBUG
    printf("profile: release\n");
#else
    printf("profile: debug\n");
#endif
}

static void print_main_help(void) {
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

static bool is_command(const char *cmd) {
    const char *commands[] = { "new", "init", "build", "run", "test", "check", "update", "clean", "fmt", "info", "self", "help" };
    for (size_t i = 0; i < sizeof(commands) / sizeof(commands[0]); i++) {
        if (strcmp(cmd, commands[i]) == 0) return true;
    }
    return false;
}

static void print_command_help(const char *cmd) {
    if (strcmp(cmd, "new") == 0) {
        printf("Create a new C or C++ project directory.\n\n");
        print_help_usage("cast new [OPTIONS] <PATH>");
        print_help_heading("Arguments:");
        printf("  <PATH>  Directory to create the project in\n\n");
        print_help_heading("Options:");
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
        print_help_usage("cast init [OPTIONS]");
        print_help_heading("Options:");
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
        print_help_usage("cast build [OPTIONS]");
        print_help_heading("Options:");
        printf("  -r, --release Build in release mode\n");
        printf("  -j, --jobs <N> Compile with N parallel jobs (default: CPU count)\n");
        printf("      --offline Use only the dependency cache, no fetching\n");
        printf("  -v, --verbose Use verbose output\n");
        printf("  -h, --help    Print help\n");
    } else if (strcmp(cmd, "run") == 0) {
        printf("Build and execute the binary target.\n\n");
        print_help_usage("cast run [OPTIONS] [-- <ARGS>...]");
        print_help_heading("Arguments:");
        printf("  <ARGS>...  Arguments passed to the program, after `--`\n\n");
        print_help_heading("Options:");
        printf("  -r, --release Build in release mode\n");
        printf("  -j, --jobs <N> Compile with N parallel jobs (default: CPU count)\n");
        printf("      --offline Use only the dependency cache, no fetching\n");
        printf("  -v, --verbose Use verbose output\n");
        printf("  -h, --help    Print help\n");
    } else if (strcmp(cmd, "test") == 0) {
        printf("Discover, build, and execute unit tests under `tests/`.\n\n");
        print_help_usage("cast test [OPTIONS]");
        print_help_heading("Options:");
        printf("  -r, --release Build in release mode\n");
        printf("  -j, --jobs <N> Compile with N parallel jobs (default: CPU count)\n");
        printf("      --offline Use only the dependency cache, no fetching\n");
        printf("  -v, --verbose Use verbose output\n");
        printf("  -h, --help    Print help\n");
    } else if (strcmp(cmd, "check") == 0) {
        printf("Check project code for compilation and syntax errors without linking.\n\n");
        print_help_usage("cast check [OPTIONS]");
        print_help_heading("Options:");
        printf("  -r, --release Check in release mode\n");
        printf("  -j, --jobs <N> Check with N parallel jobs (default: CPU count)\n");
        printf("      --offline Use only the dependency cache, no fetching\n");
        printf("  -v, --verbose Use verbose output\n");
        printf("  -h, --help    Print help\n");
    } else if (strcmp(cmd, "update") == 0) {
        printf("Update git and registry dependencies in Cast.lock.\n\n");
        print_help_usage("cast update [OPTIONS] [NAME]");
        print_help_heading("Arguments:");
        printf("  [NAME]  Update only this dependency\n\n");
        print_help_heading("Options:");
        printf("      --offline Use only the dependency cache, no fetching\n");
        printf("  -v, --verbose Use verbose output\n");
        printf("  -h, --help    Print help\n");
    } else if (strcmp(cmd, "clean") == 0) {
        printf("Remove the target build directory, the global dependency cache, or both.\n\n");
        print_help_usage("cast clean [OPTIONS]");
        print_help_heading("Options:");
        printf("      --cache   Remove only the global dependency cache (CAST_HOME/cache)\n");
        printf("      --all     Remove the target build directory and the global cache\n");
        printf("  -v, --verbose Use verbose output\n");
        printf("  -h, --help    Print help\n");
    } else if (strcmp(cmd, "fmt") == 0) {
        printf("Format source code files using `clang-format`.\n\n");
        print_help_usage("cast fmt [OPTIONS]");
        print_help_heading("Options:");
        printf("      --check   Check formatting without changing files\n");
        printf("  -v, --verbose Use verbose output\n");
        printf("  -h, --help    Print help\n");
    } else if (strcmp(cmd, "info") == 0) {
        printf("Inspect project package metadata and toolchain configuration.\n\n");
        print_help_usage("cast info [OPTIONS]");
        print_help_heading("Options:");
        printf("      --json    Print machine-readable JSON\n");
        printf("  -v, --verbose Use verbose output\n");
        printf("  -h, --help    Print help\n");
    } else if (strcmp(cmd, "self") == 0) {
        printf("Manage the cast binary itself.\n\n");
        print_help_usage("cast self update [OPTIONS]");
        print_help_heading("Commands:");
        printf("  update  Update cast to the newest release on its channel\n\n");
        print_help_heading("Options:");
        printf("      --check   Only report whether an update is available\n");
        printf("  -v, --verbose Use verbose output\n");
        printf("  -h, --help    Print help\n");
    } else if (strcmp(cmd, "help") == 0) {
        printf("Print help for Cast or for one subcommand.\n\n");
        print_help_usage("cast help [COMMAND]");
    }
}

static int error_unexpected(const char *cmd, const char *arg) {
    print_error("unexpected argument `%s` for `cast %s`", arg, cmd);
    print_usage("cast %s [OPTIONS]", cmd);
    print_help_hint("try `cast help %s` for more information", cmd);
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
        print_error("`--c` and `--cpp` cannot be used together for `cast %s`", cmd);
        return 1;
    }
    if (options->is_lib && options->is_dylib) {
        print_error("`--lib` and `--dylib` cannot be used together for `cast %s`", cmd);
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
        print_error("`--jobs` requires a positive number for `cast %s`", cmd);
        return false;
    }
    for (const char *p = value; *p; p++) {
        if (!isdigit((unsigned char)*p)) {
            print_error("invalid value `%s` for `--jobs` for `cast %s`: expected a positive number", value, cmd);
            return false;
        }
    }
    long parsed = strtol(value, NULL, 10);
    if (parsed < 1 || parsed > 256) {
        print_error("invalid value `%s` for `--jobs` for `cast %s`: expected a number from 1 to 256", value, cmd);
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
            print_error("`--jobs` requires a positive number for `cast %s`", cmd);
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
            print_version();
            return 0;
        } else if (arg[0] == '-') {
            print_error("unexpected argument `%s`", arg);
            print_usage("cast [OPTIONS] <COMMAND>");
            print_help_hint("try `cast --help` for more information");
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
        print_error("unrecognized subcommand `%s`", cmd);
        print_usage("cast [OPTIONS] <COMMAND>");
        print_help_hint("try `cast --help` for more information");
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
            print_error("unrecognized subcommand `%s`", argv[args_start]);
            print_help_hint("try `cast --help` for more information");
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
                print_error("the following required argument was not provided: <PATH>");
                print_usage("cast new [OPTIONS] <PATH>");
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
        bool cache_only = false;
        bool all = false;
        for (int i = args_start; i < argc; i++) {
            if (is_help_flag(argv[i])) {
                print_command_help(cmd);
                return 0;
            } else if (strcmp(argv[i], "--cache") == 0) {
                cache_only = true;
            } else if (strcmp(argv[i], "--all") == 0) {
                all = true;
            } else if (!is_verbose_flag(argv[i])) {
                return error_unexpected(cmd, argv[i]);
            }
        }
        if (cache_only && all) {
            print_error("`--cache` and `--all` cannot be used together for `cast clean`");
            print_usage("cast clean [OPTIONS]");
            print_help_hint("try `cast help clean` for more information");
            return 1;
        }
        return cmd_clean(cache_only, all) ? 0 : 1;
    }

    if (strcmp(cmd, "self") == 0) {
        if (args_start >= argc) {
            print_error("`cast self` requires a subcommand");
            print_usage("cast self update [OPTIONS]");
            print_help_hint("try `cast help self` for more information");
            return 1;
        }
        if (is_help_flag(argv[args_start])) {
            print_command_help(cmd);
            return 0;
        }
        if (strcmp(argv[args_start], "update") != 0) {
            print_error("unrecognized subcommand `%s` for `cast self`", argv[args_start]);
            print_usage("cast self update [OPTIONS]");
            print_help_hint("try `cast help self` for more information");
            return 1;
        }
        bool check_only = false;
        for (int i = args_start + 1; i < argc; i++) {
            if (is_help_flag(argv[i])) {
                print_command_help(cmd);
                return 0;
            } else if (strcmp(argv[i], "--check") == 0) {
                check_only = true;
            } else if (!is_verbose_flag(argv[i])) {
                print_error("unexpected argument `%s` for `cast self update`", argv[i]);
                print_usage("cast self update [OPTIONS]");
                print_help_hint("try `cast help self` for more information");
                return 1;
            }
        }
        return cmd_self_update(check_only) ? 0 : 1;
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

    print_error("unrecognized subcommand `%s`", cmd);
    return 1;
}

int main(int argc, char **argv) {
    cast_self_cleanup_old();
    int code = cast_main(argc, argv);
    if (code != 0 && process_interrupted()) {
        return process_interrupt_exit_code();
    }
    return code;
}
