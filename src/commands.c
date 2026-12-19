#include "commands.h"
#include "commands_internal.h"
#include "manifest.h"
#include "builder.h"
#include "sources.h"
#include "dependencies.h"
#include "registry.h"
#include "registry_internal.h"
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
    print_error("%s", err.data);
    string_free(&err);
    return false;
}

bool cast_cmd_build_project(Manifest *manifest, const char *cwd, bool release, bool verbose, size_t jobs, bool offline, BuildResult *out_res, ResolvedDependencies *out_resolved) {
    double start_time = cast_monotonic_seconds();
    String err = string_create(NULL);
    if (!dependencies_resolve(manifest, cwd, release, verbose, jobs, true, offline, out_resolved, &err)) {
        print_error("%s", err.data);
        string_free(&err);
        return false;
    }

    Builder b;
    if (!builder_init(&b, manifest, cwd, release, verbose, jobs, out_resolved, &err)) {
        print_error("%s", err.data);
        string_free(&err);
        return false;
    }

    b.elapsed_before = cast_monotonic_seconds() - start_time;
    bool ok = builder_build(&b, out_res, &err);
    if (!ok) {
        print_error("%s", err.data);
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
        print_error("cannot run library targets directly");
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

    String rel_target = string_create(NULL);
    fs_path_relative_to_cwd(build_res.target_path.data, &rel_target);
    String formatted = process_format_cmd(rel_target.data, args);
    print_status("Running", COLOR_BOLD_GREEN, "`%s`", formatted.data);
    string_free(&formatted);
    int exit_code = process_spawn_interactive(rel_target.data, args);
    string_free(&rel_target);
    bool success = true;
    if (exit_code != 0) {
        if (exit_code > 0) {
            print_error("process exited with code %d", exit_code);
        } else {
            print_error("process failed to run");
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

    double start_time = cast_monotonic_seconds();
    ResolvedDependencies resolved;
    String err = string_create(NULL);
    if (!dependencies_resolve(&manifest, cwd.data, release, verbose, jobs, false, offline, &resolved, &err)) {
        print_error("%s", err.data);
        dependencies_free(&resolved);
        manifest_free(&manifest);
        string_free(&cwd);
        string_free(&manifest_path);
        string_free(&err);
        return false;
    }

    Builder b;
    if (!builder_init(&b, &manifest, cwd.data, release, verbose, jobs, &resolved, &err)) {
        print_error("%s", err.data);
        dependencies_free(&resolved);
        manifest_free(&manifest);
        string_free(&cwd);
        string_free(&manifest_path);
        string_free(&err);
        return false;
    }

    b.elapsed_before = cast_monotonic_seconds() - start_time;
    bool res = builder_check(&b, &err);
    if (!res) {
        print_error("%s", err.data);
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
        print_error("%s", err.data);
    } else if (changes.len == 0) {
        print_status("Finished", COLOR_BOLD_GREEN, "all dependencies are up to date");
    } else {
        for (size_t i = 0; i < changes.len; i++) {
            const char *change = string_array_get(&changes, i);
            if (strncmp(change, "Updating ", 9) == 0) change += 9;
            print_status("Updating", COLOR_BOLD_CYAN, "%s", change);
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

static void print_removed(size_t files, uint64_t bytes, const char *scope) {
    if (bytes >= 1024 * 1024) {
        print_status("Removed", COLOR_BOLD_GREEN, "%zu files, %.1fMiB total%s", files,
                     (double)bytes / (1024.0 * 1024.0), scope);
    } else if (bytes >= 1024) {
        print_status("Removed", COLOR_BOLD_GREEN, "%zu files, %.1fKiB total%s", files,
                     (double)bytes / 1024.0, scope);
    } else {
        print_status("Removed", COLOR_BOLD_GREEN, "%zu files, %lluB total%s", files,
                     (unsigned long long)bytes, scope);
    }
}

static bool remove_tree_report(const char *path, const char *scope) {
    size_t files = 0;
    uint64_t bytes = 0;
    if (fs_exists(path)) {
        fs_tree_stats(path, &files, &bytes);
        if (!fs_remove_all(path) || fs_exists(path)) {
            print_error("failed to remove `%s`", path);
            return false;
        }
    }
    print_removed(files, bytes, scope);
    return true;
}

static bool clean_project(void) {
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
        print_error("invalid or unsafe `target_dir` in Cast.toml");
        manifest_free(&manifest);
        string_free(&cwd);
        string_free(&manifest_path);
        return false;
    }
    String target_dir = string_create(NULL);
    fs_path_join(cwd.data, target, &target_dir);
    bool ok = remove_tree_report(target_dir.data, "");
    string_free(&target_dir);
    manifest_free(&manifest);
    string_free(&cwd);
    string_free(&manifest_path);
    return ok;
}

/* Global cache only: CAST_HOME/cache, never the whole CAST_HOME, so
 * the lock file and anything else there survives. The cache lock is
 * held while deleting so a concurrent build cannot be mid-clone in
 * a directory that disappears under it. No manifest is needed, this
 * works outside a project. */
static bool clean_cache(void) {
    String home = string_create(NULL);
    String err = string_create(NULL);
    if (!cast_cache_home(&home, &err)) {
        print_error("%s", err.data);
        string_free(&err);
        string_free(&home);
        return false;
    }
    string_free(&err);
    String cache_dir = string_create(NULL);
    fs_path_join(home.data, "cache", &cache_dir);
    String base = string_create(NULL);
    fs_path_basename(cache_dir.data, &base);
    if (!string_equals(&base, "cache") || cache_dir.len <= 6) {
        print_error("refusing to remove unsafe cache path `%s`", cache_dir.data);
        string_free(&base);
        string_free(&cache_dir);
        string_free(&home);
        return false;
    }
    string_free(&base);

    String lock_path = string_create(NULL);
    fs_path_join(home.data, "cache.lock", &lock_path);
    FsLock lock;
    err = string_create(NULL);
    if (!fs_lock_acquire(lock_path.data, &lock, &err)) {
        print_error("%s", err.data);
        string_free(&err);
        string_free(&lock_path);
        string_free(&cache_dir);
        string_free(&home);
        return false;
    }
    string_free(&err);
    string_free(&lock_path);
    bool ok = remove_tree_report(cache_dir.data, " from cache");
    fs_lock_release(&lock);
    string_free(&cache_dir);
    string_free(&home);
    return ok;
}

bool cmd_clean(bool cache_only, bool all) {
    if (cache_only) return clean_cache();
    if (!clean_project()) return false;
    if (all) return clean_cache();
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
        print_error("`clang-format` not found on PATH");
        manifest_free(&manifest);
        string_free(&cwd);
        string_free(&manifest_path);
        string_free(&clang_fmt);
        return false;
    }

    Array files;
    String err = string_create(NULL);
    if (!sources_resolve(&manifest, cwd.data, false, &files, &err)) {
        print_error("%s", err.data);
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
        print_warning("no C/C++ files found to format");
        string_array_free(&files);
        manifest_free(&manifest);
        string_free(&cwd);
        string_free(&manifest_path);
        string_free(&clang_fmt);
        return true;
    }

    Array args = string_array_create();
    if (check_only) {
        string_array_push(&args, "--dry-run");
        string_array_push(&args, "--Werror");
    } else {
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
        if (res.stdout_buf.len > 0) fprintf(stderr, "%s\n", res.stdout_buf.data);
        if (res.stderr_buf.len > 0) fprintf(stderr, "%s\n", res.stderr_buf.data);
        if (check_only) {
            print_error("code formatting issues detected");
        } else {
            print_error("`clang-format` execution failed");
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
        print_error("%s", err.data);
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
        print_error("%s", err.data);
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
            const char *sf = string_array_get(&source_files, i);
            printf("    \"%s\"%s\n", sf, (i + 1 < source_files.len) ? "," : "");
        }
        printf("  ],\n");

        printf("  \"header_files\": [\n");
        for (size_t i = 0; i < header_files.len; i++) {
            const char *hf = string_array_get(&header_files, i);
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
            const char *pkg = string_array_get(&manifest.build.pkg_config, i);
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
            printf("  - %s\n", string_array_get(&source_files, i));
        }
        printf("Headers (%zu):\n", header_files.len);
        for (size_t i = 0; i < header_files.len; i++) {
            printf("  - %s\n", string_array_get(&header_files, i));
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
            printf("  - %s\n", string_array_get(&manifest.build.pkg_config, i));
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
