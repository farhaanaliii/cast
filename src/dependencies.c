#include "dependencies.h"
#include "builder.h"
#include "fs.h"
#include "process.h"
#include "registry.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

static void resolved_init(ResolvedDependencies *resolved) {
    resolved->include_dirs = string_array_create();
    resolved->link_artifacts = string_array_create();
    resolved->compile_flags = string_array_create();
    resolved->link_args = string_array_create();
    resolved->subsystem = string_create(NULL);
    resolved->resources = string_array_create();
    resolved->fingerprint_input = string_create(NULL);
}

void dependencies_free(ResolvedDependencies *resolved) {
    string_array_free(&resolved->include_dirs);
    string_array_free(&resolved->link_artifacts);
    string_array_free(&resolved->compile_flags);
    string_array_free(&resolved->link_args);
    string_free(&resolved->subsystem);
    string_array_free(&resolved->resources);
    string_free(&resolved->fingerprint_input);
}

static void merge_unique(Array *dst, const Array *src) {
    for (size_t i = 0; i < src->len; i++) {
        const char *value = (const char *)array_get(src, i);
        if (!string_array_contains(dst, value)) {
            string_array_push(dst, value);
        }
    }
}

static void merge_all(Array *dst, const Array *src) {
    for (size_t i = 0; i < src->len; i++) {
        string_array_push(dst, (const char *)array_get(src, i));
    }
}

/* Duplicate -l flags keep their last position: a later position
 * still satisfies every earlier dependent on the link line. */
static void dedup_link_args(Array *args) {
    for (size_t i = 0; i < args->len; i++) {
        const char *value = (const char *)array_get(args, i);
        if (strncmp(value, "-l", 2) != 0) continue;
        for (size_t j = i + 1; j < args->len; j++) {
            if (strcmp(value, (const char *)array_get(args, j)) == 0) {
                free(array_get(args, i));
                for (size_t k = i + 1; k < args->len; k++) {
                    args->items[k - 1] = args->items[k];
                }
                args->len--;
                i--;
                break;
            }
        }
    }
}

static void merge_resolved(ResolvedDependencies *dst, const ResolvedDependencies *src) {
    merge_unique(&dst->include_dirs, &src->include_dirs);
    merge_all(&dst->link_artifacts, &src->link_artifacts);
    merge_unique(&dst->compile_flags, &src->compile_flags);
    merge_all(&dst->link_args, &src->link_args);
    dedup_link_args(&dst->link_args);
    if (src->subsystem.len > 0 && (dst->subsystem.len == 0 || strcmp(src->subsystem.data, "gui") == 0)) {
        string_free(&dst->subsystem);
        dst->subsystem = string_clone(&src->subsystem);
    }
    merge_unique(&dst->resources, &src->resources);
    string_append_str(&dst->fingerprint_input, src->fingerprint_input.data);
    string_append_char(&dst->fingerprint_input, '\n');
}

static bool valid_pkg_config_name(const char *name) {
    if (!name || name[0] == '\0') return false;
    for (const char *p = name; *p; p++) {
        if (!isalnum((unsigned char)*p) && *p != '.' && *p != '_' && *p != '+' && *p != '-') return false;
    }
    return true;
}

static void split_flags(const char *text, Array *out_flags) {
    String token = string_create(NULL);
    char quote = '\0';
    for (const char *p = text; *p; p++) {
        if (quote != '\0') {
            if (*p == quote) {
                quote = '\0';
            } else if (*p == '\\' && p[1] != '\0') {
                string_append_char(&token, p[1]);
                p++;
            } else {
                string_append_char(&token, *p);
            }
        } else if (*p == '"' || *p == '\'') {
            quote = *p;
        } else if (*p == '\\' && p[1] != '\0') {
            string_append_char(&token, p[1]);
            p++;
        } else if (isspace((unsigned char)*p)) {
            if (token.len > 0) {
                string_array_push(out_flags, token.data);
                string_clear(&token);
            }
        } else {
            string_append_char(&token, *p);
        }
    }
    if (token.len > 0) string_array_push(out_flags, token.data);
    string_free(&token);
}

