#include "compiler.h"
#include "fs.h"
#include "colors.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

void compiler_free(Compiler *compiler) {
    string_free(&compiler->path);
    string_array_free(&compiler->prefix_args);
}

/* Cast drives GCC/Clang-style flags and depfiles. MSVC cl.exe speaks
 * a different flag language, so it is rejected plainly instead of
 * failing later with unreadable compiler errors. */
static bool is_msvc_name(const char *name) {
    String base = string_create(NULL);
    fs_path_basename(name, &base);
    for (size_t i = 0; i < base.len; i++) {
        base.data[i] = (char)tolower((unsigned char)base.data[i]);
    }
    bool msvc = strcmp(base.data, "cl") == 0 || strcmp(base.data, "cl.exe") == 0 ||
                strcmp(base.data, "clang-cl") == 0 || strcmp(base.data, "clang-cl.exe") == 0;
    string_free(&base);
    return msvc;
}

static bool resolve_compiler_command(const char *command, const char *source, bool is_cpp,
                                     Compiler *out_compiler, String *out_error) {
    /* Split "ccache gcc" into program plus prefix arguments. */
    Array tokens = string_array_create();
    String token = string_create(NULL);
    for (const char *p = command; ; p++) {
        if (*p == '\0' || isspace((unsigned char)*p)) {
            if (token.len > 0) {
                string_array_push(&tokens, token.data);
                string_clear(&token);
            }
            if (*p == '\0') break;
        } else {
            string_append_char(&token, *p);
        }
    }
    string_free(&token);
    if (tokens.len == 0) {
        string_append_fmt(out_error, "%s is set but empty, set it to a compiler or unset it", source);
        string_array_free(&tokens);
        return false;
    }
    const char *program = (const char *)array_get(&tokens, 0);
    const char *real = tokens.len > 1 ? (const char *)array_get(&tokens, 1) : program;
    if (is_msvc_name(real) || is_msvc_name(program)) {
        string_append_fmt(out_error, "MSVC (cl.exe) is not supported: Cast needs a GCC or Clang style compiler, install MinGW gcc or clang and set %s to it", source);
        string_array_free(&tokens);
        return false;
    }
    String path = string_create(NULL);
    if (!fs_which(program, &path)) {
        string_append_fmt(out_error, "compiler `%s` from %s was not found on PATH", program, source);
        string_free(&path);
        string_array_free(&tokens);
        return false;
    }
    out_compiler->path = path;
    out_compiler->prefix_args = string_array_create();
    for (size_t i = 1; i < tokens.len; i++) {
        string_array_push(&out_compiler->prefix_args, (const char *)array_get(&tokens, i));
    }
    out_compiler->is_cpp = is_cpp;
    string_array_free(&tokens);
    return true;
}

bool compiler_discover(const Manifest *manifest, Compiler *out_compiler, String *out_error) {
    out_compiler->path = string_create(NULL);
    out_compiler->prefix_args = string_array_create();
    out_compiler->is_cpp = false;
    String lang_lower = string_clone(&manifest->package.lang);
    for (size_t i = 0; i < lang_lower.len; i++) {
        lang_lower.data[i] = (char)tolower((unsigned char)lang_lower.data[i]);
    }
    bool is_cpp = !string_equals(&lang_lower, "c");
    string_free(&lang_lower);

    /* Precedence: manifest compiler, then CC/CXX, then auto-detect
     * g++/clang++/c++ or gcc/clang/cc in that order. */
    const char *configured = manifest->build.compiler.data;
    if (configured && strcmp(configured, "auto") != 0) {
        string_free(&out_compiler->path);
        string_array_free(&out_compiler->prefix_args);
        return resolve_compiler_command(configured, "the manifest `compiler` setting", is_cpp, out_compiler, out_error);
    }

    const char *env_name = is_cpp ? "CXX" : "CC";
    const char *env_value = getenv(env_name);
    if (env_value) {
        string_free(&out_compiler->path);
        string_array_free(&out_compiler->prefix_args);
        return resolve_compiler_command(env_value, env_name, is_cpp, out_compiler, out_error);
    }

    const char *candidates_cpp[] = { "g++", "clang++", "c++" };
    const char *candidates_c[] = { "gcc", "clang", "cc" };
    const char **candidates = is_cpp ? candidates_cpp : candidates_c;
    for (size_t i = 0; i < 3; i++) {
        String path = string_create(NULL);
        if (fs_which(candidates[i], &path)) {
            string_free(&out_compiler->path);
            out_compiler->path = path;
            out_compiler->is_cpp = is_cpp;
            return true;
        }
        string_free(&path);
    }

    string_append_fmt(out_error, "no suitable %s compiler found on PATH (tried %s, %s, %s; or set %s)",
                      is_cpp ? "C++" : "C", candidates[0], candidates[1], candidates[2], env_name);
    return false;
}

