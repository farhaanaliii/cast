#include "compiler.h"
#include "fs.h"
#include "colors.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

void compiler_free(Compiler *compiler) {
    string_free(&compiler->path);
}

bool compiler_discover(const Manifest *manifest, Compiler *out_compiler, String *out_error) {
    String lang_lower = string_clone(&manifest->package.lang);
    for (size_t i = 0; i < lang_lower.len; i++) {
        lang_lower.data[i] = (char)tolower((unsigned char)lang_lower.data[i]);
    }

    bool is_cpp = !string_equals(&lang_lower, "c");
    string_free(&lang_lower);

    const char *configured = manifest->build.compiler.data;

    if (configured && strcmp(configured, "auto") != 0) {
        String path = string_create(NULL);
        if (fs_which(configured, &path)) {
            out_compiler->path = path;
            out_compiler->is_cpp = is_cpp;
            return true;
        }
        string_free(&path);
        string_append_fmt(out_error, "configured compiler `%s` was not found on PATH", configured);
        return false;
    }

    const char *candidates_cpp[] = { "g++", "clang++", "c++" };
    const char *candidates_c[] = { "gcc", "clang", "cc" };
    const char **candidates = is_cpp ? candidates_cpp : candidates_c;
    size_t num_candidates = 3;

    for (size_t i = 0; i < num_candidates; i++) {
        String path = string_create(NULL);
        if (fs_which(candidates[i], &path)) {
            out_compiler->path = path;
            out_compiler->is_cpp = is_cpp;
            return true;
        }
        string_free(&path);
    }

    string_append_str(out_error, "no suitable C/C++ compiler found on PATH (tried g++, clang++, gcc, clang)");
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

Array compiler_compile_args(const Compiler *compiler, const Manifest *manifest, const char *project_dir, const char *src, const char *out_obj, const char *depfile, bool release, const Array *extra_include_dirs, const Array *extra_flags) {
    Array args = string_array_create();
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
    Array args = string_array_create();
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
        String ar_path = string_create(NULL);
        if (!fs_which("ar", &ar_path)) {
            string_append_str(&ar_path, "ar");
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

    Array args = string_array_create();
    if (strcmp(target_type, "dylib") == 0 || strcmp(target_type, "sharedlib") == 0 ||
        strcmp(target_type, "dll") == 0 || strcmp(target_type, "cdylib") == 0) {
        string_array_push(&args, "-shared");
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
    Array args = string_array_create();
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
