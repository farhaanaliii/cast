#include "commands.h"
#include "commands_internal.h"
#include "manifest.h"
#include "builder.h"
#include "dependencies.h"
#include "compiler.h"
#include "fs.h"
#include "colors.h"
#include "process.h"
#include "depfile.h"
#include "sha256.h"
#include "array.h"
#include "str.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

/* Content hash, not mtime: Windows timestamp granularity can hide a
 * same-size edit made right after the previous compile. */
static void append_content_hash(String *stamp, const char *path) {
    String hex = string_create(NULL);
    if (cast_sha256_file_hex(path, &hex)) {
        string_append_fmt(stamp, "\n%s:%s", path, hex.data);
    } else {
        string_append_fmt(stamp, "\n%s:unreadable", path);
    }
    string_free(&hex);
}

bool cmd_test(bool release, bool verbose, size_t jobs, bool offline) {
    String cwd;
    Manifest manifest;
    String manifest_path;
    if (!cast_cmd_load_cwd_manifest(&cwd, &manifest, &manifest_path)) return false;

    String tests_dir = fs_path_join(cwd.data, "tests");

    if (!fs_exists(tests_dir.data)) {
        print_warning("no tests found in `tests/`");
        cast_cmd_free_cwd_manifest(&cwd, &manifest, &manifest_path);
        string_free(&tests_dir);
        return true;
    }

    BuildResult build_res;
    ResolvedDependencies resolved;
    String err = string_create(NULL);
    if (!cast_cmd_build_project(&manifest, cwd.data, release, verbose, jobs, offline, false, &build_res, &resolved)) {
        cast_cmd_free_resolved_project(&resolved, &cwd, &manifest, &manifest_path);
        string_free(&tests_dir);
        string_free(&err);
        return false;
    }

    const char *test_exts[] = { "cpp", "cxx", "cc", "c" };
    Array test_sources = fs_walk_dir(tests_dir.data, test_exts, 4);

    if (test_sources.len == 0) {
        print_warning("no test files found under `tests/`");
        string_array_free(&test_sources);
        string_free(&build_res.target_path);
        cast_cmd_free_resolved_project(&resolved, &cwd, &manifest, &manifest_path);
        string_free(&tests_dir);
        string_free(&err);
        return true;
    }

    const char *mode_str = release ? "release" : "debug";
    String target_dir = fs_path_join(cwd.data, manifest.build.target_dir.data);

    String mode_path = fs_path_join(target_dir.data, mode_str);
    String test_bin_dir = fs_path_join(mode_path.data, "tests");
    string_free(&mode_path);
    string_free(&target_dir);

    fs_mkdir_p(test_bin_dir.data);

    Compiler compiler;
    if (!compiler_discover(&manifest, &compiler, &err)) {
        print_error_string(&err);
        string_array_free(&test_sources);
        string_free(&build_res.target_path);
        cast_cmd_free_resolved_project(&resolved, &cwd, &manifest, &manifest_path);
        string_free_many(&tests_dir, &test_bin_dir, &err, NULL);
        return false;
    }

    size_t passed = 0;
    size_t failed = 0;

    typedef struct {
        String name;
        String bin;
        String obj;
        String depfile;
        String args_stamp;
        String stamp_text;
        const char *src;
        bool had_depfile;
        bool compiled;
        bool needs_compile;
    } TestTarget;
    TestTarget *targets = calloc(test_sources.len, sizeof(TestTarget));
    ProcessJob *compile_jobs = calloc(test_sources.len, sizeof(ProcessJob));
    size_t *job_targets = calloc(test_sources.len, sizeof(size_t));
    size_t compile_job_count = 0;

    for (size_t i = 0; i < test_sources.len; i++) {
        const char *test_src = (const char *)array_get(&test_sources, i);

        targets[i].name = string_create(NULL);
        string_replace(&targets[i].name, fs_path_file_stem(test_src));

        String bin_name = string_clone(&targets[i].name);
#ifdef _WIN32
        string_append_str(&bin_name, ".exe");
#endif
        targets[i].bin = string_create(NULL);
        string_replace(&targets[i].bin, fs_path_join(test_bin_dir.data, bin_name.data));
        string_free(&bin_name);

        String obj_name = string_create_fmt("%s.o", targets[i].name.data);
        targets[i].obj = string_create(NULL);
        string_replace(&targets[i].obj, fs_path_join(test_bin_dir.data, obj_name.data));
        string_free(&obj_name);
        targets[i].depfile = string_create_fmt("%s.d", targets[i].obj.data);
        targets[i].args_stamp = string_create_fmt("%s.args", targets[i].obj.data);

        Array args = compiler_compile_args(&compiler, &manifest, cwd.data, test_src, targets[i].obj.data, targets[i].depfile.data, release, &resolved.include_dirs, &resolved.compile_flags);
        /* Args stamp catches flag and dependency changes depfile
         * mtimes cannot see; depfile catches source/header edits. */
        targets[i].src = test_src;
        targets[i].had_depfile = fs_exists(targets[i].depfile.data);
        targets[i].stamp_text = string_create(compiler.path.data);
        for (size_t j = 0; j < args.len; j++) string_append_fmt(&targets[i].stamp_text, "\n%s", string_array_get(&args, j));
        append_content_hash(&targets[i].stamp_text, test_src);
        Array deps = string_array_create();
        if (cast_depfile_parse_file(targets[i].depfile.data, &deps)) {
            for (size_t j = 0; j < deps.len; j++) {
                const char *dep = string_array_get(&deps, j);
                if (strcmp(dep, test_src) != 0) append_content_hash(&targets[i].stamp_text, dep);
            }
        }
        string_array_free(&deps);
        String stored_args = string_create(NULL);
        bool stamp_same = fs_read_file(targets[i].args_stamp.data, &stored_args) && string_equals(&stored_args, targets[i].stamp_text.data);
        string_free(&stored_args);
        targets[i].needs_compile = !stamp_same || cast_builder_recompile_needed(test_src, targets[i].obj.data, targets[i].depfile.data, false);
        if (targets[i].needs_compile) {
            print_status("Compiling", COLOR_BOLD_GREEN, "test `%s`", targets[i].name.data);
            if (verbose) process_print_command(compiler.path.data, &args);
            job_targets[compile_job_count] = i;
            compile_jobs[compile_job_count++] = process_job_create(compiler.path.data, &args);
        }
        string_array_free(&args);
    }

    process_run_jobs(compile_jobs, compile_job_count, jobs > 0 ? jobs : process_default_jobs());

    for (size_t i = 0; i < test_sources.len; i++) targets[i].compiled = !targets[i].needs_compile;
    for (size_t j = 0; j < compile_job_count; j++) {
        size_t i = job_targets[j];
        if (process_job_failed(&compile_jobs[j])) {
            process_print_captured(&compile_jobs[j].result.stderr_buf);
            print_error("failed to compile test `%s`", targets[i].name.data);
            failed++;
        } else {
            targets[i].compiled = true;
            if (!targets[i].had_depfile) {
                Array deps = string_array_create();
                if (cast_depfile_parse_file(targets[i].depfile.data, &deps)) {
                    for (size_t k = 0; k < deps.len; k++) {
                        const char *dep = string_array_get(&deps, k);
                        if (strcmp(dep, targets[i].src) != 0) append_content_hash(&targets[i].stamp_text, dep);
                    }
                }
                string_array_free(&deps);
            }
            fs_write_file(targets[i].args_stamp.data, targets[i].stamp_text.data);
        }
        process_job_free(&compile_jobs[j]);
    }
    free(compile_jobs);
    free(job_targets);

    bool use_color = colors_use_color();
    const char *green = use_color ? COLOR_BOLD_GREEN : "";
    const char *red = use_color ? COLOR_BOLD_RED : "";
    const char *reset = use_color ? COLOR_RESET : "";

    for (size_t i = 0; i < test_sources.len; i++) {
        if (!targets[i].compiled) continue;

        Array link_objects = string_array_create();
        string_array_push(&link_objects, targets[i].obj.data);
        if (!string_equals(&manifest.package.target_type, "bin")) {
            string_array_push(&link_objects, build_res.target_path.data);
        }

        int64_t bin_mtime = 0, obj_mtime = 0, artifact_mtime = 0;
        bool link_fresh = !targets[i].needs_compile && fs_get_mtime_ns(targets[i].bin.data, &bin_mtime) &&
                          fs_get_mtime_ns(targets[i].obj.data, &obj_mtime) && bin_mtime >= obj_mtime &&
                          (string_equals(&manifest.package.target_type, "bin") ||
                           (fs_get_mtime_ns(build_res.target_path.data, &artifact_mtime) && bin_mtime >= artifact_mtime));
        if (link_fresh) {
            string_array_free(&link_objects);
        } else {
            ProcessResult link_res = compiler_link_executable(&compiler, &manifest, &link_objects, targets[i].bin.data, release, verbose, &resolved.link_artifacts, &resolved.link_args);
            string_array_free(&link_objects);

            if (link_res.exit_code != 0) {
                process_print_captured(&link_res.stderr_buf);
                compiler_print_link_hint(&link_res.stderr_buf);
                print_error("failed to link test `%s`", targets[i].name.data);
                process_result_free(&link_res);
                failed++;
                continue;
            }
            process_result_free(&link_res);
        }

        String rel_bin = fs_path_relative_to_cwd(targets[i].bin.data);
        print_status("Running", COLOR_BOLD_GREEN, "test `%s` (%s)", targets[i].name.data, rel_bin.data);
        int exit_code = process_spawn_interactive(rel_bin.data, NULL);
        string_free(&rel_bin);
        if (exit_code == 0) {
            printf("test %s ... %sok%s\n", targets[i].name.data, green, reset);
            passed++;
        } else {
            printf("test %s ... %sFAILED%s\n", targets[i].name.data, red, reset);
            failed++;
        }
    }

    for (size_t i = 0; i < test_sources.len; i++) {
        string_free(&targets[i].name);
        string_free(&targets[i].bin);
        string_free(&targets[i].obj);
        string_free(&targets[i].depfile);
        string_free(&targets[i].args_stamp);
        string_free(&targets[i].stamp_text);
    }
    free(targets);

    printf("\n");
    if (failed == 0) {
        printf("test result: %sok%s. %zu passed; %zu failed\n", green, reset, passed, failed);
    } else {
        printf("test result: %sFAILED%s. %zu passed; %zu failed\n", red, reset, passed, failed);
    }

    compiler_free(&compiler);
    string_array_free(&test_sources);
    string_free(&build_res.target_path);
    cast_cmd_free_resolved_project(&resolved, &cwd, &manifest, &manifest_path);
    string_free_many(&tests_dir, &test_bin_dir, &err, NULL);

    return (failed == 0);
}
