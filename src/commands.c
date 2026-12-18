#include "commands.h"
#include "manifest.h"
#include "builder.h"
#include "dependencies.h"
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

static bool create_project_files(const char *dir_path, const char *name, bool is_cpp, const char *target_type) {
    Manifest manifest = manifest_create_default(name, is_cpp, target_type);

    String manifest_path = string_create(NULL);
    fs_path_join(dir_path, "Cast.toml", &manifest_path);
    if (!manifest_write_to_file(&manifest, manifest_path.data)) {
        manifest_free(&manifest);
        string_free(&manifest_path);
        return false;
    }
    manifest_free(&manifest);
    string_free(&manifest_path);

    String src_dir = string_create(NULL);
    String inc_dir = string_create(NULL);
    fs_path_join(dir_path, "src", &src_dir);
    fs_path_join(dir_path, "include", &inc_dir);

    fs_mkdir_p(src_dir.data);
    fs_mkdir_p(inc_dir.data);

    String gitignore_path = string_create(NULL);
    fs_path_join(dir_path, ".gitignore", &gitignore_path);
    fs_write_file(gitignore_path.data, "target/\n*.o\n*.a\n*.so\n*.dylib\n*.dll\n*.out\n.DS_Store\n");
    string_free(&gitignore_path);

    bool is_dylib = (strcmp(target_type, "dylib") == 0 || strcmp(target_type, "sharedlib") == 0);
    bool is_lib = (is_dylib || strcmp(target_type, "staticlib") == 0);

    String name_safe = string_create(name);
    for (size_t i = 0; i < name_safe.len; i++) {
        if (!isalnum((unsigned char)name_safe.data[i])) {
            name_safe.data[i] = '_';
        }
    }

    String name_upper = string_create(name_safe.data);
    for (size_t i = 0; i < name_upper.len; i++) {
        name_upper.data[i] = (char)toupper((unsigned char)name_upper.data[i]);
    }

    if (is_lib) {
        if (is_cpp) {
            String hdr_path = string_create(NULL);
            String hdr_name = string_create(NULL);
            string_append_fmt(&hdr_name, "%s.hpp", name);
            fs_path_join(inc_dir.data, hdr_name.data, &hdr_path);

            String hdr_content = string_create(NULL);
            if (is_dylib) {
                string_append_fmt(&hdr_content,
                    "#pragma once\n\n#if defined(_WIN32) || defined(__CYGWIN__)\n  #define EXPORT __declspec(dllexport)\n#else\n  #define EXPORT __attribute__((visibility(\"default\")))\n#endif\n\nnamespace %s {\n    EXPORT void hello();\n}\n",
                    name_safe.data);
            } else {
                string_append_fmt(&hdr_content, "#pragma once\n\nnamespace %s {\n    void hello();\n}\n", name_safe.data);
            }
            fs_write_file(hdr_path.data, hdr_content.data);
            string_free(&hdr_path);
            string_free(&hdr_name);
            string_free(&hdr_content);

            String src_path = string_create(NULL);
            fs_path_join(src_dir.data, "lib.cpp", &src_path);
            String src_content = string_create(NULL);
            string_append_fmt(&src_content,
                "#include <iostream>\n#include \"%s.hpp\"\n\nnamespace %s {\n    void hello() {\n        std::cout << \"Hello from %s library!\" << std::endl;\n    }\n}\n",
                name, name_safe.data, name);
            fs_write_file(src_path.data, src_content.data);
            string_free(&src_path);
            string_free(&src_content);
        } else {
            String hdr_path = string_create(NULL);
            String hdr_name = string_create(NULL);
            string_append_fmt(&hdr_name, "%s.h", name);
            fs_path_join(inc_dir.data, hdr_name.data, &hdr_path);

            String hdr_content = string_create(NULL);
            if (is_dylib) {
                string_append_fmt(&hdr_content,
                    "#ifndef %s_H\n#define %s_H\n\n#if defined(_WIN32) || defined(__CYGWIN__)\n  #define EXPORT __declspec(dllexport)\n#else\n  #define EXPORT __attribute__((visibility(\"default\")))\n#endif\n\nEXPORT void hello(void);\n\n#endif\n",
                    name_upper.data, name_upper.data);
            } else {
                string_append_fmt(&hdr_content, "#ifndef %s_H\n#define %s_H\n\nvoid hello(void);\n\n#endif\n", name_upper.data, name_upper.data);
            }
            fs_write_file(hdr_path.data, hdr_content.data);
            string_free(&hdr_path);
            string_free(&hdr_name);
            string_free(&hdr_content);

            String src_path = string_create(NULL);
            fs_path_join(src_dir.data, "lib.c", &src_path);
            String src_content = string_create(NULL);
            string_append_fmt(&src_content,
                "#include <stdio.h>\n#include \"%s.h\"\n\nvoid hello(void) {\n    printf(\"Hello from %s library!\\n\");\n}\n",
                name, name);
            fs_write_file(src_path.data, src_content.data);
            string_free(&src_path);
            string_free(&src_content);
        }
    } else {
        if (is_cpp) {
            String hdr_path = string_create(NULL);
            String hdr_name = string_create(NULL);
            string_append_fmt(&hdr_name, "%s.hpp", name);
            fs_path_join(inc_dir.data, hdr_name.data, &hdr_path);
            String hdr_content = string_create(NULL);
            string_append_fmt(&hdr_content, "#pragma once\n\n// Header file for %s\n", name);
            fs_write_file(hdr_path.data, hdr_content.data);
            string_free(&hdr_path);
            string_free(&hdr_name);
            string_free(&hdr_content);

            String src_path = string_create(NULL);
            fs_path_join(src_dir.data, "main.cpp", &src_path);
            String src_content = string_create(NULL);
            string_append_fmt(&src_content,
                "#include <iostream>\n#include \"%s.hpp\"\n\nint main(int argc, char* argv[]) {\n    (void)argc; (void)argv;\n    std::cout << \"Hello, World!\" << std::endl;\n    return 0;\n}\n",
                name);
            fs_write_file(src_path.data, src_content.data);
            string_free(&src_path);
            string_free(&src_content);
        } else {
            String hdr_path = string_create(NULL);
            String hdr_name = string_create(NULL);
            string_append_fmt(&hdr_name, "%s.h", name);
            fs_path_join(inc_dir.data, hdr_name.data, &hdr_path);
            String hdr_content = string_create(NULL);
            string_append_fmt(&hdr_content,
                "#ifndef %s_H\n#define %s_H\n\n// Header file for %s\n\n#endif\n",
                name_upper.data, name_upper.data, name);
            fs_write_file(hdr_path.data, hdr_content.data);
            string_free(&hdr_path);
            string_free(&hdr_name);
            string_free(&hdr_content);

            String src_path = string_create(NULL);
            fs_path_join(src_dir.data, "main.c", &src_path);
            String src_content = string_create(NULL);
            string_append_fmt(&src_content,
                "#include <stdio.h>\n#include \"%s.h\"\n\nint main(int argc, char* argv[]) {\n    (void)argc; (void)argv;\n    printf(\"Hello, World!\\n\");\n    return 0;\n}\n",
                name);
            fs_write_file(src_path.data, src_content.data);
            string_free(&src_path);
            string_free(&src_content);
        }
    }

    string_free(&name_safe);
    string_free(&name_upper);
    string_free(&src_dir);
    string_free(&inc_dir);
    return true;
}

