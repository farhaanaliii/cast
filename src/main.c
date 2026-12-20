#include "commands.h"
#include "self.h"
#include "main_internal.h"
#include "colors.h"
#include "array.h"
#include "process.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>

static bool is_command(const char *cmd) {
    const char *commands[] = { "new", "init", "build", "run", "test", "check", "update", "add", "remove", "tree", "search", "clean", "fmt", "info", "self", "help" };
    for (size_t i = 0; i < sizeof(commands) / sizeof(commands[0]); i++) {
        if (strcmp(cmd, commands[i]) == 0) return true;
    }
    return false;
}

/* Usage and/or help hint after an error already printed; either may be
 * NULL when that line is not part of the message. Always returns 1. */
static int print_usage_hint(const char *usage, const char *hint) {
    if (usage) print_usage("%s", usage);
    if (hint) print_help_hint("%s", hint);
    return 1;
}

/* label follows `cast ` in the error and usage; help_cmd is the
 * `cast help <cmd>` target. They differ only for `cast self update`. */
static int error_unexpected(const char *label, const char *help_cmd, const char *arg) {
    print_error("unexpected argument `%s` for `cast %s`", arg, label);
    print_usage("cast %s [OPTIONS]", label);
    print_help_hint("try `cast help %s` for more information", help_cmd);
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
            cast_print_command_help(cmd);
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
            return error_unexpected(cmd, cmd, arg);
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

/* Build flags for build/test/check/run. With trailing_args (run only),
 * plain arguments and `-` are collected for the program, `--` starts
 * collecting everything after it verbatim, and help only counts before
 * `--`. Without it those arguments are unexpected. Either way a
 * `-j`/`--jobs` value is always the next argument, even `--` or `-h`,
 * because parse_jobs_argument consumes it before it can be re-read. */
static int parse_build_options(const char *cmd, int argc, char **argv, int start, BuildOptions *options, Array *trailing_args) {
    bool after_separator = false;
    for (int i = start; i < argc; i++) {
        const char *arg = argv[i];
        if (after_separator) {
            string_array_push(trailing_args, arg);
        } else if (trailing_args && strcmp(arg, "--") == 0) {
            after_separator = true;
        } else if (is_help_flag(arg)) {
            cast_print_command_help(cmd);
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
            if (jobs_parsed == 0) continue;
            if (trailing_args && !(arg[0] == '-' && arg[1] != '\0')) {
                string_array_push(trailing_args, arg);
            } else {
                return error_unexpected(cmd, cmd, arg);
            }
        }
    }
    return 0;
}

/* One or two boolean flags plus help/verbose, for clean/fmt/info and
 * `self update`. flag_b/value_b are NULL when there is only one flag.
 * label/help_cmd keep self's `cast self update` error wording while
 * help still comes from `cast help self`. */
static int parse_flag_options(const char *label, const char *help_cmd, int argc, char **argv, int start, const char *flag_a, bool *value_a, const char *flag_b, bool *value_b) {
    for (int i = start; i < argc; i++) {
        const char *arg = argv[i];
        if (is_help_flag(arg)) {
            cast_print_command_help(help_cmd);
            return -1;
        } else if (strcmp(arg, flag_a) == 0) {
            *value_a = true;
        } else if (flag_b && strcmp(arg, flag_b) == 0) {
            *value_b = true;
        } else if (!is_verbose_flag(arg)) {
            return error_unexpected(label, help_cmd, arg);
        }
    }
    return 0;
}

/* add/remove/search/tree arguments: one positional (none for tree),
 * --registry <name> for add/search, --offline for add/tree/search. */
typedef struct {
    const char *positional;
    const char *registry;
    bool offline;
} DependencyOptions;

static int parse_dependency_options(const char *cmd, int argc, char **argv, int start, DependencyOptions *options) {
    bool positional_required = strcmp(cmd, "tree") != 0;
    bool registry_allowed = strcmp(cmd, "add") == 0 || strcmp(cmd, "search") == 0;
    bool offline_allowed = strcmp(cmd, "remove") != 0;
    for (int i = start; i < argc; i++) {
        const char *arg = argv[i];
        if (is_help_flag(arg)) {
            cast_print_command_help(cmd);
            return -1;
        } else if (registry_allowed && strcmp(arg, "--registry") == 0) {
            if (i + 1 >= argc || argv[i + 1][0] == '\0') {
                print_error("`--registry` requires a registry name for `cast %s`", cmd);
                return 1;
            }
            options->registry = argv[++i];
        } else if (registry_allowed && strncmp(arg, "--registry=", 11) == 0) {
            if (arg[11] == '\0') {
                print_error("`--registry` requires a registry name for `cast %s`", cmd);
                return 1;
            }
            options->registry = arg + 11;
        } else if (offline_allowed && strcmp(arg, "--offline") == 0) {
            options->offline = true;
        } else if (is_verbose_flag(arg)) {
            continue;
        } else if (positional_required && arg[0] != '-' && arg[0] != '\0' && !options->positional) {
            options->positional = arg;
        } else {
            return error_unexpected(cmd, cmd, arg);
        }
    }
    if (positional_required && !options->positional) {
        print_error("the following required argument was not provided: <%s>",
                    strcmp(cmd, "search") == 0 ? "QUERY" : "NAME");
        return print_usage_hint(strcmp(cmd, "add") == 0 ? "cast add [OPTIONS] <NAME[@VERSION]>" : strcmp(cmd, "search") == 0 ? "cast search [OPTIONS] <QUERY>"
                                                                                                                             : "cast remove [OPTIONS] <NAME>",
                                NULL);
    }
    return 0;
}

static int cast_main(int argc, char **argv) {
    if (argc < 2) {
        cast_print_main_help();
        return 1;
    }

    bool verbose = false;
    int cmd_index = -1;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (is_verbose_flag(arg)) {
            verbose = true;
        } else if (is_help_flag(arg)) {
            cast_print_main_help();
            return 0;
        } else if (strcmp(arg, "-V") == 0 || strcmp(arg, "--version") == 0) {
            cast_print_version();
            return 0;
        } else if (arg[0] == '-') {
            print_error("unexpected argument `%s`", arg);
            return print_usage_hint("cast [OPTIONS] <COMMAND>", "try `cast --help` for more information");
        } else {
            cmd_index = i;
            break;
        }
    }

    if (cmd_index == -1) {
        cast_print_main_help();
        return 1;
    }

    const char *cmd = argv[cmd_index];
    int args_start = cmd_index + 1;

    if (!is_command(cmd)) {
        print_error("unrecognized subcommand `%s`", cmd);
        return print_usage_hint("cast [OPTIONS] <COMMAND>", "try `cast --help` for more information");
    }

    if (strcmp(cmd, "help") == 0) {
        if (args_start == argc) {
            cast_print_main_help();
            return 0;
        }
        if (argc - args_start > 1) {
            return error_unexpected(cmd, cmd, argv[args_start + 1]);
        }
        if (!is_command(argv[args_start])) {
            print_error("unrecognized subcommand `%s`", argv[args_start]);
            return print_usage_hint(NULL, "try `cast --help` for more information");
        }
        cast_print_command_help(argv[args_start]);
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
                return print_usage_hint("cast new [OPTIONS] <PATH>", NULL);
            }
            return cmd_new(name, lang_cpp, target_type) ? 0 : 1;
        }
        return cmd_init(lang_cpp, target_type) ? 0 : 1;
    }

    if (strcmp(cmd, "build") == 0 || strcmp(cmd, "test") == 0 || strcmp(cmd, "check") == 0) {
        BuildOptions options = { .release = false, .verbose = verbose, .offline = false, .jobs = 0 };
        int parsed = parse_build_options(cmd, argc, argv, args_start, &options, NULL);
        if (parsed != 0) return parsed < 0 ? 0 : parsed;
        if (strcmp(cmd, "build") == 0) return cmd_build(options.release, options.verbose, options.jobs, options.offline) ? 0 : 1;
        if (strcmp(cmd, "test") == 0) return cmd_test(options.release, options.verbose, options.jobs, options.offline) ? 0 : 1;
        return cmd_check(options.release, options.verbose, options.jobs, options.offline) ? 0 : 1;
    }

    if (strcmp(cmd, "run") == 0) {
        BuildOptions options = { .release = false, .verbose = verbose, .offline = false, .jobs = 0 };
        Array trailing_args = string_array_create();
        int parsed = parse_build_options(cmd, argc, argv, args_start, &options, &trailing_args);
        if (parsed != 0) {
            string_array_free(&trailing_args);
            return parsed < 0 ? 0 : parsed;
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
                cast_print_command_help(cmd);
                return 0;
            } else if (strcmp(arg, "--offline") == 0) {
                offline = true;
            } else if (is_verbose_flag(arg)) {
                continue;
            } else if (arg[0] != '-' && arg[0] != 0 && !name) {
                name = arg;
            } else {
                return error_unexpected(cmd, cmd, arg);
            }
        }
        return cmd_update(name, offline) ? 0 : 1;
    }

    if (strcmp(cmd, "add") == 0 || strcmp(cmd, "remove") == 0 ||
        strcmp(cmd, "tree") == 0 || strcmp(cmd, "search") == 0) {
        DependencyOptions options = { .positional = NULL, .registry = NULL, .offline = false };
        int parsed = parse_dependency_options(cmd, argc, argv, args_start, &options);
        if (parsed != 0) return parsed < 0 ? 0 : parsed;
        if (strcmp(cmd, "add") == 0) return cmd_add(options.positional, options.registry, options.offline) ? 0 : 1;
        if (strcmp(cmd, "remove") == 0) return cmd_remove(options.positional) ? 0 : 1;
        if (strcmp(cmd, "tree") == 0) return cmd_tree(options.offline) ? 0 : 1;
        return cmd_search(options.positional, options.registry, options.offline) ? 0 : 1;
    }

    if (strcmp(cmd, "clean") == 0) {
        bool cache_only = false;
        bool all = false;
        int parsed = parse_flag_options(cmd, cmd, argc, argv, args_start, "--cache", &cache_only, "--all", &all);
        if (parsed != 0) return parsed < 0 ? 0 : parsed;
        if (cache_only && all) {
            print_error("`--cache` and `--all` cannot be used together for `cast clean`");
            return print_usage_hint("cast clean [OPTIONS]", "try `cast help clean` for more information");
        }
        return cmd_clean(cache_only, all) ? 0 : 1;
    }

    if (strcmp(cmd, "self") == 0) {
        if (args_start >= argc) {
            print_error("`cast self` requires a subcommand");
            return print_usage_hint("cast self update [OPTIONS]", "try `cast help self` for more information");
        }
        if (is_help_flag(argv[args_start])) {
            cast_print_command_help(cmd);
            return 0;
        }
        if (strcmp(argv[args_start], "update") != 0) {
            print_error("unrecognized subcommand `%s` for `cast self`", argv[args_start]);
            return print_usage_hint("cast self update [OPTIONS]", "try `cast help self` for more information");
        }
        bool check_only = false;
        int parsed = parse_flag_options("self update", cmd, argc, argv, args_start + 1, "--check", &check_only, NULL, NULL);
        if (parsed != 0) return parsed < 0 ? 0 : parsed;
        return cmd_self_update(check_only) ? 0 : 1;
    }

    if (strcmp(cmd, "fmt") == 0) {
        bool check_only = false;
        int parsed = parse_flag_options(cmd, cmd, argc, argv, args_start, "--check", &check_only, NULL, NULL);
        if (parsed != 0) return parsed < 0 ? 0 : parsed;
        return cmd_fmt(check_only) ? 0 : 1;
    }

    if (strcmp(cmd, "info") == 0) {
        bool json = false;
        int parsed = parse_flag_options(cmd, cmd, argc, argv, args_start, "--json", &json, NULL, NULL);
        if (parsed != 0) return parsed < 0 ? 0 : parsed;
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
