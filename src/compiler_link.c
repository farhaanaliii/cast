#include "compiler.h"
#include "compiler_internal.h"
#include "manifest_internal.h"
#include "fs.h"
#include "colors.h"
#include "process.h"
#include <stdlib.h>
#include <string.h>

static void push_objects(Array *args, const Array *objects) {
    for (size_t i = 0; i < objects->len; i++) {
        cast_compiler_push_path_arg(args, (const char *)array_get(objects, i));
    }
}

static void append_link_args(Array *args, const Manifest *manifest, const char *out_bin, const Array *extra_link_inputs, const Array *extra_link_args) {
    if (extra_link_inputs) {
        for (size_t i = 0; i < extra_link_inputs->len; i++) {
            cast_compiler_push_path_arg(args, (const char *)array_get(extra_link_inputs, i));
        }
    }

    for (size_t i = 0; i < manifest->build.ldflags.len; i++) {
        cast_compiler_push_maybe_relative_flag(args, (const char *)array_get(&manifest->build.ldflags, i), out_bin);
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
            cast_compiler_push_maybe_relative_flag(args, (const char *)array_get(extra_link_args, i), out_bin);
        }
    }
}

static ProcessResult finish_link(Array *args, const Compiler *compiler, const Manifest *manifest,
                                 const char *project_dir, const char *out_bin, bool release, bool verbose,
                                 const Array *extra_link_inputs, const Array *extra_link_args) {
    append_link_args(args, manifest, out_bin, extra_link_inputs, extra_link_args);

    const ProfileConfig *profile = release ? &manifest->profile_release : &manifest->profile_debug;
    cast_compiler_push_expanded_flags(args, &profile->flags, project_dir);
    for (size_t i = 0; i < profile->ldflags.len; i++) {
        cast_compiler_push_maybe_relative_flag(args, (const char *)array_get(&profile->ldflags, i), out_bin);
    }

    if (verbose) compiler_print_command(compiler, args);

    ProcessResult res = process_run(compiler->path.data, args);
    string_array_free(args);
    return res;
}

ProcessResult compiler_link_binary(const Compiler *compiler, const Manifest *manifest, const char *project_dir, const Array *objects, const char *out_bin, bool release, bool verbose, const Array *extra_link_inputs, const Array *extra_link_args) {
    const char *target_type = manifest->package.target_type.data;

    if (strcmp(target_type, "staticlib") == 0) {
        const char *ar_env = getenv("AR");
        String ar_path = string_create(NULL);
        if (!fs_which(ar_env && ar_env[0] != '\0' ? ar_env : "ar", &ar_path)) {
            string_append_str(&ar_path, ar_env && ar_env[0] != '\0' ? ar_env : "ar");
        }
        Array args = string_array_create();
        string_array_push(&args, "rcs");
        cast_compiler_push_path_arg(&args, out_bin);
        for (size_t i = 0; i < objects->len; i++) {
            cast_compiler_push_path_arg(&args, (const char *)array_get(objects, i));
        }

        if (verbose) {
            String formatted = process_format_cmd(ar_path.data, &args);
            print_status("Running", COLOR_BOLD_GREEN, "`%s`", formatted.data);
            string_free(&formatted);
        }

        ProcessResult res = process_run(ar_path.data, &args);
        string_array_free(&args);
        string_free(&ar_path);
        return res;
    }

    Array args = cast_compiler_args_with_prefix(compiler);
    bool is_dylib = cast_is_dylib_target(target_type);
    if (is_dylib) {
        string_array_push(&args, "-shared");
        String out_base = string_create(NULL);
        fs_path_basename(out_bin, &out_base);
#if defined(_WIN32)
        /* Import library next to the DLL: lib<name>.dll.a, the
         * MinGW convention consumers link against. */
        String implib_path = string_create(NULL);
        string_append_fmt(&implib_path, "%.*slib%s.dll.a",
                          (int)(strlen(out_bin) - out_base.len), out_bin, manifest->package.name.data);
        cast_compiler_push_prefixed_path_arg(&args, "-Wl,--out-implib,", implib_path.data);
        string_free(&implib_path);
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
    cast_compiler_push_path_arg(&args, out_bin);

    push_objects(&args, objects);

    return finish_link(&args, compiler, manifest, project_dir, out_bin, release, verbose, extra_link_inputs, extra_link_args);
}

ProcessResult compiler_link_executable(const Compiler *compiler, const Manifest *manifest, const char *project_dir, const Array *objects, const char *out_bin, bool release, bool verbose, const Array *extra_link_inputs, const Array *extra_link_args) {
    Array args = cast_compiler_args_with_prefix(compiler);
    string_array_push(&args, "-o");
    cast_compiler_push_path_arg(&args, out_bin);

    push_objects(&args, objects);

    return finish_link(&args, compiler, manifest, project_dir, out_bin, release, verbose, extra_link_inputs, extra_link_args);
}