bool cmd_new(const char *name, bool is_cpp, const char *target_type) {
    if (fs_exists(name)) {
        fprintf(stderr, "error: destination `%s` already exists\n", name);
        return false;
    }

    if (!fs_mkdir_p(name)) {
        fprintf(stderr, "error: failed to create directory `%s`\n", name);
        return false;
    }

    String base = string_create(NULL);
    fs_path_basename(name, &base);

    if (!create_project_files(name, base.data, is_cpp, target_type)) {
        fprintf(stderr, "error: failed to create project files for `%s`\n", name);
        string_free(&base);
        return false;
    }

    const char *target_kind = "binary (application)";
    if (strcmp(target_type, "dylib") == 0 || strcmp(target_type, "sharedlib") == 0) {
        target_kind = "dynamic library (so/dll)";
    } else if (strcmp(target_type, "staticlib") == 0) {
        target_kind = "static library (a/lib)";
    }

    print_status("Created", COLOR_BOLD_GREEN, "%s `%s` package", target_kind, name);
    string_free(&base);
    return true;
}

bool cmd_init(bool is_cpp, const char *target_type) {
    String cwd = string_create(NULL);
    if (!fs_get_cwd(&cwd)) {
        fprintf(stderr, "error: could not get current working directory\n");
        string_free(&cwd);
        return false;
    }

    String cast_toml = string_create(NULL);
    fs_path_join(cwd.data, "Cast.toml", &cast_toml);
    if (fs_exists(cast_toml.data)) {
        fprintf(stderr, "error: `cast init` cannot be run on existing Cast packages\n");
        string_free(&cwd);
        string_free(&cast_toml);
        return false;
    }
    string_free(&cast_toml);

    String name = string_create(NULL);
    fs_path_basename(cwd.data, &name);
    if (name.len == 0) string_append_str(&name, "app");

    if (!create_project_files(cwd.data, name.data, is_cpp, target_type)) {
        fprintf(stderr, "error: failed to initialize package in `%s`\n", cwd.data);
        string_free(&cwd);
        string_free(&name);
        return false;
    }

    const char *target_kind = "binary (application)";
    if (strcmp(target_type, "dylib") == 0 || strcmp(target_type, "sharedlib") == 0) {
        target_kind = "dynamic library (so/dll)";
    } else if (strcmp(target_type, "staticlib") == 0) {
        target_kind = "static library (a/lib)";
    }

    print_status("Created", COLOR_BOLD_GREEN, "%s `%s` package", target_kind, name.data);
    string_free(&cwd);
    string_free(&name);
    return true;
}

