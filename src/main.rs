use anyhow::Result;
use cast::commands;
use clap::{Parser, Subcommand};

#[derive(Parser)]
#[command(
    name = "cast",
    author,
    version,
    about = "A Cargo-like build tool and package manager for C/C++",
    long_about = "Cast is a modern build manager for C and C++ projects. It automates compiler toolchain detection, manifest configuration via `Cast.toml`, incremental compilation tracking source and header modifications, test runner execution, syntax validation, and code formatting."
)]
struct Cli {
    /// Use verbose output (show exact compiler commands)
    #[arg(short, long, global = true, help = "Use verbose output")]
    verbose: bool,

    #[command(subcommand)]
    command: Commands,
}

#[derive(Subcommand)]
enum Commands {

    #[command(
        about = "Create a new C or C++ project directory",
        long_about = "Generates a new project package at the specified directory path containing `Cast.toml`, standard folder layout (`src/`, `include/`), standard entry points (`main.cpp`/`main.c` or `lib.cpp`/`lib.c`), and a `.gitignore` template."
    )]
    New {
        /// Path or name of the new project directory to create
        #[arg(value_name = "PATH")]
        name: String,

        /// Use C language layout and defaults
        #[arg(long, help = "Initialize project with C toolchain and standards")]
        c: bool,

        /// Use C++ language layout and defaults (default: C++)
        #[arg(long, aliases = ["cxx"], help = "Initialize project with C++ toolchain and standards")]
        cpp: bool,

        /// Create a binary executable package (`bin`, default: binary)
        #[arg(long, help = "Initialize an executable binary package layout")]
        bin: bool,

        /// Create a static library package (`staticlib`, e.g. .a / .lib)
        #[arg(long, help = "Initialize a static library package layout")]
        lib: bool,

        /// Create a dynamic / shared library package (`dylib`, e.g. .so / .dll / .dylib)
        #[arg(long, aliases = ["shared"], help = "Initialize a dynamic library (so/dll) package layout")]
        dylib: bool,
    },

    #[command(
        about = "Create a new C or C++ project in the current working directory",
        long_about = "Initializes an existing directory as a Cast project package by generating `Cast.toml` and default source structure if non-existent."
    )]
    Init {
        /// Use C language layout and defaults
        #[arg(long, help = "Initialize project with C toolchain and standards")]
        c: bool,

        /// Use C++ language layout and defaults (default: C++)
        #[arg(long, aliases = ["cxx"], help = "Initialize project with C++ toolchain and standards")]
        cpp: bool,

        /// Create a binary executable package (`bin`, default: binary)
        #[arg(long, help = "Initialize an executable binary package layout")]
        bin: bool,

        /// Create a static library package (`staticlib`, e.g. .a / .lib)
        #[arg(long, help = "Initialize a static library package layout")]
        lib: bool,

        /// Create a dynamic / shared library package (`dylib`, e.g. .so / .dll / .dylib)
        #[arg(long, aliases = ["shared"], help = "Initialize a dynamic library (so/dll) package layout")]
        dylib: bool,
    },

    #[command(
        about = "Compile the C/C++ project package",
        long_about = "Discovers source files, resolves header dependencies, checks object freshness via modification timestamps, invokes compiler frontend, and links artifacts into `target/debug` or `target/release`."
    )]
    Build {
        /// Build artifacts with full compiler optimizations enabled (`-O3`, `-DNDEBUG`)
        #[arg(short, long, help = "Enable release profile optimizations")]
        release: bool,
    },

    #[command(
        about = "Build and execute the binary target",
        long_about = "Compiles the target package if necessary, then executes the compiled executable binary forwarding any trailing CLI arguments."
    )]
    Run {
        /// Build artifacts with full compiler optimizations enabled (`-O3`, `-DNDEBUG`)
        #[arg(short, long, help = "Enable release profile optimizations")]
        release: bool,

        /// Trailing arguments to pass directly to the target executable binary
        #[arg(last = true, help = "Arguments forwarded to the executed process")]
        args: Vec<String>,
    },

    #[command(
        about = "Discover, build, and execute unit tests under `tests/`",
        long_about = "Scans `tests/` directory for test files (`*.cpp`, `*.c`), builds individual test runners against package objects/headers, executes them, and displays pass/fail metrics."
    )]
    Test {
        /// Build test artifacts in release mode
        #[arg(short, long, help = "Enable release profile for tests")]
        release: bool,
    },

    #[command(
        about = "Check project code for compilation and syntax errors without linking",
        long_about = "Performs fast syntax validation using `-fsyntax-only` without producing binary output files, ideal for rapid developer feedback and IDE/AI agent linting."
    )]
    Check {
        /// Perform syntax checking under release flags
        #[arg(short, long, help = "Check code syntax with release profile flags")]
        release: bool,
    },

    #[command(
        about = "Remove target build directory and generated object artifacts",
        long_about = "Deletes the `target/` directory and all cached object files, dependency graphs, and binary output files."
    )]
    Clean,

    #[command(
        about = "Format source code files using `clang-format`",
        long_about = "Finds all C/C++ source and header files under `src/`, `include/`, and `tests/` and applies formatting rules using `clang-format`."
    )]
    Fmt {
        /// Check format compliance without modifying files on disk
        #[arg(long, help = "Perform dry-run formatting check")]
        check: bool,
    },

    #[command(
        about = "Inspect project package metadata and toolchain configuration",
        long_about = "Displays project configuration, resolved compiler executable paths, language details, source files, and header lists. Supports structured JSON output for AI agents and scripts."
    )]
    Info {
        /// Output project information formatted as a JSON object
        #[arg(long, help = "Emit structured JSON metadata for AI agents and tooling")]
        json: bool,
    },
}

fn main() -> Result<()> {
    let cli = Cli::parse();

    match cli.command {
        Commands::New {
            name,
            c,
            cpp,
            bin: _,
            lib,
            dylib,
        } => {
            let is_cpp = !c || cpp;
            let target_type = if dylib {
                "dylib"
            } else if lib {
                "staticlib"
            } else {
                "bin"
            };
            commands::new::execute(&name, is_cpp, target_type)?;
        }
        Commands::Init {
            c,
            cpp,
            bin: _,
            lib,
            dylib,
        } => {
            let is_cpp = !c || cpp;
            let target_type = if dylib {
                "dylib"
            } else if lib {
                "staticlib"
            } else {
                "bin"
            };
            commands::init::execute(is_cpp, target_type)?;
        }
        Commands::Build { release } => commands::build::execute(release, cli.verbose)?,
        Commands::Run { release, args } => commands::run::execute(release, &args, cli.verbose)?,
        Commands::Test { release } => commands::test::execute(release, cli.verbose)?,
        Commands::Check { release } => commands::check::execute(release, cli.verbose)?,
        Commands::Clean => commands::clean::execute()?,
        Commands::Fmt { check } => commands::fmt::execute(check)?,
        Commands::Info { json } => commands::info::execute(json)?,
    }

    Ok(())
}
