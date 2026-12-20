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
    printf("  add    Add a registry dependency to Cast.toml\n");
    printf("  remove Remove a dependency from Cast.toml\n");
    printf("  tree   Display the dependency tree\n");
    printf("  search Search the registry index for packages\n");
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

/* Command help, in the order the commands have always been listed.
 * options holds the command-specific option lines; the shared
 * -v/-h lines are appended after them, and a NULL options means the
 * command has no Options section. block_heading/block_line are the
 * Arguments or Commands block between usage and options, or NULL. */
static const char scaffold_help_options[] =
    "      --c       Create a C project\n"
    "      --cpp     Create a C++ project (default)\n"
    "      --cxx     Alias for --cpp\n"
    "      --lib     Create a static library project\n"
    "      --dylib   Create a dynamic library project\n"
    "      --shared  Alias for --dylib\n";
static const char build_help_options[] =
    "  -r, --release Build in release mode\n"
    "  -j, --jobs <N> Compile with N parallel jobs (default: CPU count)\n"
    "      --offline Use only the dependency cache, no fetching\n";
static const char check_help_options[] =
    "  -r, --release Check in release mode\n"
    "  -j, --jobs <N> Check with N parallel jobs (default: CPU count)\n"
    "      --offline Use only the dependency cache, no fetching\n";

typedef struct {
    const char *cmd;
    const char *description;
    const char *usage;
    const char *block_heading;
    const char *block_line;
    const char *options;
} CommandHelp;

static const CommandHelp command_help[] = {
    { "new", "Create a new C or C++ project directory.", "cast new [OPTIONS] <PATH>", "Arguments:", "  <PATH>  Directory to create the project in", scaffold_help_options },
    { "init", "Create a new C or C++ project in the current working directory.", "cast init [OPTIONS]", NULL, NULL, scaffold_help_options },
    { "build", "Compile the C/C++ project package.", "cast build [OPTIONS]", NULL, NULL, build_help_options },
    { "run", "Build and execute the binary target.", "cast run [OPTIONS] [-- <ARGS>...]", "Arguments:", "  <ARGS>...  Arguments passed to the program, after `--`", build_help_options },
    { "test", "Discover, build, and execute unit tests under `tests/`.", "cast test [OPTIONS]", NULL, NULL, build_help_options },
    { "check", "Check project code for compilation and syntax errors without linking.", "cast check [OPTIONS]", NULL, NULL, check_help_options },
    { "update", "Update git and registry dependencies in Cast.lock.", "cast update [OPTIONS] [NAME]", "Arguments:", "  [NAME]  Update only this dependency", "      --offline Use only the dependency cache, no fetching\n" },
    { "add", "Add a registry dependency to Cast.toml and Cast.lock.", "cast add [OPTIONS] <NAME[@VERSION]>", "Arguments:", "  <NAME[@VERSION]>  Package name, optionally with an exact version", "      --registry <NAME> Registry to add from (default: cast)\n      --offline Use only the dependency cache, no fetching\n" },
    { "remove", "Remove a dependency from Cast.toml and Cast.lock.", "cast remove [OPTIONS] <NAME>", "Arguments:", "  <NAME>  Dependency to remove", NULL },
    { "tree", "Display the dependency tree.", "cast tree [OPTIONS]", NULL, NULL, "      --offline Use only the dependency cache, no fetching\n" },
    { "search", "Search the registry index for packages.", "cast search [OPTIONS] <QUERY>", "Arguments:", "  <QUERY>  Package name substring to search for", "      --registry <NAME> Registry to search (default: cast)\n      --offline Use only the dependency cache, no fetching\n" },
    { "clean", "Remove the target build directory, the global dependency cache, or both.", "cast clean [OPTIONS]", NULL, NULL, "      --cache   Remove only the global dependency cache (CAST_HOME/cache)\n      --all     Remove the target build directory and the global cache\n" },
    { "fmt", "Format source code files using `clang-format`.", "cast fmt [OPTIONS]", NULL, NULL, "      --check   Check formatting without changing files\n" },
    { "info", "Inspect project package metadata and toolchain configuration.", "cast info [OPTIONS]", NULL, NULL, "      --json    Print machine-readable JSON\n" },
    { "self", "Manage the cast binary itself.", "cast self update [OPTIONS]", "Commands:", "  update  Update cast to the newest release on its channel", "      --check   Only report whether an update is available\n" },
    { "help", "Print help for Cast or for one subcommand.", "cast help [COMMAND]", NULL, NULL, NULL },
};

void cast_print_command_help(const char *cmd) {
    for (size_t i = 0; i < sizeof(command_help) / sizeof(command_help[0]); i++) {
        const CommandHelp *help = &command_help[i];
        if (strcmp(cmd, help->cmd) != 0) continue;
        printf("%s\n\n", help->description);
        print_help_usage("%s", help->usage);
        if (help->block_heading) {
            print_help_heading(help->block_heading);
            printf("%s\n\n", help->block_line);
        }
        if (help->options) {
            print_help_heading("Options:");
            printf("%s", help->options);
            printf("  -v, --verbose Use verbose output\n");
            printf("  -h, --help    Print help\n");
        }
        return;
    }
}