static bool load_manifest_or_report(const char *cwd, Manifest *manifest, String *manifest_path) {
    String err = string_create(NULL);
    if (manifest_load_from_dir(cwd, manifest, manifest_path, &err)) {
        string_free(&err);
        return true;
    }
    fprintf(stderr, "error: %s\n", err.data);
    string_free(&err);
    return false;
}

static bool build_project(Manifest *manifest, const char *cwd, bool release, bool verbose, size_t jobs, BuildResult *out_res, ResolvedDependencies *out_resolved) {
    String err = string_create(NULL);
    if (!dependencies_resolve(manifest, cwd, release, verbose, jobs, true, out_resolved, &err)) {
        fprintf(stderr, "error: %s\n", err.data);
        string_free(&err);
        return false;
    }

    Builder b;
    if (!builder_init(&b, manifest, cwd, release, verbose, jobs, out_resolved, &err)) {
        fprintf(stderr, "error: %s\n", err.data);
        string_free(&err);
        return false;
    }

    bool ok = builder_build(&b, out_res, &err);
    if (!ok) {
        fprintf(stderr, "error: %s\n", err.data);
    }
    builder_free(&b);
    string_free(&err);
    return ok;
}

bool cmd_build(bool release, bool verbose, size_t jobs) {
    String cwd = string_create(NULL);
    fs_get_cwd(&cwd);

    Manifest manifest;
    String manifest_path = string_create(NULL);
    if (!load_manifest_or_report(cwd.data, &manifest, &manifest_path)) {
        string_free(&cwd);
        string_free(&manifest_path);
        return false;
    }

    BuildResult res;
    ResolvedDependencies resolved;
    if (!build_project(&manifest, cwd.data, release, verbose, jobs, &res, &resolved)) {
        dependencies_free(&resolved);
        manifest_free(&manifest);
        string_free(&cwd);
        string_free(&manifest_path);
        return false;
    }

    string_free(&res.target_path);
    dependencies_free(&resolved);
    manifest_free(&manifest);
    string_free(&cwd);
    string_free(&manifest_path);
    return true;
}

