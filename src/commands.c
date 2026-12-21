#include "commands.h"
#include "commands_internal.h"
#include "manifest.h"
#include "builder.h"
#include "dependencies.h"
#include "registry.h"
#include "fs.h"
#include "colors.h"
#include "process.h"
#include "array.h"
#include "str.h"
#include <string.h>

bool cast_cmd_load_manifest(const char *cwd, Manifest *manifest, String *manifest_path) {
    String err = string_create(NULL);
    if (manifest_load_from_dir(cwd, manifest, manifest_path, &err)) {
        string_free(&err);
        return true;
    }
    print_error_string(&err);
    string_free(&err);
    return false;
}

bool cast_cmd_load_cwd_manifest(String *cwd, Manifest *manifest, String *manifest_path) {
    *cwd = string_create(NULL);
    fs_get_cwd(cwd);
    *manifest_path = string_create(NULL);
    if (cast_cmd_load_manifest(cwd->data, manifest, manifest_path)) return true;
    string_free(cwd);
    string_free(manifest_path);
    return false;
}

void cast_cmd_free_cwd_manifest(String *cwd, Manifest *manifest, String *manifest_path) {
    if (manifest) manifest_free(manifest);
    string_free(cwd);
    string_free(manifest_path);
}

void cast_cmd_free_resolved_project(ResolvedDependencies *resolved, String *cwd, Manifest *manifest, String *manifest_path) {
    dependencies_free(resolved);
    cast_cmd_free_cwd_manifest(cwd, manifest, manifest_path);
}

bool cast_cmd_build_project(Manifest *manifest, const char *cwd, bool release, bool verbose, size_t jobs, bool offline, bool check_only, BuildResult *out_res, ResolvedDependencies *out_resolved) {
    double start_time = cast_monotonic_seconds();
    /* Status before slow work: dependency resolve used to run in
     * silence, so Checking appeared only after it finished. */
    if (check_only) {
        print_status("Checking", COLOR_BOLD_GREEN, "%s v%s (%s)",
                     manifest->package.name.data, manifest->package.version.data, cwd);
    }
    String err = string_create(NULL);
    if (!dependencies_resolve(manifest, cwd, release, verbose, jobs, !check_only, offline, out_resolved, &err)) {
        print_error_string(&err);
        string_free(&err);
        return false;
    }

    Builder b;
    if (!builder_init(&b, manifest, cwd, release, verbose, jobs, out_resolved, &err)) {
        print_error_string(&err);
        string_free(&err);
        return false;
    }

    b.elapsed_before = cast_monotonic_seconds() - start_time;
    if (verbose) {
        print_note("timings: resolve %.3fs", b.elapsed_before);
    }
    bool ok = check_only ? builder_check(&b, &err) : builder_build(&b, out_res, &err);
    if (!ok) {
        print_error_string(&err);
    }
    builder_free(&b);
    string_free(&err);
    return ok;
}

bool cmd_build(bool release, bool verbose, size_t jobs, bool offline) {
    String cwd;
    Manifest manifest;
    String manifest_path;
    if (!cast_cmd_load_cwd_manifest(&cwd, &manifest, &manifest_path)) return false;

    BuildResult res;
    ResolvedDependencies resolved;
    if (!cast_cmd_build_project(&manifest, cwd.data, release, verbose, jobs, offline, false, &res, &resolved)) {
        cast_cmd_free_resolved_project(&resolved, &cwd, &manifest, &manifest_path);
        return false;
    }

    string_free(&res.target_path);
    cast_cmd_free_resolved_project(&resolved, &cwd, &manifest, &manifest_path);
    return true;
}

bool cmd_run(bool release, bool verbose, size_t jobs, bool offline, const Array *args) {
    String cwd;
    Manifest manifest;
    String manifest_path;
    if (!cast_cmd_load_cwd_manifest(&cwd, &manifest, &manifest_path)) return false;

    if (string_equals(&manifest.package.target_type, "staticlib") ||
        string_equals(&manifest.package.target_type, "dylib")) {
        print_error("cannot run library targets directly");
        cast_cmd_free_cwd_manifest(&cwd, &manifest, &manifest_path);
        return false;
    }

    BuildResult build_res;
    ResolvedDependencies resolved;
    if (!cast_cmd_build_project(&manifest, cwd.data, release, verbose, jobs, offline, false, &build_res, &resolved)) {
        cast_cmd_free_resolved_project(&resolved, &cwd, &manifest, &manifest_path);
        return false;
    }

    String rel_target = fs_path_relative_to_cwd(build_res.target_path.data);
    process_print_command(rel_target.data, args);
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
    cast_cmd_free_resolved_project(&resolved, &cwd, &manifest, &manifest_path);

    return success;
}

bool cmd_check(bool release, bool verbose, size_t jobs, bool offline) {
    String cwd;
    Manifest manifest;
    String manifest_path;
    if (!cast_cmd_load_cwd_manifest(&cwd, &manifest, &manifest_path)) return false;

    ResolvedDependencies resolved;
    bool ok = cast_cmd_build_project(&manifest, cwd.data, release, verbose, jobs, offline, true, NULL, &resolved);
    cast_cmd_free_resolved_project(&resolved, &cwd, &manifest, &manifest_path);
    return ok;
}

void cast_cmd_print_registry_changes(const Array *changes) {
    for (size_t i = 0; i < changes->len; i++) {
        const char *change = string_array_get(changes, i);
        if (strncmp(change, "Updating ", 9) == 0) {
            print_status("Updating", COLOR_BOLD_CYAN, "%s", change + 9);
        } else if (strncmp(change, "Removing ", 9) == 0) {
            print_status("Removing", COLOR_BOLD_CYAN, "%s", change + 9);
        } else {
            print_status("Updating", COLOR_BOLD_CYAN, "%s", change);
        }
    }
}

bool cmd_update(const char *name, bool offline) {
    String cwd;
    Manifest manifest;
    String manifest_path;
    if (!cast_cmd_load_cwd_manifest(&cwd, &manifest, &manifest_path)) return false;

    RegistryResolution resolution;
    Array changes;
    String err = string_create(NULL);
    bool ok = registry_collect(&manifest, cwd.data, offline, REGISTRY_UPDATE, name, &resolution, &changes, &err);
    if (!ok) {
        print_error_string(&err);
    } else if (changes.len == 0) {
        print_status("Finished", COLOR_BOLD_GREEN, "all dependencies are up to date");
    } else {
        cast_cmd_print_registry_changes(&changes);
        print_status("Finished", COLOR_BOLD_GREEN, "updated %zu package%s", changes.len, changes.len == 1 ? "" : "s");
    }
    string_array_free(&changes);
    registry_resolution_free(&resolution);
    string_free(&err);
    cast_cmd_free_cwd_manifest(&cwd, &manifest, &manifest_path);
    return ok;
}