static void apply_common_flags(Array *args, const Compiler *compiler, const Manifest *manifest, const char *project_dir, bool release, const Array *extra_include_dirs, const Array *extra_flags) {
    const char *target_type = manifest->package.target_type.data;
    if (strcmp(target_type, "dylib") == 0 || strcmp(target_type, "sharedlib") == 0 ||
        strcmp(target_type, "dll") == 0 || strcmp(target_type, "cdylib") == 0) {
        string_array_push(args, "-fPIC");
    }

    const char *edition = manifest->package.edition.data;
    if (edition && strlen(edition) > 0) {
        String std_flag = string_create(NULL);
        string_append_fmt(&std_flag, "-std=%s", edition);
        string_array_push(args, std_flag.data);
        string_free(&std_flag);
    }

    if (manifest->build.generate_file.len > 0) {
        String generated_dir = string_create(NULL);
        fs_path_join(project_dir, manifest->build.target_dir.data, &generated_dir);
        String profile_dir = string_create(NULL);
        fs_path_join(generated_dir.data, release ? "release" : "debug", &profile_dir);
        String include_dir = string_create(NULL);
        fs_path_join(profile_dir.data, "generated", &include_dir);
        String inc_flag = string_create(NULL);
        string_append_fmt(&inc_flag, "-I%s", include_dir.data);
        string_array_push(args, inc_flag.data);
        string_free(&generated_dir);
        string_free(&profile_dir);
        string_free(&include_dir);
        string_free(&inc_flag);
    }

    for (size_t i = 0; i < manifest->build.include_dirs.len; i++) {
        const char *inc = (const char *)array_get(&manifest->build.include_dirs, i);
        String full_inc = string_create(NULL);
        if (!fs_path_is_absolute(inc)) {
            fs_path_join(project_dir, inc, &full_inc);
        } else {
            string_append_str(&full_inc, inc);
        }
        String inc_flag = string_create(NULL);
        string_append_fmt(&inc_flag, "-I%s", full_inc.data);
        string_array_push(args, inc_flag.data);
        string_free(&full_inc);
        string_free(&inc_flag);
    }

    if (extra_include_dirs) {
        for (size_t i = 0; i < extra_include_dirs->len; i++) {
            String inc_flag = string_create(NULL);
            string_append_fmt(&inc_flag, "-I%s", (const char *)array_get(extra_include_dirs, i));
            string_array_push(args, inc_flag.data);
            string_free(&inc_flag);
        }
    }

    for (size_t i = 0; i < manifest->build.flags.len; i++) {
        string_array_push(args, (const char *)array_get(&manifest->build.flags, i));
    }

    for (size_t i = 0; i < manifest->build.defines.len; i++) {
        String flag = string_create(NULL);
        string_append_fmt(&flag, "-D%s", (const char *)array_get(&manifest->build.defines, i));
        string_array_push(args, flag.data);
        string_free(&flag);
    }
    for (size_t i = 0; i < manifest->build.public_defines.len; i++) {
        String flag = string_create(NULL);
        string_append_fmt(&flag, "-D%s", (const char *)array_get(&manifest->build.public_defines, i));
        string_array_push(args, flag.data);
        string_free(&flag);
    }

    if (extra_flags) {
        for (size_t i = 0; i < extra_flags->len; i++) {
            string_array_push(args, (const char *)array_get(extra_flags, i));
        }
    }

    if (compiler->is_cpp) {
        for (size_t i = 0; i < manifest->build.cxxflags.len; i++) {
            string_array_push(args, (const char *)array_get(&manifest->build.cxxflags, i));
        }
    } else {
        for (size_t i = 0; i < manifest->build.cflags.len; i++) {
            string_array_push(args, (const char *)array_get(&manifest->build.cflags, i));
        }
    }

    const ProfileConfig *profile = release ? &manifest->profile_release : &manifest->profile_debug;
    String opt_flag = string_create(NULL);
    string_append_fmt(&opt_flag, "-O%d", profile->opt_level);
    string_array_push(args, opt_flag.data);
    string_free(&opt_flag);

    for (size_t i = 0; i < profile->flags.len; i++) {
        string_array_push(args, (const char *)array_get(&profile->flags, i));
    }
}