/* Split a pkg_config entry into package name and optional install
 * hint: "gtk4|install with: sudo apt install libgtk-4-dev". */
static void pkg_config_entry_parts(const char *entry, String *out_name, String *out_hint) {
    const char *bar = strchr(entry, '|');
    if (bar) {
        *out_name = string_create(NULL);
        string_append_fmt(out_name, "%.*s", (int)(bar - entry), entry);
        *out_hint = string_create(bar + 1);
    } else {
        *out_name = string_create(entry);
        *out_hint = string_create(NULL);
    }
}

static bool resolve_pkg_config(const Manifest *manifest, ResolvedDependencies *out, String *out_error) {
    if (manifest->build.pkg_config.len == 0) return true;

    Array names = string_array_create();
    Array hints = string_array_create();
    for (size_t i = 0; i < manifest->build.pkg_config.len; i++) {
        const char *entry = (const char *)array_get(&manifest->build.pkg_config, i);
        String name, hint;
        pkg_config_entry_parts(entry, &name, &hint);
        if (!valid_pkg_config_name(name.data)) {
            string_append_fmt(out_error, "invalid pkg_config package name `%s` in Cast.toml", entry);
            string_free(&name);
            string_free(&hint);
            string_array_free(&names);
            string_array_free(&hints);
            return false;
        }
        string_array_push(&names, name.data);
        string_array_push(&hints, hint.data);
        string_free(&name);
        string_free(&hint);
    }

    String pkg_config_path = string_create(NULL);
    if (!fs_which("pkg-config", &pkg_config_path)) {
        string_append_str(out_error, "`pkg-config` not found on PATH but Cast.toml lists pkg_config packages");
        for (size_t i = 0; i < names.len; i++) {
            const char *hint = string_array_get(&hints, i);
            if (hint[0] != 0) {
                string_append_fmt(out_error, "\n  `%s`: %s", string_array_get(&names, i), hint);
            }
        }
        string_free(&pkg_config_path);
        string_array_free(&names);
        string_array_free(&hints);
        return false;
    }

    const char *modes[] = { "--cflags", "--libs" };
    for (size_t mode = 0; mode < 2; mode++) {
        Array args = string_array_create();
        string_array_push(&args, modes[mode]);
        for (size_t i = 0; i < names.len; i++) {
            string_array_push(&args, string_array_get(&names, i));
        }
        ProcessResult res = process_run(pkg_config_path.data, &args);
        string_array_free(&args);
        if (res.exit_code != 0) {
            process_result_free(&res);
            /* Name each missing package with its install hint. */
            bool named = false;
            for (size_t i = 0; i < names.len; i++) {
                Array exists_args = string_array_create();
                string_array_push(&exists_args, "--exists");
                string_array_push(&exists_args, string_array_get(&names, i));
                ProcessResult exists = process_run(pkg_config_path.data, &exists_args);
                string_array_free(&exists_args);
                bool missing = exists.exit_code != 0;
                process_result_free(&exists);
                if (!missing) continue;
                if (!named) {
                    string_append_str(out_error, "pkg-config package not found:");
                    named = true;
                }
                const char *hint = string_array_get(&hints, i);
                bool has_hint = hint[0] != 0;
                string_append_fmt(out_error, "\n  `%s`%s%s", string_array_get(&names, i),
                                  has_hint ? " - " : "", has_hint ? hint : "");
            }
            if (!named) {
                string_append_fmt(out_error, "pkg-config %s failed for package `%s`", modes[mode], string_array_get(&names, 0));
            }
            string_free(&pkg_config_path);
            string_array_free(&names);
            string_array_free(&hints);
            return false;
        }
        split_flags(res.stdout_buf.data, mode == 0 ? &out->compile_flags : &out->link_args);
        string_append_str(&out->fingerprint_input, res.stdout_buf.data);
        string_append_char(&out->fingerprint_input, '\n');
        process_result_free(&res);
    }

    string_free(&pkg_config_path);
    string_array_free(&names);
    string_array_free(&hints);
    return true;
}

