#include "compiler.h"
#include "compiler_internal.h"
#include "manifest_internal.h"
#include "colors.h"
#include "fs.h"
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
        string_array_push_lib(args, (const char *)array_get(&manifest->build.libs, i));
    }

    if (extra_link_args) {
        for (size_t i = 0; i < extra_link_args->len; i++) {
            cast_compiler_push_maybe_relative_flag(args, (const char *)array_get(extra_link_args, i), out_bin);
        }
    }
}

static ProcessResult finish_link(Array *args, const Compiler *compiler, const Manifest *manifest,
                                 const char *out_bin, bool release, bool verbose,
                                 const Array *extra_link_inputs, const Array *extra_link_args) {
    append_link_args(args, manifest, out_bin, extra_link_inputs, extra_link_args);

    const ProfileConfig *profile = release ? &manifest->profile_release : &manifest->profile_debug;
    for (size_t i = 0; i < profile->flags.len; i++) {
        string_array_push(args, (const char *)array_get(&profile->flags, i));
    }
    for (size_t i = 0; i < profile->ldflags.len; i++) {
        cast_compiler_push_maybe_relative_flag(args, (const char *)array_get(&profile->ldflags, i), out_bin);
    }

    if (verbose) process_print_command(compiler->path.data, args);

    ProcessResult res = process_run(compiler->path.data, args);
    string_array_free(args);
    return res;
}

ProcessResult compiler_link_binary(const Compiler *compiler, const Manifest *manifest, const Array *objects, const char *out_bin, bool release, bool verbose, const Array *extra_link_inputs, const Array *extra_link_args) {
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

        if (verbose) process_print_command(ar_path.data, &args);

        ProcessResult res = process_run(ar_path.data, &args);
        string_array_free(&args);
        string_free(&ar_path);
        return res;
    }

    Array args = cast_compiler_args_with_prefix(compiler);
    bool is_dylib = cast_is_dylib_target(target_type);
    if (is_dylib) {
        string_array_push(&args, "-shared");
        String out_base = fs_path_basename(out_bin);
#if defined(_WIN32)
        /* Import library next to the DLL: lib<name>.dll.a, the
         * MinGW convention consumers link against. */
        String implib_path = string_create_fmt("%.*slib%s.dll.a",
                                               (int)(strlen(out_bin) - out_base.len), out_bin, manifest->package.name.data);
        cast_compiler_push_prefixed_path_arg(&args, "-Wl,--out-implib,", implib_path.data);
        string_free(&implib_path);
#elif defined(__APPLE__)
        string_array_push_fmt(&args, "-Wl,-install_name,@rpath/%s", out_base.data);
#else
        string_array_push_fmt(&args, "-Wl,-soname,%s", out_base.data);
#endif
        string_free(&out_base);
    }

    string_array_push(&args, "-o");
    cast_compiler_push_path_arg(&args, out_bin);

    push_objects(&args, objects);

    return finish_link(&args, compiler, manifest, out_bin, release, verbose, extra_link_inputs, extra_link_args);
}

ProcessResult compiler_link_executable(const Compiler *compiler, const Manifest *manifest, const Array *objects, const char *out_bin, bool release, bool verbose, const Array *extra_link_inputs, const Array *extra_link_args) {
    Array args = cast_compiler_args_with_prefix(compiler);
    string_array_push(&args, "-o");
    cast_compiler_push_path_arg(&args, out_bin);

    push_objects(&args, objects);

    return finish_link(&args, compiler, manifest, out_bin, release, verbose, extra_link_inputs, extra_link_args);
}

/* Known Windows API symbols and the import library that provides
 * them. The package that calls the API declares the library in
 * [platforms.windows] libs, in its native manifest or recipe, and
 * it propagates to the consumer link. Hint only, never auto-link. */
void compiler_print_link_hint(const String *linker_stderr) {
    static const struct {
        const char *symbol;
        const char *lib;
    } known[] = {
        { "GetFileVersionInfo", "version" },
        { "VerQueryValue", "version" },
        { "VerLanguageName", "version" },
        { "WSAStartup", "ws2_32" },
        { "WSACleanup", "ws2_32" },
        { "InternetOpen", "wininet" },
        { "WinHttpOpen", "winhttp" },
        { "BCrypt", "bcrypt" },
        { "Cert", "crypt32" },
        { "CoInitialize", "ole32" },
        { "SysAllocString", "oleaut32" },
        { "UuidCreate", "rpcrt4" },
        { "InitCommonControls", "comctl32" },
        { "GetOpenFileName", "comdlg32" },
        { "GetSaveFileName", "comdlg32" },
        { "CreateCompatibleDC", "gdi32" },
        { "timeGetTime", "winmm" },
        { "PlaySound", "winmm" },
        { "GetAdaptersAddresses", "iphlpapi" },
        { "SetupDi", "setupapi" },
        { "Dwm", "dwmapi" },
        { "GetDpiForMonitor", "shcore" },
        { "PathFileExists", "shlwapi" },
        { "GetModuleFileNameEx", "psapi" },
        { "MiniDumpWriteDump", "dbghelp" },
    };
    if (!strstr(linker_stderr->data, "undefined reference") && !strstr(linker_stderr->data, "undefined symbol")) return;
    String libs = string_create(NULL);
    for (size_t i = 0; i < sizeof(known) / sizeof(known[0]); i++) {
        if (!strstr(linker_stderr->data, known[i].symbol)) continue;
        String needle = string_create_fmt("\"%s\"", known[i].lib);
        if (!strstr(libs.data, needle.data)) {
            if (libs.len > 0) string_append_str(&libs, ", ");
            string_append_fmt(&libs, "\"%s\"", known[i].lib);
        }
        string_free(&needle);
    }
    if (libs.len > 0) {
        print_help_hint("undefined Windows API symbols: the package using them should declare libs = [%s] under [platforms.windows]", libs.data);
    }
    string_free(&libs);
}