void compiler_print_command(const Compiler *compiler, const Array *args) {
    String formatted = process_format_cmd(compiler->path.data, args);
    print_status("Running", COLOR_BOLD_CYAN, "%s", formatted.data);
    string_free(&formatted);
}

static Array args_with_prefix(const Compiler *compiler) {
    Array args = string_array_create();
    for (size_t i = 0; i < compiler->prefix_args.len; i++) {
        string_array_push(&args, (const char *)array_get(&compiler->prefix_args, i));
    }
    return args;
}

Array compiler_compile_args(const Compiler *compiler, const Manifest *manifest, const char *project_dir, const char *src, const char *out_obj, const char *depfile, bool release, const Array *extra_include_dirs, const Array *extra_flags) {
    Array args = args_with_prefix(compiler);
    if (depfile) {
        string_array_push(&args, "-MMD");
        string_array_push(&args, "-MP");
        string_array_push(&args, "-MF");
        string_array_push(&args, depfile);
    }
    string_array_push(&args, "-c");
    string_array_push(&args, src);
    string_array_push(&args, "-o");
    string_array_push(&args, out_obj);

    apply_common_flags(&args, compiler, manifest, project_dir, release, extra_include_dirs, extra_flags);
    return args;
}

ProcessResult compiler_compile_object(const Compiler *compiler, const Manifest *manifest, const char *project_dir, const char *src, const char *out_obj, const char *depfile, bool release, bool verbose, const Array *extra_include_dirs, const Array *extra_flags) {
    Array args = compiler_compile_args(compiler, manifest, project_dir, src, out_obj, depfile, release, extra_include_dirs, extra_flags);
    if (verbose) compiler_print_command(compiler, &args);
    ProcessResult res = process_run(compiler->path.data, &args);
    string_array_free(&args);
    return res;
}

Array compiler_check_args(const Compiler *compiler, const Manifest *manifest, const char *project_dir, const char *src, bool release, const Array *extra_include_dirs, const Array *extra_flags) {
    Array args = args_with_prefix(compiler);
    string_array_push(&args, "-fsyntax-only");
    string_array_push(&args, src);
    apply_common_flags(&args, compiler, manifest, project_dir, release, extra_include_dirs, extra_flags);
    return args;
}

ProcessResult compiler_check_syntax(const Compiler *compiler, const Manifest *manifest, const char *project_dir, const char *src, bool release, bool verbose, const Array *extra_include_dirs, const Array *extra_flags) {
    Array args = compiler_check_args(compiler, manifest, project_dir, src, release, extra_include_dirs, extra_flags);
    if (verbose) compiler_print_command(compiler, &args);
    ProcessResult res = process_run(compiler->path.data, &args);
    string_array_free(&args);
    return res;
}

static void append_link_args(Array *args, const Manifest *manifest, const Array *extra_link_inputs, const Array *extra_link_args) {
    if (extra_link_inputs) {
        for (size_t i = 0; i < extra_link_inputs->len; i++) {
            string_array_push(args, (const char *)array_get(extra_link_inputs, i));
        }
    }

    for (size_t i = 0; i < manifest->build.ldflags.len; i++) {
        string_array_push(args, (const char *)array_get(&manifest->build.ldflags, i));
    }

    for (size_t i = 0; i < manifest->build.libs.len; i++) {
        const char *lib = (const char *)array_get(&manifest->build.libs, i);
        if (lib[0] == '-') {
            string_array_push(args, lib);
        } else {
            String lib_flag = string_create(NULL);
            string_append_fmt(&lib_flag, "-l%s", lib);
            string_array_push(args, lib_flag.data);
            string_free(&lib_flag);
        }
    }

    if (extra_link_args) {
        for (size_t i = 0; i < extra_link_args->len; i++) {
            string_array_push(args, (const char *)array_get(extra_link_args, i));
        }
    }
}

