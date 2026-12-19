#include "commands.h"
#include "commands_internal.h"
#include "manifest.h"
#include "sources.h"
#include "registry_internal.h"
#include "compiler.h"
#include "fs.h"
#include "colors.h"
#include "process.h"
#include "array.h"
#include "str.h"
#include <stdio.h>
#include <stdint.h>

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
    if (fs_target_dir_unsafe(target)) {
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

/* Append header files under each manifest include directory,
 * resolved against cwd, to files. Missing directories are skipped. */
static void collect_include_headers(const Manifest *manifest, const char *cwd,
                                    const char **exts, size_t ext_count, Array *files) {
    for (size_t i = 0; i < manifest->build.include_dirs.len; i++) {
        String inc_dir = string_create(NULL);
        fs_path_join(cwd, (const char *)array_get(&manifest->build.include_dirs, i), &inc_dir);
        if (fs_exists(inc_dir.data)) {
            Array found = fs_walk_dir(inc_dir.data, exts, ext_count);
            string_array_append_all(files, &found);
            string_array_free(&found);
        }
        string_free(&inc_dir);
    }
}

bool cmd_fmt(bool check_only) {
    String cwd;
    Manifest manifest;
    String manifest_path;
    if (!cast_cmd_load_cwd_manifest(&cwd, &manifest, &manifest_path)) {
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
    collect_include_headers(&manifest, cwd.data, hdr_exts, 4, &files);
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

static void print_json_string_array(const char *name, const Array *values, bool trailing_comma) {
    printf("  \"%s\": [\n", name);
    for (size_t i = 0; i < values->len; i++) {
        printf("    \"%s\"%s\n", string_array_get(values, i), (i + 1 < values->len) ? "," : "");
    }
    printf("  ]%s\n", trailing_comma ? "," : "");
}

bool cmd_info(bool json) {
    String cwd;
    Manifest manifest;
    String manifest_path;
    if (!cast_cmd_load_cwd_manifest(&cwd, &manifest, &manifest_path)) {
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
        string_array_append_all(&header_files, &h);
        string_array_free(&h);
    }

    collect_include_headers(&manifest, cwd.data, hdr_exts, 3, &header_files);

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

        print_json_string_array("source_files", &source_files, true);

        print_json_string_array("header_files", &header_files, true);

        printf("  \"dependencies\": [\n");
        for (size_t i = 0; i < manifest.dependencies.len; i++) {
            const Dependency *dependency = (const Dependency *)array_get(&manifest.dependencies, i);
            const char *source = dependency->kind == DEP_PATH ? dependency->path.data : (dependency->kind == DEP_GIT ? dependency->git.data : dependency->registry.data);
            printf("    {\"name\": \"%s\", \"source\": \"%s\"}%s\n", dependency->name.data, source, (i + 1 < manifest.dependencies.len) ? "," : "");
        }
        printf("  ],\n");

        print_json_string_array("pkg_config", &manifest.build.pkg_config, false);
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
