#include "builder.h"
#include "fs.h"
#include "colors.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

bool builder_init(Builder *b, const Manifest *manifest, const char *project_dir, bool release, bool verbose, String *out_error) {
    b->manifest = manifest;
    b->project_dir = project_dir;
    b->release = release;
    b->verbose = verbose;

    if (!compiler_discover(manifest, &b->compiler, out_error)) {
        return false;
    }
    return true;
}

void builder_free(Builder *b) {
    compiler_free(&b->compiler);
}

static String get_output_name(const Manifest *manifest) {
    const char *name = manifest->package.name.data;
    const char *target_type = manifest->package.target_type.data;
    String out = string_create(NULL);

    if (strcmp(target_type, "staticlib") == 0) {
#if defined(_WIN32)
        string_append_fmt(&out, "%s.lib", name);
#else
        string_append_fmt(&out, "lib%s.a", name);
#endif
    } else if (strcmp(target_type, "dylib") == 0 || strcmp(target_type, "sharedlib") == 0 || strcmp(target_type, "cdylib") == 0 || strcmp(target_type, "dll") == 0) {
#if defined(_WIN32)
        string_append_fmt(&out, "%s.dll", name);
#elif defined(__APPLE__)
        string_append_fmt(&out, "lib%s.dylib", name);
#else
        string_append_fmt(&out, "lib%s.so", name);
#endif
    } else {
#if defined(_WIN32)
        string_append_fmt(&out, "%s.exe", name);
#else
        string_append_str(&out, name);
#endif
    }

    return out;
}

static bool is_recompile_needed(const Builder *b, const char *src, const char *obj) {
    if (!fs_exists(obj)) return true;

    time_t src_mtime, obj_mtime;
    if (!fs_get_mtime(src, &src_mtime) || !fs_get_mtime(obj, &obj_mtime)) {
        return true;
    }

    if (src_mtime > obj_mtime) return true;

    for (size_t i = 0; i < b->manifest->build.include_dirs.len; i++) {
        const char *inc_dir_str = (const char *)array_get(&b->manifest->build.include_dirs, i);
        String inc_dir = string_create(NULL);
        fs_path_join(b->project_dir, inc_dir_str, &inc_dir);

        if (fs_exists(inc_dir.data)) {
            const char *hdr_exts[] = { "h", "hpp", "hxx" };
            Array headers = fs_walk_dir(inc_dir.data, hdr_exts, 3);
            for (size_t j = 0; j < headers.len; j++) {
                const char *hdr = (const char *)array_get(&headers, j);
                time_t hdr_mtime;
                if (fs_get_mtime(hdr, &hdr_mtime)) {
                    if (hdr_mtime > obj_mtime) {
                        string_array_free(&headers);
                        string_free(&inc_dir);
                        return true;
                    }
                }
            }
            string_array_free(&headers);
        }

        string_free(&inc_dir);
    }

    return false;
}