ProcessResult compiler_link_binary(const Compiler *compiler, const Manifest *manifest, const char *project_dir, const Array *objects, const char *out_bin, bool release, bool verbose, const Array *extra_link_inputs, const Array *extra_link_args) {
    (void)project_dir;
    const char *target_type = manifest->package.target_type.data;

    if (strcmp(target_type, "staticlib") == 0) {
        const char *ar_env = getenv("AR");
        String ar_path = string_create(NULL);
        if (!fs_which(ar_env && ar_env[0] != '\0' ? ar_env : "ar", &ar_path)) {
            string_append_str(&ar_path, ar_env && ar_env[0] != '\0' ? ar_env : "ar");
        }
        Array args = string_array_create();
        string_array_push(&args, "rcs");
        string_array_push(&args, out_bin);
        for (size_t i = 0; i < objects->len; i++) {
            string_array_push(&args, (const char *)array_get(objects, i));
        }

        if (verbose) {
            String formatted = process_format_cmd(ar_path.data, &args);
            print_status("Running", COLOR_BOLD_CYAN, "%s", formatted.data);
            string_free(&formatted);
        }

        ProcessResult res = process_run(ar_path.data, &args);
        string_array_free(&args);
        string_free(&ar_path);
        return res;
    }

    Array args = args_with_prefix(compiler);
    bool is_dylib = strcmp(target_type, "dylib") == 0 || strcmp(target_type, "sharedlib") == 0 ||
                    strcmp(target_type, "dll") == 0 || strcmp(target_type, "cdylib") == 0;
    if (is_dylib) {
        string_array_push(&args, "-shared");
        String out_base = string_create(NULL);
        fs_path_basename(out_bin, &out_base);
#if defined(_WIN32)
        /* Import library next to the DLL: lib<name>.dll.a, the
         * MinGW convention consumers link against. */
        String implib = string_create(NULL);
        string_append_fmt(&implib, "-Wl,--out-implib,%.*s/lib%s.dll.a",
                          (int)(strlen(out_bin) - out_base.len), out_bin, manifest->package.name.data);
        string_array_push(&args, implib.data);
        string_free(&implib);
#elif defined(__APPLE__)
        String install_name = string_create(NULL);
        string_append_fmt(&install_name, "-Wl,-install_name,@rpath/%s", out_base.data);
        string_array_push(&args, install_name.data);
        string_free(&install_name);
#else
        String soname = string_create(NULL);
        string_append_fmt(&soname, "-Wl,-soname,%s", out_base.data);
        string_array_push(&args, soname.data);
        string_free(&soname);
#endif
        string_free(&out_base);
    }

    string_array_push(&args, "-o");
    string_array_push(&args, out_bin);

    for (size_t i = 0; i < objects->len; i++) {
        string_array_push(&args, (const char *)array_get(objects, i));
    }

    append_link_args(&args, manifest, extra_link_inputs, extra_link_args);

    const ProfileConfig *profile = release ? &manifest->profile_release : &manifest->profile_debug;
    for (size_t i = 0; i < profile->flags.len; i++) {
        string_array_push(&args, (const char *)array_get(&profile->flags, i));
    }

    if (verbose) {
        String formatted = process_format_cmd(compiler->path.data, &args);
        print_status("Running", COLOR_BOLD_CYAN, "%s", formatted.data);
        string_free(&formatted);
    }

    ProcessResult res = process_run(compiler->path.data, &args);
    string_array_free(&args);
    return res;
}

ProcessResult compiler_link_executable(const Compiler *compiler, const Manifest *manifest, const char *project_dir, const Array *objects, const char *out_bin, bool release, bool verbose, const Array *extra_link_inputs, const Array *extra_link_args) {
    (void)project_dir;
    Array args = args_with_prefix(compiler);
    string_array_push(&args, "-o");
    string_array_push(&args, out_bin);

    for (size_t i = 0; i < objects->len; i++) {
        string_array_push(&args, (const char *)array_get(objects, i));
    }

    append_link_args(&args, manifest, extra_link_inputs, extra_link_args);

    const ProfileConfig *profile = release ? &manifest->profile_release : &manifest->profile_debug;
    for (size_t i = 0; i < profile->flags.len; i++) {
        string_array_push(&args, (const char *)array_get(&profile->flags, i));
    }

    if (verbose) {
        String formatted = process_format_cmd(compiler->path.data, &args);
        print_status("Running", COLOR_BOLD_CYAN, "%s", formatted.data);
        string_free(&formatted);
    }

    ProcessResult res = process_run(compiler->path.data, &args);
    string_array_free(&args);
    return res;
}