typedef struct {
    String canonical_dir;
    ResolvedDependencies exposed;
} BuiltDependency;

typedef struct {
    Array built;
    Array stack_dirs;
    Array stack_names;
    bool release;
    bool verbose;
    size_t jobs;
    bool build_dependencies;
    RegistryResolution *resolution;
} Resolver;

static bool resolve_project(const Manifest *manifest, const char *project_dir, Resolver *resolver, ResolvedDependencies *out, String *out_error);

static bool is_library_target(const char *target_type) {
    return strcmp(target_type, "staticlib") == 0 || strcmp(target_type, "dylib") == 0 ||
           strcmp(target_type, "sharedlib") == 0 || strcmp(target_type, "cdylib") == 0 ||
           strcmp(target_type, "dll") == 0;
}

static bool resolve_dependency_tree(const char *name, const char *canonical_dir, Manifest *dep_manifest,
                                    bool own_manifest, const char *manifest_path, const char *fingerprint_extra,
                                    bool show_path, Resolver *resolver, ResolvedDependencies *out, String *out_error) {
    bool ok = false;
    ResolvedDependencies dep_resolved;
    resolved_init(&dep_resolved);
    ResolvedDependencies exposed;
    resolved_init(&exposed);
    bool pushed = false;

    for (size_t i = 0; i < resolver->stack_dirs.len; i++) {
        const char *stack_dir = (const char *)array_get(&resolver->stack_dirs, i);
        if (strcmp(stack_dir, canonical_dir) == 0) {
            string_append_str(out_error, "dependency cycle detected: ");
            for (size_t j = i; j < resolver->stack_names.len; j++) {
                string_append_fmt(out_error, "%s -> ", string_array_get(&resolver->stack_names, j));
            }
            string_append_str(out_error, name);
            goto done;
        }
    }
    for (size_t i = 0; i < resolver->built.len; i++) {
        const BuiltDependency *built = (const BuiltDependency *)array_get(&resolver->built, i);
        if (string_equals(&built->canonical_dir, canonical_dir)) {
            merge_resolved(out, &built->exposed);
            ok = true;
            goto done;
        }
    }
    if (!is_library_target(dep_manifest->package.target_type.data)) {
        string_append_fmt(out_error, "dependency `%s` has target_type `%s`, expected a library target (staticlib or dylib)",
                          name, dep_manifest->package.target_type.data);
        goto done;
    }

    string_array_push(&resolver->stack_dirs, canonical_dir);
    string_array_push(&resolver->stack_names, name);
    pushed = true;
    if (!resolve_project(dep_manifest, canonical_dir, resolver, &dep_resolved, out_error)) goto done;

    for (size_t i = 0; i < dep_manifest->build.include_dirs.len; i++) {
        const char *inc = (const char *)array_get(&dep_manifest->build.include_dirs, i);
        String inc_dir = string_create(NULL);
        if (fs_path_is_absolute(inc)) {
            string_append_str(&inc_dir, inc);
        } else {
            fs_path_join(canonical_dir, inc, &inc_dir);
        }
        if (fs_is_dir(inc_dir.data) && !string_array_contains(&exposed.include_dirs, inc_dir.data)) {
            string_array_push(&exposed.include_dirs, inc_dir.data);
        }
        string_free(&inc_dir);
    }
    if (dep_manifest->build.generate_file.len > 0) {
        String generated_dir = string_create(NULL);
        fs_path_join(canonical_dir, dep_manifest->build.target_dir.data, &generated_dir);
        String profile_dir = string_create(NULL);
        fs_path_join(generated_dir.data, resolver->release ? "release" : "debug", &profile_dir);
        String include_dir = string_create(NULL);
        fs_path_join(profile_dir.data, "generated", &include_dir);
        if (!string_array_contains(&exposed.include_dirs, include_dir.data)) {
            string_array_push(&exposed.include_dirs, include_dir.data);
        }
        string_free(&generated_dir);
        string_free(&profile_dir);
        string_free(&include_dir);
    }
    merge_unique(&exposed.include_dirs, &dep_resolved.include_dirs);
    for (size_t i = 0; i < dep_manifest->build.public_defines.len; i++) {
        String flag = string_create(NULL);
        string_append_fmt(&flag, "-D%s", string_array_get(&dep_manifest->build.public_defines, i));
        if (!string_array_contains(&exposed.compile_flags, flag.data)) {
            string_array_push(&exposed.compile_flags, flag.data);
        }
        string_free(&flag);
    }
    merge_unique(&exposed.compile_flags, &dep_resolved.compile_flags);

    if (fingerprint_extra && fingerprint_extra[0] != 0) {
        string_append_str(&exposed.fingerprint_input, fingerprint_extra);
        string_append_char(&exposed.fingerprint_input, 10);
    }
    if (manifest_path) {
        String manifest_content = string_create(NULL);
        if (fs_read_file(manifest_path, &manifest_content)) {
            string_append_str(&exposed.fingerprint_input, manifest_content.data);
            string_append_char(&exposed.fingerprint_input, 10);
        }
        string_free(&manifest_content);
    }
    string_append_str(&exposed.fingerprint_input, dep_resolved.fingerprint_input.data);
    string_append_char(&exposed.fingerprint_input, 10);

    if (resolver->build_dependencies) {
        Builder dep_builder;
        String build_error = string_create(NULL);
        if (!builder_init(&dep_builder, dep_manifest, canonical_dir, resolver->release, resolver->verbose, resolver->jobs, &dep_resolved, &build_error)) {
            string_append_fmt(out_error, "dependency `%s`: %s", name, build_error.data);
            string_free(&build_error);
            goto done;
        }
        dep_builder.report_finished = false;
        dep_builder.show_path = show_path;
        BuildResult dep_result;
        bool built_ok = builder_build(&dep_builder, &dep_result, &build_error);
        builder_free(&dep_builder);
        if (!built_ok) {
            string_append_fmt(out_error, "dependency `%s`: %s", name, build_error.data);
            string_free(&build_error);
            goto done;
        }
        string_free(&build_error);
        string_array_push(&exposed.link_artifacts, dep_result.target_path.data);
        if (strcmp(dep_manifest->package.target_type.data, "staticlib") != 0) {
#if !defined(_WIN32)
            /* Runtime search path for the shared library, so the
             * consumer executable runs without LD_LIBRARY_PATH. */
            String artifact_dir = string_clone(&dep_result.target_path);
            char *slash = strrchr(artifact_dir.data, '/');
            if (slash && slash != artifact_dir.data) {
                *slash = '\0';
                String rpath = string_create(NULL);
                string_append_fmt(&rpath, "-Wl,-rpath,%s", artifact_dir.data);
                if (!string_array_contains(&exposed.link_args, rpath.data)) {
                    string_array_push(&exposed.link_args, rpath.data);
                }
                string_free(&rpath);
            }
            string_free(&artifact_dir);
#endif
        }
        string_append_str(&exposed.fingerprint_input, dep_result.target_path.data);
        string_append_char(&exposed.fingerprint_input, 10);
        string_free(&dep_result.target_path);
    }

    merge_all(&exposed.link_artifacts, &dep_resolved.link_artifacts);
    for (size_t i = 0; i < dep_manifest->build.libs.len; i++) {
        const char *lib = (const char *)array_get(&dep_manifest->build.libs, i);
        if (lib[0] == '-') {
            string_array_push(&exposed.link_args, lib);
        } else {
            String lib_flag = string_create(NULL);
            string_append_fmt(&lib_flag, "-l%s", lib);
            string_array_push(&exposed.link_args, lib_flag.data);
            string_free(&lib_flag);
        }
    }
    for (size_t i = 0; i < dep_manifest->build.ldflags.len; i++) {
        string_array_push(&exposed.link_args, (const char *)array_get(&dep_manifest->build.ldflags, i));
    }
    merge_all(&exposed.link_args, &dep_resolved.link_args);
    dedup_link_args(&exposed.link_args);
    if (dep_manifest->build.subsystem.len > 0) {
        string_free(&exposed.subsystem);
        exposed.subsystem = string_clone(&dep_manifest->build.subsystem);
    }
    if (dep_resolved.subsystem.len > 0 &&
        (exposed.subsystem.len == 0 || strcmp(dep_resolved.subsystem.data, "gui") == 0)) {
        string_free(&exposed.subsystem);
        exposed.subsystem = string_clone(&dep_resolved.subsystem);
    }
    for (size_t i = 0; i < dep_manifest->build.resources.len; i++) {
        const char *resource = (const char *)array_get(&dep_manifest->build.resources, i);
        String resource_path = string_create(NULL);
        fs_path_join(canonical_dir, resource, &resource_path);
        if (!fs_is_file(resource_path.data)) {
            string_append_fmt(out_error, "dependency `%s` resource file `%s` does not exist", name, resource);
            string_free(&resource_path);
            goto done;
        }
        if (!string_array_contains(&exposed.resources, resource_path.data)) {
            string_array_push(&exposed.resources, resource_path.data);
        }
        string_free(&resource_path);
    }
    merge_unique(&exposed.resources, &dep_resolved.resources);

    BuiltDependency *built = malloc(sizeof(BuiltDependency));
    built->canonical_dir = string_create(canonical_dir);
    resolved_init(&built->exposed);
    merge_resolved(&built->exposed, &exposed);
    array_push(&resolver->built, built);

    merge_resolved(out, &exposed);
    ok = true;

done:
    if (pushed) {
        free(array_get(&resolver->stack_dirs, resolver->stack_dirs.len - 1));
        resolver->stack_dirs.len--;
        free(array_get(&resolver->stack_names, resolver->stack_names.len - 1));
        resolver->stack_names.len--;
    }
    dependencies_free(&exposed);
    dependencies_free(&dep_resolved);
    if (own_manifest) manifest_free(dep_manifest);
    return ok;
}