bool cmd_run(bool release, bool verbose, size_t jobs, const Array *args) {
    String cwd = string_create(NULL);
    fs_get_cwd(&cwd);

    Manifest manifest;
    String manifest_path = string_create(NULL);
    if (!load_manifest_or_report(cwd.data, &manifest, &manifest_path)) {
        string_free(&cwd);
        string_free(&manifest_path);
        return false;
    }

    if (string_equals(&manifest.package.target_type, "staticlib") ||
        string_equals(&manifest.package.target_type, "dylib")) {
        fprintf(stderr, "error: cannot run library targets directly\n");
        manifest_free(&manifest);
        string_free(&cwd);
        string_free(&manifest_path);
        return false;
    }

    BuildResult build_res;
    ResolvedDependencies resolved;
    if (!build_project(&manifest, cwd.data, release, verbose, jobs, &build_res, &resolved)) {
        dependencies_free(&resolved);
        manifest_free(&manifest);
        string_free(&cwd);
        string_free(&manifest_path);
        return false;
    }

    print_status("Running", COLOR_BOLD_GREEN, "`%s`", build_res.target_path.data);

    int exit_code = process_spawn_interactive(build_res.target_path.data, args);
    bool success = true;
    if (exit_code != 0) {
        if (exit_code > 0) {
            fprintf(stderr, "error: process exited with code %d\n", exit_code);
        } else {
            fprintf(stderr, "error: process failed to run\n");
        }
        success = false;
    }

    string_free(&build_res.target_path);
    dependencies_free(&resolved);
    manifest_free(&manifest);
    string_free(&cwd);
    string_free(&manifest_path);

    return success;
}

