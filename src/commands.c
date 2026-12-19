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

bool cast_cmd_load_manifest(const char *cwd, Manifest *manifest, String *manifest_path) {
    String err = string_create(NULL);
    if (manifest_load_from_dir(cwd, manifest, manifest_path, &err)) {
        string_free(&err);
        return true;
    }
    fprintf(stderr, "error: %s\n", err.data);
    string_free(&err);
    return false;
}

bool cast_cmd_build_project(Manifest *manifest, const char *cwd, bool release, bool verbose, size_t jobs, bool offline, BuildResult *out_res, ResolvedDependencies *out_resolved) {
    String err = string_create(NULL);
    if (!dependencies_resolve(manifest, cwd, release, verbose, jobs, true, offline, out_resolved, &err)) {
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



bool cmd_build(bool release, bool verbose, size_t jobs, bool offline) {
    String cwd = string_create(NULL);
    fs_get_cwd(&cwd);

    Manifest manifest;
    String manifest_path = string_create(NULL);
    if (!cast_cmd_load_manifest(cwd.data, &manifest, &manifest_path)) {
        string_free(&cwd);
        string_free(&manifest_path);
        return false;
    }

    BuildResult res;
    ResolvedDependencies resolved;
    if (!cast_cmd_build_project(&manifest, cwd.data, release, verbose, jobs, offline, &res, &resolved)) {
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

bool cmd_run(bool release, bool verbose, size_t jobs, bool offline, const Array *args) {
    String cwd = string_create(NULL);
    fs_get_cwd(&cwd);

    Manifest manifest;
    String manifest_path = string_create(NULL);
    if (!cast_cmd_load_manifest(cwd.data, &manifest, &manifest_path)) {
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
    if (!cast_cmd_build_project(&manifest, cwd.data, release, verbose, jobs, offline, &build_res, &resolved)) {
        dependencies_free(&resolved);
        manifest_free(&manifest);
        string_free(&cwd);
        string_free(&manifest_path);
        return false;
    }

    print_status("Running", COLOR_BOLD_GREEN, "`%s`", build_res.target_path.data);

    String rel_target = string_create(NULL);
    fs_path_relative_to_cwd(build_res.target_path.data, &rel_target);
    int exit_code = process_spawn_interactive(rel_target.data, args);
    string_free(&rel_target);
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


bool cmd_check(bool release, bool verbose, size_t jobs, bool offline) {
    String cwd = string_create(NULL);
    fs_get_cwd(&cwd);

    Manifest manifest;
    String manifest_path = string_create(NULL);
    if (!cast_cmd_load_manifest(cwd.data, &manifest, &manifest_path)) {
        string_free(&cwd);
        string_free(&manifest_path);
        return false;
    }

    ResolvedDependencies resolved;
    String err = string_create(NULL);
    if (!dependencies_resolve(&manifest, cwd.data, release, verbose, jobs, false, offline, &resolved, &err)) {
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

bool cmd_update(const char *name, bool offline) {
    String cwd = string_create(NULL);
    fs_get_cwd(&cwd);

    Manifest manifest;
    String manifest_path = string_create(NULL);
    if (!cast_cmd_load_manifest(cwd.data, &manifest, &manifest_path)) {
        string_free(&cwd);
        string_free(&manifest_path);
        return false;
    }

    RegistryResolution resolution;
    Array changes;
    String err = string_create(NULL);
    bool ok = registry_collect(&manifest, cwd.data, offline, REGISTRY_UPDATE, name, &resolution, &changes, &err);
    if (!ok) {
        fprintf(stderr, "error: %s\n", err.data);
    } else if (changes.len == 0) {
        printf("All dependencies are up to date.\n");
    } else {
        for (size_t i = 0; i < changes.len; i++) {
            printf("%s\n", (const char *)array_get(&changes, i));
        }
    }
    string_array_free(&changes);
    registry_resolution_free(&resolution);
    string_free(&err);
    manifest_free(&manifest);
    string_free(&cwd);
    string_free(&manifest_path);
    return ok;
}

bool cmd_clean(void) {
    String cwd = string_create(NULL);
    if (!fs_get_cwd(&cwd)) {
        string_free(&cwd);
        return false;
    }

    Manifest manifest;
    String manifest_path = string_create(NULL);
    if (!cast_cmd_load_manifest(cwd.data, &manifest, &manifest_path)) {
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
    if (!cast_cmd_load_manifest(cwd.data, &manifest, &manifest_path)) {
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

    Array files;
    String err = string_create(NULL);
    if (!sources_resolve(&manifest, cwd.data, false, &files, &err)) {
        fprintf(stderr, "error: %s\n", err.data);
        string_free(&err);
        string_array_free(&files);
        manifest_free(&manifest);
        string_free(&cwd);
        string_free(&manifest_path);
        string_free(&clang_fmt);
        return false;
    }
    string_free(&err);

    const char *hdr_exts[] = { "hpp", "hxx", "hh", "h" };
    for (size_t i = 0; i < manifest.build.include_dirs.len; i++) {
        String inc_dir = string_create(NULL);
        fs_path_join(cwd.data, (const char *)array_get(&manifest.build.include_dirs, i), &inc_dir);
        if (fs_exists(inc_dir.data)) {
            Array f = fs_walk_dir(inc_dir.data, hdr_exts, 4);
            for (size_t j = 0; j < f.len; j++) string_array_push(&files, (const char *)array_get(&f, j));
            string_array_free(&f);
        }
        string_free(&inc_dir);
    }
    array_sort_strings(&files);
    array_dedup_strings(&files);

    if (files.len == 0) {
        print_status("Formatting", COLOR_BOLD_GREEN, "no C/C++ files found to format");
        string_array_free(&files);
        manifest_free(&manifest);
        string_free(&cwd);
        string_free(&manifest_path);
        string_free(&clang_fmt);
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
        String rel_file = string_create(NULL);
        fs_path_relative_to_cwd((const char *)array_get(&files, i), &rel_file);
        string_array_push(&args, rel_file.data);
        string_free(&rel_file);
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
    return ok;
}

bool cmd_info(bool json) {
    String cwd = string_create(NULL);
    fs_get_cwd(&cwd);

    Manifest manifest;
    String manifest_path = string_create(NULL);
    if (!cast_cmd_load_manifest(cwd.data, &manifest, &manifest_path)) {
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

    Array source_files;
    if (!sources_resolve(&manifest, cwd.data, false, &source_files, &err)) {
        fprintf(stderr, "error: %s\n", err.data);
        string_array_free(&source_files);
        compiler_free(&compiler);
        manifest_free(&manifest);
        string_free(&cwd);
        string_free(&manifest_path);
        string_free(&src_dir);
        string_free(&err);
        return false;
    }
    Array header_files = string_array_create();

    const char *hdr_exts[] = { "hpp", "hxx", "h" };

    if (fs_exists(src_dir.data)) {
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
            const Dependency *dependency = (const Dependency *)array_get(&manifest.dependencies, i);
            const char *source = dependency->kind == DEP_PATH ? dependency->path.data : (dependency->kind == DEP_GIT ? dependency->git.data : dependency->registry.data);
            printf("    {\"name\": \"%s\", \"source\": \"%s\"}%s\n", dependency->name.data, source, (i + 1 < manifest.dependencies.len) ? "," : "");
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
            const Dependency *dependency = (const Dependency *)array_get(&manifest.dependencies, i);
            if (dependency->kind == DEP_PATH) {
                printf("  - %s = \"%s\"\n", dependency->name.data, dependency->path.data);
            } else if (dependency->kind == DEP_GIT) {
                printf("  - %s = git \"%s\" %s \"%s\"\n", dependency->name.data, dependency->git.data,
                       dependency->tag.len > 0 ? "tag" : "rev", dependency->tag.len > 0 ? dependency->tag.data : dependency->rev.data);
            } else {
                printf("  - %s = version \"%s\" registry \"%s\"\n", dependency->name.data, dependency->version.data, dependency->registry.data);
            }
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