static bool resolve_one_dependency(const Dependency *dependency, const char *project_dir, Resolver *resolver, ResolvedDependencies *out, String *out_error) {
    if (dependency->kind != DEP_PATH) {
        PinnedPackage *pinned = registry_find(resolver->resolution, dependency->name.data);
        if (!pinned) {
            string_append_fmt(out_error, "dependency `%s` was not resolved", dependency->name.data);
            return false;
        }
        String canonical_dir = string_create(NULL);
        if (!fs_canonical_path(pinned->checkout_dir.data, &canonical_dir)) {
            string_append_fmt(out_error, "dependency `%s` checkout `%s` does not exist", dependency->name.data, pinned->checkout_dir.data);
            string_free(&canonical_dir);
            return false;
        }
        String manifest_path = string_create(NULL);
        fs_path_join(canonical_dir.data, "Cast.toml", &manifest_path);
        bool ok = resolve_dependency_tree(dependency->name.data, canonical_dir.data, &pinned->manifest, false,
                                          fs_exists(manifest_path.data) ? manifest_path.data : NULL,
                                          pinned->identity.data, false, resolver, out, out_error);
        string_free(&manifest_path);
        string_free(&canonical_dir);
        return ok;
    }

    String dep_dir = string_create(NULL);
    if (fs_path_is_absolute(dependency->path.data)) {
        string_append_str(&dep_dir, dependency->path.data);
    } else {
        fs_path_join(project_dir, dependency->path.data, &dep_dir);
    }
    String canonical_dir = string_create(NULL);
    if (!fs_canonical_path(dep_dir.data, &canonical_dir)) {
        string_append_fmt(out_error, "dependency `%s` path `%s` does not exist", dependency->name.data, dep_dir.data);
        string_free(&dep_dir);
        string_free(&canonical_dir);
        return false;
    }
    string_free(&dep_dir);

    Manifest dep_manifest;
    String dep_manifest_path = string_create(NULL);
    String dep_error = string_create(NULL);
    if (!manifest_load_from_dir(canonical_dir.data, &dep_manifest, &dep_manifest_path, &dep_error)) {
        string_append_fmt(out_error, "dependency `%s`: %s", dependency->name.data, dep_error.data);
        string_free(&canonical_dir);
        string_free(&dep_manifest_path);
        string_free(&dep_error);
        return false;
    }
    string_free(&dep_error);
    if (!string_equals(&dep_manifest.package.name, dependency->name.data)) {
        string_append_fmt(out_error, "dependency name `%s` does not match package name `%s` in `%s`",
                          dependency->name.data, dep_manifest.package.name.data, dep_manifest_path.data);
        manifest_free(&dep_manifest);
        string_free(&canonical_dir);
        string_free(&dep_manifest_path);
        return false;
    }
    bool ok = resolve_dependency_tree(dependency->name.data, canonical_dir.data, &dep_manifest, true,
                                      dep_manifest_path.data, NULL, true, resolver, out, out_error);
    string_free(&canonical_dir);
    string_free(&dep_manifest_path);
    return ok;
}