bool cmd_test(bool release, bool verbose, size_t jobs) {
    String cwd = string_create(NULL);
    fs_get_cwd(&cwd);

    Manifest manifest;
    String manifest_path = string_create(NULL);
    if (!load_manifest_or_report(cwd.data, &manifest, &manifest_path)) {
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
    if (!build_project(&manifest, cwd.data, release, verbose, jobs, &build_res, &resolved)) {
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

        int exit_code = process_spawn_interactive(targets[i].bin.data, NULL);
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

bool cmd_check(bool release, bool verbose, size_t jobs) {
    String cwd = string_create(NULL);
    fs_get_cwd(&cwd);

    Manifest manifest;
    String manifest_path = string_create(NULL);
    if (!load_manifest_or_report(cwd.data, &manifest, &manifest_path)) {
        string_free(&cwd);
        string_free(&manifest_path);
        return false;
    }

    ResolvedDependencies resolved;
    String err = string_create(NULL);
    if (!dependencies_resolve(&manifest, cwd.data, release, verbose, jobs, false, &resolved, &err)) {
        fprintf(stderr, "error: %s\n", err.data);
        dependencies_free(&resolved);
        manifest_free(&manifest);
        string_free(&cwd);
        string_free(&manifest_path);
        string_free(&err);
        return false;
    }

    Builder b;
    if (!builder_init(&b, &manifest, cwd.data, release, verbose, jobs, &resolved, &err)) {
        fprintf(stderr, "error: %s\n", err.data);
        dependencies_free(&resolved);
        manifest_free(&manifest);
        string_free(&cwd);
        string_free(&manifest_path);
        string_free(&err);
        return false;
    }

    bool res = builder_check(&b, &err);
    if (!res) {
        fprintf(stderr, "error: %s\n", err.data);
    }

    builder_free(&b);
    dependencies_free(&resolved);
    manifest_free(&manifest);
    string_free(&cwd);
    string_free(&manifest_path);
    string_free(&err);
    return res;
}

bool cmd_clean(void) {
    String cwd = string_create(NULL);
    if (!fs_get_cwd(&cwd)) {
        string_free(&cwd);
        return false;
    }

    Manifest manifest;
    String manifest_path = string_create(NULL);
    if (!load_manifest_or_report(cwd.data, &manifest, &manifest_path)) {
        string_free(&cwd);
        string_free(&manifest_path);
        return false;
    }

    const char *target = manifest.build.target_dir.data;
    if (!target || *target == '\0' || strcmp(target, ".") == 0 ||
        strcmp(target, "/") == 0 || strstr(target, "..") != NULL ||
        target[0] == '/' || target[0] == '\\') {
        fprintf(stderr, "error: invalid or unsafe `target_dir` in Cast.toml\n");
        manifest_free(&manifest);
        string_free(&cwd);
        string_free(&manifest_path);
        return false;
    }

    String target_dir = string_create(NULL);
    fs_path_join(cwd.data, target, &target_dir);

    if (fs_exists(target_dir.data)) {
        fs_remove_all(target_dir.data);
        print_status("Removed", COLOR_BOLD_GREEN, "removed `%s`", target_dir.data);
    } else {
        print_status("Clean", COLOR_BOLD_GREEN, "directory is already clean");
    }

    string_free(&target_dir);
    manifest_free(&manifest);
    string_free(&cwd);
    string_free(&manifest_path);
    return true;
}

bool cmd_fmt(bool check_only) {
    String cwd = string_create(NULL);
    fs_get_cwd(&cwd);

    Manifest manifest;
    String manifest_path = string_create(NULL);
    if (!load_manifest_or_report(cwd.data, &manifest, &manifest_path)) {
        string_free(&cwd);
        string_free(&manifest_path);
        return false;
    }

    String clang_fmt = string_create(NULL);
    if (!fs_which("clang-format", &clang_fmt)) {
        fprintf(stderr, "error: `clang-format` not found on PATH\n");
        manifest_free(&manifest);
        string_free(&cwd);
        string_free(&manifest_path);
        string_free(&clang_fmt);
        return false;
    }

    String src_dir = string_create(NULL);
    String inc_dir = string_create(NULL);
    String tests_dir = string_create(NULL);
    fs_path_join(cwd.data, manifest.build.src_dir.data, &src_dir);
    fs_path_join(cwd.data, "include", &inc_dir);
    fs_path_join(cwd.data, "tests", &tests_dir);

    const char *code_exts[] = { "cpp", "hpp", "cxx", "hxx", "cc", "h", "c" };
    Array files = string_array_create();

    if (fs_exists(src_dir.data)) {
        Array f = fs_walk_dir(src_dir.data, code_exts, 7);
        for (size_t i = 0; i < f.len; i++) string_array_push(&files, (const char *)array_get(&f, i));
        string_array_free(&f);
    }
    if (fs_exists(inc_dir.data)) {
        Array f = fs_walk_dir(inc_dir.data, code_exts, 7);
        for (size_t i = 0; i < f.len; i++) string_array_push(&files, (const char *)array_get(&f, i));
        string_array_free(&f);
    }
    if (fs_exists(tests_dir.data)) {
        Array f = fs_walk_dir(tests_dir.data, code_exts, 7);
        for (size_t i = 0; i < f.len; i++) string_array_push(&files, (const char *)array_get(&f, i));
        string_array_free(&f);
    }

    if (files.len == 0) {
        print_status("Formatting", COLOR_BOLD_GREEN, "no C/C++ files found to format");
        string_array_free(&files);
        manifest_free(&manifest);
        string_free(&cwd);
        string_free(&manifest_path);
        string_free(&clang_fmt);
        string_free(&src_dir);
        string_free(&inc_dir);
        string_free(&tests_dir);
        return true;
    }

    Array args = string_array_create();
    if (check_only) {
        print_status("Formatting", COLOR_BOLD_GREEN, "checking code format for %zu files", files.len);
        string_array_push(&args, "--dry-run");
        string_array_push(&args, "--Werror");
    } else {
        print_status("Formatting", COLOR_BOLD_GREEN, "formatting %zu files", files.len);
        string_array_push(&args, "-i");
    }

    for (size_t i = 0; i < files.len; i++) {
        string_array_push(&args, (const char *)array_get(&files, i));
    }

    ProcessResult res = process_run(clang_fmt.data, &args);
    bool ok = (res.exit_code == 0);
    if (!ok) {
        if (check_only) {
            fprintf(stderr, "error: code formatting issues detected\n");
        } else {
            fprintf(stderr, "error: `clang-format` execution failed\n");
        }
    }

    process_result_free(&res);
    string_array_free(&args);
    string_array_free(&files);
    manifest_free(&manifest);
    string_free(&cwd);
    string_free(&manifest_path);
    string_free(&clang_fmt);
    string_free(&src_dir);
    string_free(&inc_dir);
    string_free(&tests_dir);
    return ok;
}

bool cmd_info(bool json) {
    String cwd = string_create(NULL);
    fs_get_cwd(&cwd);

    Manifest manifest;
    String manifest_path = string_create(NULL);
    if (!load_manifest_or_report(cwd.data, &manifest, &manifest_path)) {
        string_free(&cwd);
        string_free(&manifest_path);
        return false;
    }

    Compiler compiler;
    String err = string_create(NULL);
    if (!compiler_discover(&manifest, &compiler, &err)) {
        fprintf(stderr, "error: %s\n", err.data);
        manifest_free(&manifest);
        string_free(&cwd);
        string_free(&manifest_path);
        string_free(&err);
        return false;
    }

    String src_dir = string_create(NULL);
    fs_path_join(cwd.data, manifest.build.src_dir.data, &src_dir);

    Array source_files = string_array_create();
    Array header_files = string_array_create();

    const char *src_exts[] = { "cpp", "cxx", "cc", "c" };
    const char *hdr_exts[] = { "hpp", "hxx", "h" };

    if (fs_exists(src_dir.data)) {
        Array s = fs_walk_dir(src_dir.data, src_exts, 4);
        for (size_t i = 0; i < s.len; i++) string_array_push(&source_files, (const char *)array_get(&s, i));
        string_array_free(&s);

        Array h = fs_walk_dir(src_dir.data, hdr_exts, 3);
        for (size_t i = 0; i < h.len; i++) string_array_push(&header_files, (const char *)array_get(&h, i));
        string_array_free(&h);
    }

    for (size_t i = 0; i < manifest.build.include_dirs.len; i++) {
        const char *inc_str = (const char *)array_get(&manifest.build.include_dirs, i);
        String inc_path = string_create(NULL);
        fs_path_join(cwd.data, inc_str, &inc_path);

        if (fs_exists(inc_path.data)) {
            Array h = fs_walk_dir(inc_path.data, hdr_exts, 3);
            for (size_t j = 0; j < h.len; j++) string_array_push(&header_files, (const char *)array_get(&h, j));
            string_array_free(&h);
        }

        string_free(&inc_path);
    }

    array_sort_strings(&source_files);
    array_sort_strings(&header_files);
    array_dedup_strings(&header_files);

    const char *compiler_type = compiler.is_cpp ? "C++" : "C";

    if (json) {
        printf("{\n");
        printf("  \"package_name\": \"%s\",\n", manifest.package.name.data);
        printf("  \"version\": \"%s\",\n", manifest.package.version.data);
        printf("  \"language\": \"%s\",\n", manifest.package.lang.data);
        printf("  \"edition\": \"%s\",\n", manifest.package.edition.data);
        printf("  \"target_type\": \"%s\",\n", manifest.package.target_type.data);
        printf("  \"compiler_path\": \"%s\",\n", compiler.path.data);
        printf("  \"compiler_type\": \"%s\",\n", compiler_type);
        printf("  \"src_dir\": \"%s\",\n", src_dir.data);

        printf("  \"include_dirs\": [\n");
        for (size_t i = 0; i < manifest.build.include_dirs.len; i++) {
            const char *inc = (const char *)array_get(&manifest.build.include_dirs, i);
            String inc_full = string_create(NULL);
            fs_path_join(cwd.data, inc, &inc_full);
            printf("    \"%s\"%s\n", inc_full.data, (i + 1 < manifest.build.include_dirs.len) ? "," : "");
            string_free(&inc_full);
        }
        printf("  ],\n");

        printf("  \"source_files\": [\n");
        for (size_t i = 0; i < source_files.len; i++) {
            const char *sf = (const char *)array_get(&source_files, i);
            printf("    \"%s\"%s\n", sf, (i + 1 < source_files.len) ? "," : "");
        }
        printf("  ],\n");

        printf("  \"header_files\": [\n");
        for (size_t i = 0; i < header_files.len; i++) {
            const char *hf = (const char *)array_get(&header_files, i);
            printf("    \"%s\"%s\n", hf, (i + 1 < header_files.len) ? "," : "");
        }
        printf("  ],\n");

        printf("  \"dependencies\": [\n");
        for (size_t i = 0; i < manifest.dependencies.len; i++) {
            const PathDependency *dependency = (const PathDependency *)array_get(&manifest.dependencies, i);
            printf("    {\"name\": \"%s\", \"path\": \"%s\"}%s\n", dependency->name.data, dependency->path.data, (i + 1 < manifest.dependencies.len) ? "," : "");
        }
        printf("  ],\n");

        printf("  \"pkg_config\": [\n");
        for (size_t i = 0; i < manifest.build.pkg_config.len; i++) {
            const char *pkg = (const char *)array_get(&manifest.build.pkg_config, i);
            printf("    \"%s\"%s\n", pkg, (i + 1 < manifest.build.pkg_config.len) ? "," : "");
        }
        printf("  ]\n");
        printf("}\n");
    } else {
        printf("Package:      %s v%s\n", manifest.package.name.data, manifest.package.version.data);
        printf("Language:     %s (%s)\n", manifest.package.lang.data, manifest.package.edition.data);
        printf("Target Type:  %s\n", manifest.package.target_type.data);
        printf("Compiler:     %s (%s)\n", compiler.path.data, compiler_type);
        printf("Source Dir:   %s\n", src_dir.data);
        printf("Sources (%zu):\n", source_files.len);
        for (size_t i = 0; i < source_files.len; i++) {
            printf("  - %s\n", (const char *)array_get(&source_files, i));
        }
        printf("Headers (%zu):\n", header_files.len);
        for (size_t i = 0; i < header_files.len; i++) {
            printf("  - %s\n", (const char *)array_get(&header_files, i));
        }
        printf("Dependencies (%zu):\n", manifest.dependencies.len);
        for (size_t i = 0; i < manifest.dependencies.len; i++) {
            const PathDependency *dependency = (const PathDependency *)array_get(&manifest.dependencies, i);
            printf("  - %s = \"%s\"\n", dependency->name.data, dependency->path.data);
        }
        printf("pkg-config (%zu):\n", manifest.build.pkg_config.len);
        for (size_t i = 0; i < manifest.build.pkg_config.len; i++) {
            printf("  - %s\n", (const char *)array_get(&manifest.build.pkg_config, i));
        }
    }

    compiler_free(&compiler);
    string_array_free(&source_files);
    string_array_free(&header_files);
    manifest_free(&manifest);
    string_free(&cwd);
    string_free(&manifest_path);
    string_free(&src_dir);
    string_free(&err);

    return true;
}