bool builder_build(const Builder *b, BuildResult *out_res, String *out_error) {
    clock_t start_clk = clock();
    const char *mode_str = b->release ? "release" : "debug";
    const char *profile_info = b->release ? "release [optimized]" : "dev [unoptimized + debuginfo]";

    print_status("Compiling", COLOR_BOLD_GREEN, "%s v%s (%s)",
                 b->manifest->package.name.data,
                 b->manifest->package.version.data,
                 b->project_dir);

    String src_dir = string_create(NULL);
    fs_path_join(b->project_dir, b->manifest->build.src_dir.data, &src_dir);

    if (!fs_exists(src_dir.data)) {
        string_append_fmt(out_error, "source directory `%s` does not exist", src_dir.data);
        string_free(&src_dir);
        return false;
    }

    const char *src_exts[] = { "cpp", "cxx", "cc", "c", "c++" };
    Array sources = fs_walk_dir(src_dir.data, src_exts, 5);

    if (sources.len == 0) {
        string_append_fmt(out_error, "no C/C++ source files found in `%s`", src_dir.data);
        string_free(&src_dir);
        string_array_free(&sources);
        return false;
    }

    const char *target = b->manifest->build.target_dir.data;
    if (!target || *target == '\0' || strcmp(target, ".") == 0 ||
        strcmp(target, "/") == 0 || strstr(target, "..") != NULL ||
        target[0] == '/' || target[0] == '\\') {
        string_append_fmt(out_error, "invalid or unsafe target directory `%s`", target ? target : "");
        string_free(&src_dir);
        string_array_free(&sources);
        return false;
    }

    String target_dir = string_create(NULL);
    fs_path_join(b->project_dir, target, &target_dir);

    String out_dir = string_create(NULL);
    fs_path_join(target_dir.data, mode_str, &out_dir);

    String deps_dir = string_create(NULL);
    fs_path_join(out_dir.data, "deps", &deps_dir);

    if (!fs_mkdir_p(deps_dir.data)) {
        string_append_fmt(out_error, "failed to create build dir `%s`", deps_dir.data);
        string_free(&src_dir);
        string_free(&target_dir);
        string_free(&out_dir);
        string_free(&deps_dir);
        string_array_free(&sources);
        return false;
    }

    Array objects = string_array_create();
    size_t compiled_count = 0;

    for (size_t i = 0; i < sources.len; i++) {
        const char *src_path = (const char *)array_get(&sources, i);

        const char *rel = src_path;
        if (strncmp(src_path, src_dir.data, src_dir.len) == 0) {
            rel = src_path + src_dir.len;
            if (*rel == '/' || *rel == '\\') rel++;
        }

        String obj_name = string_create(rel);
        string_replace_char(&obj_name, '/', '_');
        string_replace_char(&obj_name, '\\', '_');
        string_append_str(&obj_name, ".o");

        String obj_path = string_create(NULL);
        fs_path_join(deps_dir.data, obj_name.data, &obj_path);
        string_free(&obj_name);

        if (is_recompile_needed(b, src_path, obj_path.data)) {
            ProcessResult res = compiler_compile_object(&b->compiler, b->manifest, b->project_dir, src_path, obj_path.data, b->release, b->verbose);
            if (res.exit_code != 0) {
                if (res.stderr_buf.len > 0) {
                    fprintf(stderr, "%s\n", res.stderr_buf.data);
                }
                string_append_fmt(out_error, "could not compile `%s`", src_path);
                process_result_free(&res);
                string_free(&obj_path);
                string_array_free(&objects);
                string_array_free(&sources);
                string_free(&src_dir);
                string_free(&target_dir);
                string_free(&out_dir);
                string_free(&deps_dir);
                return false;
            }
            process_result_free(&res);
            compiled_count++;
        }

        string_array_push(&objects, obj_path.data);
        string_free(&obj_path);
    }

    String bin_name = get_output_name(b->manifest);
    String bin_path = string_create(NULL);
    fs_path_join(out_dir.data, bin_name.data, &bin_path);
    string_free(&bin_name);

    bool bin_relink = (compiled_count > 0 || !fs_exists(bin_path.data));
    if (bin_relink) {
        ProcessResult res = compiler_link_binary(&b->compiler, b->manifest, b->project_dir, &objects, bin_path.data, b->release, b->verbose);
        if (res.exit_code != 0) {
            if (res.stderr_buf.len > 0) {
                fprintf(stderr, "%s\n", res.stderr_buf.data);
            }
            string_append_fmt(out_error, "linking target `%s` failed", bin_path.data);
            process_result_free(&res);
            string_free(&bin_path);
            string_array_free(&objects);
            string_array_free(&sources);
            string_free(&src_dir);
            string_free(&target_dir);
            string_free(&out_dir);
            string_free(&deps_dir);
            return false;
        }
        process_result_free(&res);
    }

    double elapsed = (double)(clock() - start_clk) / CLOCKS_PER_SEC;
    print_status("Finished", COLOR_BOLD_GREEN, "%s target(s) in %.2fs", profile_info, elapsed);

    out_res->target_path = bin_path;
    out_res->compiled_count = compiled_count;
    out_res->total_count = sources.len;

    string_array_free(&objects);
    string_array_free(&sources);
    string_free(&src_dir);
    string_free(&target_dir);
    string_free(&out_dir);
    string_free(&deps_dir);

    return true;
}

bool builder_check(const Builder *b, String *out_error) {
    clock_t start_clk = clock();

    print_status("Checking", COLOR_BOLD_GREEN, "%s v%s (%s)",
                 b->manifest->package.name.data,
                 b->manifest->package.version.data,
                 b->project_dir);

    String src_dir = string_create(NULL);
    fs_path_join(b->project_dir, b->manifest->build.src_dir.data, &src_dir);

    const char *src_exts[] = { "cpp", "cxx", "cc", "c", "c++" };
    Array sources = fs_walk_dir(src_dir.data, src_exts, 5);

    for (size_t i = 0; i < sources.len; i++) {
        const char *src = (const char *)array_get(&sources, i);
        ProcessResult res = compiler_check_syntax(&b->compiler, b->manifest, b->project_dir, src, b->release, b->verbose);
        if (res.exit_code != 0) {
            if (res.stderr_buf.len > 0) {
                fprintf(stderr, "%s\n", res.stderr_buf.data);
            }
            string_append_fmt(out_error, "checking `%s` failed", src);
            process_result_free(&res);
            string_array_free(&sources);
            string_free(&src_dir);
            return false;
        }
        process_result_free(&res);
    }

    double elapsed = (double)(clock() - start_clk) / CLOCKS_PER_SEC;
    print_status("Finished", COLOR_BOLD_GREEN, "target(s) checked in %.2fs", elapsed);

    string_array_free(&sources);
    string_free(&src_dir);
    return true;
}
