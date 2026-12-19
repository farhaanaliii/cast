#include "commands.h"
#include "commands_internal.h"
#include "manifest.h"
#include "builder.h"
#include "sources.h"
#include "dependencies.h"
#include "registry.h"
#include "compiler.h"
#include "fs.h"
#include "colors.h"
#include "process.h"
#include "array.h"
#include "str.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

bool cmd_test(bool release, bool verbose, size_t jobs, bool offline) {
    String cwd = string_create(NULL);
    fs_get_cwd(&cwd);

    Manifest manifest;
    String manifest_path = string_create(NULL);
    if (!cast_cmd_load_manifest(cwd.data, &manifest, &manifest_path)) {
        string_free(&cwd);
        string_free(&manifest_path);
        return false;
    }

    String tests_dir = string_create(NULL);
    fs_path_join(cwd.data, "tests", &tests_dir);

    if (!fs_exists(tests_dir.data)) {
        print_status("Warning", COLOR_BOLD_YELLOW, "no tests found in `tests/`");
        manifest_free(&manifest);
        string_free(&cwd);
        string_free(&manifest_path);
        string_free(&tests_dir);
        return true;
    }

    BuildResult build_res;
    ResolvedDependencies resolved;
    String err = string_create(NULL);
    if (!cast_cmd_build_project(&manifest, cwd.data, release, verbose, jobs, offline, &build_res, &resolved)) {
        dependencies_free(&resolved);
        manifest_free(&manifest);
        string_free(&cwd);
        string_free(&manifest_path);
        string_free(&tests_dir);
        string_free(&err);
        return false;
    }

    const char *test_exts[] = { "cpp", "cxx", "cc", "c" };
    Array test_sources = fs_walk_dir(tests_dir.data, test_exts, 4);

    if (test_sources.len == 0) {
        print_status("Warning", COLOR_BOLD_YELLOW, "no test files found under `tests/`");
        string_array_free(&test_sources);
        string_free(&build_res.target_path);
        dependencies_free(&resolved);
        manifest_free(&manifest);
        string_free(&cwd);
        string_free(&manifest_path);
        string_free(&tests_dir);
        string_free(&err);
        return true;
    }

    const char *mode_str = release ? "release" : "debug";
    String target_dir = string_create(NULL);
    fs_path_join(cwd.data, manifest.build.target_dir.data, &target_dir);

    String test_bin_dir = string_create(NULL);
    String mode_path = string_create(NULL);
    fs_path_join(target_dir.data, mode_str, &mode_path);
    fs_path_join(mode_path.data, "tests", &test_bin_dir);
    string_free(&mode_path);
    string_free(&target_dir);

    fs_mkdir_p(test_bin_dir.data);

    Compiler compiler;
    if (!compiler_discover(&manifest, &compiler, &err)) {
        fprintf(stderr, "error: %s\n", err.data);
        string_array_free(&test_sources);
        string_free(&build_res.target_path);
        dependencies_free(&resolved);
        manifest_free(&manifest);
        string_free(&cwd);
        string_free(&manifest_path);
        string_free(&tests_dir);
        string_free(&test_bin_dir);
        string_free(&err);
        return false;
    }

    size_t passed = 0;
    size_t failed = 0;

    typedef struct {
        String name;
        String bin;
        String obj;
        bool compiled;
    } TestTarget;
    TestTarget *targets = calloc(test_sources.len, sizeof(TestTarget));
    ProcessJob *compile_jobs = calloc(test_sources.len, sizeof(ProcessJob));

    for (size_t i = 0; i < test_sources.len; i++) {
        const char *test_src = (const char *)array_get(&test_sources, i);

        targets[i].name = string_create(NULL);
        fs_path_file_stem(test_src, &targets[i].name);

        String bin_name = string_clone(&targets[i].name);
#ifdef _WIN32
        string_append_str(&bin_name, ".exe");
#endif
        targets[i].bin = string_create(NULL);
        fs_path_join(test_bin_dir.data, bin_name.data, &targets[i].bin);
        string_free(&bin_name);

        String obj_name = string_create(NULL);
        string_append_fmt(&obj_name, "%s.o", targets[i].name.data);
        targets[i].obj = string_create(NULL);
        fs_path_join(test_bin_dir.data, obj_name.data, &targets[i].obj);
        string_free(&obj_name);

        print_status("Compiling", COLOR_BOLD_GREEN, "test `%s`", targets[i].name.data);
        Array args = compiler_compile_args(&compiler, &manifest, cwd.data, test_src, targets[i].obj.data, NULL, release, &resolved.include_dirs, &resolved.compile_flags);
        if (verbose) compiler_print_command(&compiler, &args);
        compile_jobs[i] = process_job_create(compiler.path.data, &args);
        string_array_free(&args);
    }

    process_run_jobs(compile_jobs, test_sources.len, jobs > 0 ? jobs : process_default_jobs());

    for (size_t i = 0; i < test_sources.len; i++) {
        if (!compile_jobs[i].finished || compile_jobs[i].result.exit_code != 0) {
            if (compile_jobs[i].result.stderr_buf.len > 0) {
                fprintf(stderr, "%s\n", compile_jobs[i].result.stderr_buf.data);
            }
            fprintf(stderr, "error: failed to compile test `%s`\n", targets[i].name.data);
            targets[i].compiled = false;
            failed++;
        } else {
            targets[i].compiled = true;
        }
        process_job_free(&compile_jobs[i]);
    }
    free(compile_jobs);

    for (size_t i = 0; i < test_sources.len; i++) {
        if (!targets[i].compiled) continue;

        Array link_objects = string_array_create();
        string_array_push(&link_objects, targets[i].obj.data);
        if (!string_equals(&manifest.package.target_type, "bin")) {
            string_array_push(&link_objects, build_res.target_path.data);
        }

        ProcessResult link_res = compiler_link_executable(&compiler, &manifest, cwd.data, &link_objects, targets[i].bin.data, release, verbose, &resolved.link_artifacts, &resolved.link_args);
        string_array_free(&link_objects);

        if (link_res.exit_code != 0) {
            if (link_res.stderr_buf.len > 0) {
                fprintf(stderr, "%s\n", link_res.stderr_buf.data);
            }
            fprintf(stderr, "error: failed to link test `%s`\n", targets[i].name.data);
            process_result_free(&link_res);
            failed++;
            continue;
        }
        process_result_free(&link_res);

        print_status("Running", COLOR_BOLD_GREEN, "%s", targets[i].name.data);

        String rel_bin = string_create(NULL);
        fs_path_relative_to_cwd(targets[i].bin.data, &rel_bin);
        int exit_code = process_spawn_interactive(rel_bin.data, NULL);
        string_free(&rel_bin);
        bool use_color = colors_use_color();
        if (exit_code == 0) {
            if (use_color) {
                printf("test %s ... %sok%s\n", targets[i].name.data, COLOR_BOLD_GREEN, COLOR_RESET);
            } else {
                printf("test %s ... ok\n", targets[i].name.data);
            }
            passed++;
        } else {
            if (use_color) {
                printf("test %s ... %sFAILED%s\n", targets[i].name.data, COLOR_BOLD_RED, COLOR_RESET);
            } else {
                printf("test %s ... FAILED\n", targets[i].name.data);
            }
            failed++;
        }
    }

    for (size_t i = 0; i < test_sources.len; i++) {
        string_free(&targets[i].name);
        string_free(&targets[i].bin);
        string_free(&targets[i].obj);
    }
    free(targets);

    printf("\n");
    bool use_color = colors_use_color();
    if (failed == 0) {
        if (use_color) {
            printf("test result: %sok%s. %zu passed; %zu failed\n", COLOR_BOLD_GREEN, COLOR_RESET, passed, failed);
        } else {
            printf("test result: ok. %zu passed; %zu failed\n", passed, failed);
        }
    } else {
        if (use_color) {
            printf("test result: %sFAILED%s. %zu passed; %zu failed\n", COLOR_BOLD_RED, COLOR_RESET, passed, failed);
        } else {
            printf("test result: FAILED. %zu passed; %zu failed\n", passed, failed);
        }
    }

    compiler_free(&compiler);
    string_array_free(&test_sources);
    string_free(&build_res.target_path);
    dependencies_free(&resolved);
    manifest_free(&manifest);
    string_free(&cwd);
    string_free(&manifest_path);
    string_free(&tests_dir);
    string_free(&test_bin_dir);
    string_free(&err);

    return (failed == 0);
}