static bool resolve_project(const Manifest *manifest, const char *project_dir, Resolver *resolver, ResolvedDependencies *out, String *out_error) {
    if (!resolve_pkg_config(manifest, out, out_error)) return false;

    for (size_t i = 0; i < manifest->dependencies.len; i++) {
        const Dependency *dependency = (const Dependency *)array_get(&manifest->dependencies, i);
        if (!resolve_one_dependency(dependency, project_dir, resolver, out, out_error)) {
            return false;
        }
    }
    return true;
}

bool dependencies_resolve(const Manifest *manifest, const char *project_dir, bool release, bool verbose, size_t jobs, bool build_dependencies, bool offline, ResolvedDependencies *out_resolved, String *out_error) {
    resolved_init(out_resolved);

    Resolver resolver;
    resolver.built = array_create(8);
    resolver.stack_dirs = string_array_create();
    resolver.stack_names = string_array_create();
    resolver.release = release;
    resolver.verbose = verbose;
    resolver.jobs = jobs;
    resolver.build_dependencies = build_dependencies;
    resolver.resolution = NULL;

    String canonical_project = string_create(NULL);
    const char *root_dir = project_dir;
    if (fs_canonical_path(project_dir, &canonical_project)) {
        root_dir = canonical_project.data;
        string_array_push(&resolver.stack_dirs, canonical_project.data);
        string_array_push(&resolver.stack_names, manifest->package.name.data);
    }

    RegistryResolution resolution;
    Array changes;
    bool ok = registry_collect(manifest, root_dir, offline, REGISTRY_BUILD, NULL, &resolution, &changes, out_error);
    string_array_free(&changes);
    if (ok) {
        resolver.resolution = &resolution;
        ok = resolve_project(manifest, root_dir, &resolver, out_resolved, out_error);
    }
    registry_resolution_free(&resolution);

    string_free(&canonical_project);
    string_array_free(&resolver.stack_dirs);
    string_array_free(&resolver.stack_names);
    for (size_t i = 0; i < resolver.built.len; i++) {
        BuiltDependency *built = (BuiltDependency *)array_get(&resolver.built, i);
        string_free(&built->canonical_dir);
        dependencies_free(&built->exposed);
        free(built);
    }
    array_free(&resolver.built);

    if (!ok) {
        dependencies_free(out_resolved);
        resolved_init(out_resolved);
    }
    return ok;
}
