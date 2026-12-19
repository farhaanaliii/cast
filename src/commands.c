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
    print_error("%s", err.data);
    string_free(&err);
    return false;
}

bool cast_cmd_load_cwd_manifest(String *cwd, Manifest *manifest, String *manifest_path) {
    *cwd = string_create(NULL);
    fs_get_cwd(cwd);
    *manifest_path = string_create(NULL);
    return cast_cmd_load_manifest(cwd->data, manifest, manifest_path);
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
    String cwd;
    Manifest manifest;
    String manifest_path;
    if (!cast_cmd_load_cwd_manifest(&cwd, &manifest, &manifest_path)) {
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
    String cwd;
    Manifest manifest;
    String manifest_path;
    if (!cast_cmd_load_cwd_manifest(&cwd, &manifest, &manifest_path)) {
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
    String cwd;
    Manifest manifest;
    String manifest_path;
    if (!cast_cmd_load_cwd_manifest(&cwd, &manifest, &manifest_path)) {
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
    String cwd;
    Manifest manifest;
    String manifest_path;
    if (!cast_cmd_load_cwd_manifest(&cwd, &manifest, &manifest_path)) {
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
