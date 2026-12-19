#include "builder.h"
#include "depfile.h"
#include "fs.h"
#include "sources.h"
#include "colors.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <stdint.h>
#include <ctype.h>
#ifdef _WIN32
#include <windows.h>
#endif

double cast_monotonic_seconds(void) {
#ifdef _WIN32
    LARGE_INTEGER frequency;
    LARGE_INTEGER counter;
    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&counter);
    return (double)counter.QuadPart / (double)frequency.QuadPart;
#else
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (double)now.tv_sec + (double)now.tv_nsec / 1000000000.0;
#endif
}

bool builder_init(Builder *b, const Manifest *manifest, const char *project_dir, bool release, bool verbose, size_t jobs, const ResolvedDependencies *dependencies, String *out_error) {
    b->manifest = manifest;
    b->project_dir = project_dir;
    b->release = release;
    b->verbose = verbose;
    b->jobs = jobs > 0 ? jobs : process_default_jobs();
    b->dependencies = dependencies;
    b->report_finished = true;
    b->show_path = true;
    b->elapsed_before = 0;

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

static uint64_t fingerprint_hash(uint64_t hash, const char *text) {
    const unsigned char *p = (const unsigned char *)text;
    while (*p) {
        hash ^= (uint64_t)*p++;
        hash *= 1099511628211ULL;
    }
    hash ^= 0xffULL;
    hash *= 1099511628211ULL;
    return hash;
}

static uint64_t fingerprint_hash_array(uint64_t hash, const Array *arr) {
    for (size_t i = 0; i < arr->len; i++) {
        hash = fingerprint_hash(hash, (const char *)array_get(arr, i));
    }
    return hash;
}

static bool compute_fingerprint(const Builder *b, const Array *sources, String *out_fingerprint, String *out_error) {
    String manifest_path = string_create(NULL);
    fs_path_join(b->project_dir, "Cast.toml", &manifest_path);
    String manifest_content = string_create(NULL);
    if (fs_exists(manifest_path.data) && !fs_read_file(manifest_path.data, &manifest_content)) {
        string_append_fmt(out_error, "could not read manifest `%s` for build fingerprint", manifest_path.data);
        string_free(&manifest_path);
        string_free(&manifest_content);
        return false;
    }
    /* A recipe dependency checkout has no Cast.toml. Its recipe
     * fields are hashed below through flags, sources, exclude,
     * include dirs, libs, and pkg_config. */
    string_free(&manifest_path);

    const Manifest *m = b->manifest;
    const ProfileConfig *profile = b->release ? &m->profile_release : &m->profile_debug;

    uint64_t hash = 1469598103934665603ULL;
    hash = fingerprint_hash(hash, "cast-fingerprint-v1");
    hash = fingerprint_hash(hash, manifest_content.data);
    string_free(&manifest_content);
    hash = fingerprint_hash(hash, b->compiler.path.data);
    hash = fingerprint_hash_array(hash, &b->compiler.prefix_args);

    int64_t compiler_mtime = 0;
    if (fs_get_mtime_ns(b->compiler.path.data, &compiler_mtime)) {
        String mtime_text = string_create(NULL);
        string_append_fmt(&mtime_text, "%lld", (long long)compiler_mtime);
        hash = fingerprint_hash(hash, mtime_text.data);
        string_free(&mtime_text);
    }

    hash = fingerprint_hash(hash, b->release ? "release" : "debug");
    hash = fingerprint_hash(hash, m->package.name.data);
    hash = fingerprint_hash(hash, m->package.lang.data);
    hash = fingerprint_hash(hash, m->package.edition.data);
    hash = fingerprint_hash(hash, m->package.target_type.data);
    hash = fingerprint_hash(hash, m->build.compiler.data);
    hash = fingerprint_hash(hash, m->build.src_dir.data);
    hash = fingerprint_hash(hash, m->build.target_dir.data);
    hash = fingerprint_hash_array(hash, &m->build.flags);
    hash = fingerprint_hash_array(hash, &m->build.cflags);
    hash = fingerprint_hash_array(hash, &m->build.cxxflags);
    hash = fingerprint_hash_array(hash, &m->build.ldflags);
    hash = fingerprint_hash_array(hash, &m->build.include_dirs);
    hash = fingerprint_hash_array(hash, &m->build.libs);
    hash = fingerprint_hash_array(hash, &m->build.sources);
    hash = fingerprint_hash_array(hash, &m->build.exclude);
    hash = fingerprint_hash_array(hash, &m->build.extra_sources);
    hash = fingerprint_hash(hash, m->build.generate_file.data);
    hash = fingerprint_hash_array(hash, &m->build.generate_lines);
    hash = fingerprint_hash_array(hash, &m->build.defines);
    hash = fingerprint_hash_array(hash, &m->build.public_defines);
    hash = fingerprint_hash(hash, m->build.subsystem.data);
    hash = fingerprint_hash_array(hash, &m->build.resources);
    hash = fingerprint_hash_array(hash, sources);

    String profile_text = string_create(NULL);
    string_append_fmt(&profile_text, "%d/%d", profile->opt_level, profile->debug_info ? 1 : 0);
    hash = fingerprint_hash(hash, profile_text.data);
    string_free(&profile_text);
    hash = fingerprint_hash_array(hash, &profile->flags);
    /* A ${CAST_GIT_HEAD} token expands to the current commit, so
     * the fingerprint must move when the commit does. */
    {
        const Array *token_arrays[] = { &m->build.flags, &m->build.cflags, &m->build.cxxflags,
                                        &m->build.defines, &m->build.public_defines, &profile->flags };
        bool uses_token = false;
        for (size_t a = 0; a < sizeof(token_arrays) / sizeof(token_arrays[0]) && !uses_token; a++) {
            for (size_t i = 0; i < token_arrays[a]->len; i++) {
                if (strstr((const char *)array_get(token_arrays[a], i), "${CAST_GIT_HEAD}")) {
                    uses_token = true;
                    break;
                }
            }
        }
        if (uses_token) {
            String commit = string_create(NULL);
            compiler_build_commit(b->project_dir, &commit);
            hash = fingerprint_hash(hash, commit.data);
            string_free(&commit);
        }
    }
    hash = fingerprint_hash_array(hash, &profile->ldflags);
    hash = fingerprint_hash_array(hash, &m->build.pkg_config);
    if (b->dependencies) {
        hash = fingerprint_hash(hash, b->dependencies->fingerprint_input.data);
        hash = fingerprint_hash_array(hash, &b->dependencies->include_dirs);
        hash = fingerprint_hash_array(hash, &b->dependencies->compile_flags);
        hash = fingerprint_hash_array(hash, &b->dependencies->link_args);
        hash = fingerprint_hash(hash, b->dependencies->subsystem.data);
        hash = fingerprint_hash_array(hash, &b->dependencies->resources);
    }

    string_clear(out_fingerprint);
    string_append_fmt(out_fingerprint, "%016llx", (unsigned long long)hash);
    return true;
}


static bool is_recompile_needed(const char *src, const char *obj, const char *depfile, bool force) {
    if (force) return true;
    if (!fs_exists(obj)) return true;
    if (!fs_exists(depfile)) return true;

    int64_t obj_mtime = 0;
    if (!fs_get_mtime_ns(obj, &obj_mtime)) return true;

    int64_t src_mtime = 0;
    if (!fs_get_mtime_ns(src, &src_mtime)) return true;
    if (src_mtime > obj_mtime) return true;

    Array deps = string_array_create();
    if (!cast_depfile_parse_file(depfile, &deps)) {
        string_array_free(&deps);
        return true;
    }

    bool needed = false;
    for (size_t i = 0; i < deps.len; i++) {
        const char *dep = (const char *)array_get(&deps, i);
        int64_t dep_mtime = 0;
        if (!fs_get_mtime_ns(dep, &dep_mtime) || dep_mtime > obj_mtime) {
            needed = true;
            break;
        }
    }
    string_array_free(&deps);
    return needed;
}

/* Object name from the project-relative source path plus a short
 * hash of that path, so a/b_c.c and a_b/c.c cannot collide and
 * sources outside src_dir still get a stable name. */
static String object_name_for(const char *project_dir, const char *src_path) {
    const char *rel = src_path;
    size_t project_len = strlen(project_dir);
    if (strncmp(src_path, project_dir, project_len) == 0) {
        rel = src_path + project_len;
        while (*rel == '/' || *rel == '\\') rel++;
    }
    String normalized = string_create(rel);
    string_replace_char(&normalized, '\\', '/');
    uint32_t hash = 2166136261u;
    for (size_t i = 0; i < normalized.len; i++) {
        hash ^= (uint32_t)(unsigned char)normalized.data[i];
        hash *= 16777619u;
    }
    String out = string_clone(&normalized);
    string_replace_char(&out, '/', '_');
    string_append_fmt(&out, "-%08x.o", hash);
    string_free(&normalized);
    return out;
}

/* Write the recipe generated file into target/<profile>/generated.
 * Lines are opaque; the generated directory is on the include path. */
static bool write_generated_file(const Builder *b, String *out_error) {
    if (b->manifest->build.generate_file.len == 0) return true;
    String dir = string_create(NULL);
    fs_path_join(b->project_dir, b->manifest->build.target_dir.data, &dir);
    String profile_dir = string_create(NULL);
    fs_path_join(dir.data, b->release ? "release" : "debug", &profile_dir);
    String generated_dir = string_create(NULL);
    fs_path_join(profile_dir.data, "generated", &generated_dir);
    String path = string_create(NULL);
    fs_path_join(generated_dir.data, b->manifest->build.generate_file.data, &path);
    String parent = string_clone(&path);
    char *slash = strrchr(parent.data, '/');
    char *backslash = strrchr(parent.data, '\\');
    if (backslash && (!slash || backslash > slash)) slash = backslash;
    if (slash) *slash = '\0';
    String reason = string_create(NULL);
    bool dir_ok = fs_mkdir_p_error(parent.data, &reason);
    bool ok = dir_ok;
    if (!ok) string_append_fmt(out_error, "could not create generated directory %s", reason.data);
    string_free(&reason);
    if (ok) {
        String content = string_create(NULL);
        for (size_t i = 0; i < b->manifest->build.generate_lines.len; i++) {
            string_append_str(&content, (const char *)array_get(&b->manifest->build.generate_lines, i));
            string_append_char(&content, '\n');
        }
        String existing = string_create(NULL);
        bool same = fs_read_file(path.data, &existing) && string_equals(&existing, content.data);
        string_free(&existing);
        /* Rewriting an unchanged generated file would bump its mtime
         * and recompile every dependent on every build. */
        ok = same || fs_write_file(path.data, content.data);
        string_free(&content);
    }
    if (!ok && dir_ok) {
        string_append_fmt(out_error, "could not write generated file `%s`", path.data);
    }
    string_free(&dir);
    string_free(&profile_dir);
    string_free(&generated_dir);
    string_free(&path);
    string_free(&parent);
    return ok;
}

/* Windows resources declared by this package or propagated from a
 * dependency compile with windres into the final executable. On
 * other platforms they are skipped with a plain note. Returns false
 * on error; out_objects gains compiled resource objects and
 * out_recompiled reports whether any resource recompiled. */
static bool compile_resources(const Builder *b, const char *deps_dir, Array *out_objects, bool *out_recompiled, String *out_error) {
    *out_recompiled = false;
    Array resources = string_array_create();
    for (size_t i = 0; i < b->manifest->build.resources.len; i++) {
        String path = string_create(NULL);
        const char *resource = string_array_get(&b->manifest->build.resources, i);
        fs_path_join(b->project_dir, resource, &path);
        if (!fs_is_file(path.data)) {
            string_append_fmt(out_error, "resource file `%s` does not exist", resource);
            string_free(&path);
            string_array_free(&resources);
            return false;
        }
        if (!string_array_contains(&resources, path.data)) string_array_push(&resources, path.data);
        string_free(&path);
    }
    if (b->dependencies) {
        for (size_t i = 0; i < b->dependencies->resources.len; i++) {
            const char *path = (const char *)array_get(&b->dependencies->resources, i);
            if (!string_array_contains(&resources, path)) string_array_push(&resources, path);
        }
    }
    if (resources.len == 0) {
        string_array_free(&resources);
        return true;
    }
#if !defined(_WIN32)
    (void)deps_dir;
    (void)out_objects;
    print_note("ignoring %zu Windows resource file(s) on %s", resources.len, recipe_platform_name(recipe_current_platform()));
    string_array_free(&resources);
    return true;
#else
    String windres = string_create(NULL);
    if (!fs_which("windres", &windres)) {
        string_append_str(out_error, "`windres` not found on PATH but this build declares Windows resources; install the MinGW binutils tools");
        string_free(&windres);
        string_array_free(&resources);
        return false;
    }
    for (size_t i = 0; i < resources.len; i++) {
        const char *resource = (const char *)array_get(&resources, i);
        String obj_name = object_name_for(b->project_dir, resource);
        String obj_path = string_create(NULL);
        fs_path_join(deps_dir, obj_name.data, &obj_path);
        string_free(&obj_name);
        int64_t resource_mtime = 0;
        int64_t obj_mtime = 0;
        bool fresh = fs_get_mtime_ns(resource, &resource_mtime) &&
                     fs_get_mtime_ns(obj_path.data, &obj_mtime) && obj_mtime > resource_mtime;
        if (!fresh) {
            Array args = string_array_create();
            /* Relative files referenced from the .rc, like a manifest
             * or icon, resolve against the .rc own directory, which
             * for a propagated dependency resource is not the
             * consumer project directory. */
            String resource_dir = string_create(resource);
            char *slash = strrchr(resource_dir.data, '/');
            char *backslash = strrchr(resource_dir.data, '\\');
            char *sep = slash > backslash ? slash : backslash;
            if (sep) {
                *sep = '\0';
                resource_dir.len = (size_t)(sep - resource_dir.data);
            } else {
                string_clear(&resource_dir);
                string_append_str(&resource_dir, ".");
            }
            String rel_dir = string_create(NULL);
            fs_path_relative_to_cwd(resource_dir.data, &rel_dir);
            String resource_inc = string_create(NULL);
            string_append_fmt(&resource_inc, "-I%s", rel_dir.data);
            string_array_push(&args, resource_inc.data);
            string_free(&resource_dir);
            string_free(&rel_dir);
            string_free(&resource_inc);
            for (size_t j = 0; j < b->manifest->build.include_dirs.len; j++) {
                const char *inc = (const char *)array_get(&b->manifest->build.include_dirs, j);
                String full_inc = string_create(NULL);
                if (fs_path_is_absolute(inc)) string_append_str(&full_inc, inc);
                else fs_path_join(b->project_dir, inc, &full_inc);
                String rel_inc = string_create(NULL);
                fs_path_relative_to_cwd(full_inc.data, &rel_inc);
                String inc_flag = string_create(NULL);
                string_append_fmt(&inc_flag, "-I%s", rel_inc.data);
                string_array_push(&args, inc_flag.data);
                string_free(&full_inc);
                string_free(&rel_inc);
                string_free(&inc_flag);
            }
            if (b->dependencies) {
                for (size_t j = 0; j < b->dependencies->include_dirs.len; j++) {
                    String rel_inc = string_create(NULL);
                    fs_path_relative_to_cwd((const char *)array_get(&b->dependencies->include_dirs, j), &rel_inc);
                    String inc_flag = string_create(NULL);
                    string_append_fmt(&inc_flag, "-I%s", rel_inc.data);
                    string_array_push(&args, inc_flag.data);
                    string_free(&rel_inc);
                    string_free(&inc_flag);
                }
            }
            String rel_resource = string_create(NULL);
            fs_path_relative_to_cwd(resource, &rel_resource);
            string_array_push(&args, rel_resource.data);
            string_free(&rel_resource);
            string_array_push(&args, "-O");
            string_array_push(&args, "coff");
            string_array_push(&args, "-o");
            String rel_obj = string_create(NULL);
            fs_path_relative_to_cwd(obj_path.data, &rel_obj);
            string_array_push(&args, rel_obj.data);
            string_free(&rel_obj);
            if (b->verbose) {
                String formatted = process_format_cmd(windres.data, &args);
                print_status("Running", COLOR_BOLD_GREEN, "`%s`", formatted.data);
                string_free(&formatted);
            }
            ProcessResult res = process_run(windres.data, &args);
            string_array_free(&args);
            if (res.exit_code != 0) {
                if (res.stderr_buf.len > 0) fprintf(stderr, "%s\n", res.stderr_buf.data);
                string_append_fmt(out_error, "could not compile resource `%s` with windres", resource);
                process_result_free(&res);
                string_free(&obj_path);
                string_free(&windres);
                string_array_free(&resources);
                return false;
            }
            process_result_free(&res);
            *out_recompiled = true;
        }
        string_array_push(out_objects, obj_path.data);
        string_free(&obj_path);
    }
    string_free(&windres);
    string_array_free(&resources);
    return true;
#endif
}

static void print_compiling(const Builder *b, bool *printed) {
    if (*printed) return;
    *printed = true;
    if (b->show_path) {
        print_status("Compiling", COLOR_BOLD_GREEN, "%s v%s (%s)",
                     b->manifest->package.name.data,
                     b->manifest->package.version.data,
                     b->project_dir);
    } else {
        print_status("Compiling", COLOR_BOLD_GREEN, "%s v%s",
                     b->manifest->package.name.data,
                     b->manifest->package.version.data);
    }
}

static const char *profile_info(bool release) {
    return release ? "`release` profile [optimized]" : "`dev` profile [unoptimized + debuginfo]";
}

static bool builder_build_locked(const Builder *b, BuildResult *out_res, String *out_error) {
    double start_time = cast_monotonic_seconds();
    const char *mode_str = b->release ? "release" : "debug";

    bool compiling_printed = false;

    const char *target = b->manifest->build.target_dir.data;
    if (!target || *target == '\0' || strcmp(target, ".") == 0 ||
        strcmp(target, "/") == 0 || strstr(target, "..") != NULL ||
        target[0] == '/' || target[0] == '\\') {
        string_append_fmt(out_error, "invalid or unsafe target directory `%s`", target ? target : "");
        return false;
    }

    String target_dir = string_create(NULL);
    fs_path_join(b->project_dir, target, &target_dir);

    String out_dir = string_create(NULL);
    fs_path_join(target_dir.data, mode_str, &out_dir);

    String deps_dir = string_create(NULL);
    fs_path_join(out_dir.data, "deps", &deps_dir);

    String reason = string_create(NULL);
    if (!fs_mkdir_p_error(deps_dir.data, &reason)) {
        string_append_fmt(out_error, "failed to create build dir %s", reason.data);
        string_free(&reason);
        string_free(&target_dir);
        string_free(&out_dir);
        string_free(&deps_dir);
        return false;
    }
    string_free(&reason);

    if (!write_generated_file(b, out_error)) {
        string_free(&target_dir);
        string_free(&out_dir);
        string_free(&deps_dir);
        return false;
    }

    Array sources;
    if (!sources_resolve(b->manifest, b->project_dir, b->release, &sources, out_error)) {
        string_array_free(&sources);
        string_free(&target_dir);
        string_free(&out_dir);
        string_free(&deps_dir);
        return false;
    }

    String fingerprint = string_create(NULL);
    if (!compute_fingerprint(b, &sources, &fingerprint, out_error)) {
        string_free(&fingerprint);
        string_free(&target_dir);
        string_free(&out_dir);
        string_free(&deps_dir);
        string_array_free(&sources);
        return false;
    }

    String fingerprint_path = string_create(NULL);
    fs_path_join(out_dir.data, ".cast-fingerprint", &fingerprint_path);
    String stored_fingerprint = string_create(NULL);
    bool fingerprint_matches = false;
    if (fs_read_file(fingerprint_path.data, &stored_fingerprint)) {
        string_trim(&stored_fingerprint);
        fingerprint_matches = string_equals(&stored_fingerprint, fingerprint.data);
    }
    string_free(&stored_fingerprint);
    bool force_recompile = !fingerprint_matches;

    Array objects = string_array_create();
    size_t compiled_count = 0;

    typedef struct {
        String src;
        String obj;
        String depfile;
    } CompileTask;
    CompileTask *tasks = calloc(sources.len, sizeof(CompileTask));
    size_t task_count = 0;

    for (size_t i = 0; i < sources.len; i++) {
        const char *src_path = (const char *)array_get(&sources, i);

        String obj_name = object_name_for(b->project_dir, src_path);

        String obj_path = string_create(NULL);
        fs_path_join(deps_dir.data, obj_name.data, &obj_path);

        String depfile_name = string_create(obj_name.data);
        string_append_str(&depfile_name, ".d");
        String depfile_path = string_create(NULL);
        fs_path_join(deps_dir.data, depfile_name.data, &depfile_path);
        string_free(&depfile_name);
        string_free(&obj_name);

        string_array_push(&objects, obj_path.data);

        if (is_recompile_needed(src_path, obj_path.data, depfile_path.data, force_recompile)) {
            tasks[task_count].src = string_create(src_path);
            tasks[task_count].obj = string_clone(&obj_path);
            tasks[task_count].depfile = string_clone(&depfile_path);
            task_count++;
        }

        string_free(&obj_path);
        string_free(&depfile_path);
    }

    if (task_count > 0) {
        print_compiling(b, &compiling_printed);
        ProcessJob *jobs = calloc(task_count, sizeof(ProcessJob));
        for (size_t i = 0; i < task_count; i++) {
            Array args = compiler_compile_args(&b->compiler, b->manifest, b->project_dir, tasks[i].src.data, tasks[i].obj.data, tasks[i].depfile.data, b->release, b->dependencies ? &b->dependencies->include_dirs : NULL, b->dependencies ? &b->dependencies->compile_flags : NULL);
            if (b->verbose) compiler_print_command(&b->compiler, &args);
            jobs[i] = process_job_create(b->compiler.path.data, &args);
            string_array_free(&args);
        }

        process_run_jobs(jobs, task_count, b->jobs);

        const char *first_failed_src = NULL;
        const char *first_missing_depfile = NULL;
        for (size_t i = 0; i < task_count; i++) {
            if (!jobs[i].finished || jobs[i].result.exit_code != 0) {
                if (jobs[i].result.stderr_buf.len > 0) {
                    fprintf(stderr, "%s\n", jobs[i].result.stderr_buf.data);
                }
                if (!first_failed_src) first_failed_src = tasks[i].src.data;
            } else if (!fs_exists(tasks[i].depfile.data)) {
                if (!first_missing_depfile) first_missing_depfile = tasks[i].depfile.data;
            } else {
                compiled_count++;
            }
        }

        bool compile_failed = first_failed_src != NULL || first_missing_depfile != NULL;
        if (compile_failed) {
            /* Remove partial objects and depfiles from failed or
             * interrupted jobs so the next build cannot trust them. */
            for (size_t i = 0; i < task_count; i++) {
                if (!jobs[i].finished || jobs[i].result.exit_code != 0) {
                    fs_remove_file(tasks[i].obj.data);
                    fs_remove_file(tasks[i].depfile.data);
                }
            }
        }
        if (process_interrupted()) {
            string_append_str(out_error, "interrupted");
        } else if (first_failed_src) {
            string_append_fmt(out_error, "could not compile `%s`", first_failed_src);
        } else if (first_missing_depfile) {
            string_append_fmt(out_error, "compiler did not write depfile `%s`", first_missing_depfile);
        }

        for (size_t i = 0; i < task_count; i++) {
            process_job_free(&jobs[i]);
            string_free(&tasks[i].src);
            string_free(&tasks[i].obj);
            string_free(&tasks[i].depfile);
        }
        free(jobs);
        free(tasks);

        if (compile_failed) {
            string_array_free(&objects);
            string_array_free(&sources);
                string_free(&target_dir);
            string_free(&out_dir);
            string_free(&deps_dir);
            string_free(&fingerprint);
            string_free(&fingerprint_path);
            return false;
        }
    } else {
        free(tasks);
    }

    String bin_name = get_output_name(b->manifest);
    String bin_path = string_create(NULL);
    fs_path_join(out_dir.data, bin_name.data, &bin_path);
    string_free(&bin_name);

    Array resource_objects = string_array_create();
    bool resources_recompiled = false;
    if (strcmp(b->manifest->package.target_type.data, "bin") == 0 &&
        !compile_resources(b, deps_dir.data, &resource_objects, &resources_recompiled, out_error)) {
        string_array_free(&resource_objects);
        string_free(&bin_path);
        string_array_free(&objects);
        string_array_free(&sources);
        string_free(&target_dir);
        string_free(&out_dir);
        string_free(&deps_dir);
        string_free(&fingerprint);
        string_free(&fingerprint_path);
        return false;
    }

    bool bin_relink = (compiled_count > 0 || resources_recompiled || !fs_exists(bin_path.data));
    if (resources_recompiled) print_compiling(b, &compiling_printed);
    if (!bin_relink && b->dependencies) {
        int64_t bin_mtime = 0;
        if (fs_get_mtime_ns(bin_path.data, &bin_mtime)) {
            for (size_t i = 0; i < b->dependencies->link_artifacts.len; i++) {
                int64_t artifact_mtime = 0;
                const char *artifact = (const char *)array_get(&b->dependencies->link_artifacts, i);
                if (!fs_get_mtime_ns(artifact, &artifact_mtime) || artifact_mtime > bin_mtime) {
                    bin_relink = true;
                    break;
                }
            }
        } else {
            bin_relink = true;
        }
    }
    if (bin_relink) {
        print_compiling(b, &compiling_printed);
        Array link_objects = string_array_create();
        for (size_t i = 0; i < objects.len; i++) string_array_push(&link_objects, (const char *)array_get(&objects, i));
        for (size_t i = 0; i < resource_objects.len; i++) string_array_push(&link_objects, (const char *)array_get(&resource_objects, i));
        Array link_args = string_array_create();
        if (b->dependencies) {
            for (size_t i = 0; i < b->dependencies->link_args.len; i++) string_array_push(&link_args, (const char *)array_get(&b->dependencies->link_args, i));
        }
        /* A gui subsystem declared by this package or propagated
         * from a dependency gives a Windows GUI executable with no
         * console window. The consumer manifest stays platform-free. */
        const char *subsystem = b->manifest->build.subsystem.data;
        if (subsystem[0] == 0 && b->dependencies) subsystem = b->dependencies->subsystem.data;
#if defined(_WIN32)
        if (strcmp(subsystem, "gui") == 0 && strcmp(b->manifest->package.target_type.data, "bin") == 0) {
            string_array_push(&link_args, "-mwindows");
        }
#else
        (void)subsystem;
#endif
#if !defined(_WIN32) && !defined(__APPLE__)
        if (strcmp(b->manifest->package.target_type.data, "bin") == 0) {
            string_array_push(&link_args, "-Wl,-rpath,$ORIGIN");
        }
#elif defined(__APPLE__)
        if (strcmp(b->manifest->package.target_type.data, "bin") == 0) {
            string_array_push(&link_args, "-Wl,-rpath,@executable_path");
        }
#endif
        ProcessResult res = compiler_link_binary(&b->compiler, b->manifest, b->project_dir, &link_objects, bin_path.data, b->release, b->verbose, b->dependencies ? &b->dependencies->link_artifacts : NULL, &link_args);
        string_array_free(&link_objects);
        string_array_free(&link_args);
        if (res.exit_code != 0) {
            if (res.stderr_buf.len > 0) {
                fprintf(stderr, "%s\n", res.stderr_buf.data);
            }
            string_append_fmt(out_error, "linking target `%s` failed", bin_path.data);
            process_result_free(&res);
            string_array_free(&resource_objects);
            string_free(&bin_path);
            string_array_free(&objects);
            string_array_free(&sources);
                string_free(&target_dir);
            string_free(&out_dir);
            string_free(&deps_dir);
            string_free(&fingerprint);
            string_free(&fingerprint_path);
            return false;
        }
        process_result_free(&res);
    }

    string_array_free(&resource_objects);

    /* Shared libraries from dependencies sit next to the executable:
     * Windows searches the executable directory, and $ORIGIN rpath
     * covers Linux. Copy when missing or older than the artifact. */
    if (strcmp(b->manifest->package.target_type.data, "bin") == 0 && b->dependencies) {
        for (size_t i = 0; i < b->dependencies->link_artifacts.len; i++) {
            const char *artifact = (const char *)array_get(&b->dependencies->link_artifacts, i);
            String ext = string_create(NULL);
            fs_path_extension(artifact, &ext);
            bool shared = strcmp(ext.data, "dll") == 0 || strcmp(ext.data, "so") == 0 || strcmp(ext.data, "dylib") == 0;
            string_free(&ext);
            if (!shared) continue;
            String base = string_create(NULL);
            fs_path_basename(artifact, &base);
            String dest = string_create(NULL);
            fs_path_join(out_dir.data, base.data, &dest);
            string_free(&base);
            int64_t artifact_mtime = 0;
            int64_t dest_mtime = 0;
            bool fresh = fs_get_mtime_ns(artifact, &artifact_mtime) &&
                         fs_get_mtime_ns(dest.data, &dest_mtime) && dest_mtime >= artifact_mtime;
            if (!fresh && strcmp(artifact, dest.data) != 0 && !fs_copy_file(artifact, dest.data)) {
                string_append_fmt(out_error, "could not copy shared library `%s` next to the executable", artifact);
                string_free(&dest);
                string_free(&bin_path);
                string_array_free(&objects);
                string_array_free(&sources);
                string_free(&target_dir);
                string_free(&out_dir);
                string_free(&deps_dir);
                string_free(&fingerprint);
                string_free(&fingerprint_path);
                return false;
            }
            string_free(&dest);
        }
    }

    String fingerprint_content = string_create(fingerprint.data);
    string_append_char(&fingerprint_content, '\n');
    if (!fs_write_file(fingerprint_path.data, fingerprint_content.data)) {
        string_append_fmt(out_error, "failed to write build fingerprint `%s`", fingerprint_path.data);
        string_free(&fingerprint_content);
        string_free(&bin_path);
        string_array_free(&objects);
        string_array_free(&sources);
        string_free(&target_dir);
        string_free(&out_dir);
        string_free(&deps_dir);
        string_free(&fingerprint);
        string_free(&fingerprint_path);
        return false;
    }
    string_free(&fingerprint_content);

    double elapsed = b->elapsed_before + cast_monotonic_seconds() - start_time;
    if (b->report_finished) {
        print_status("Finished", COLOR_BOLD_GREEN, "%s target(s) in %.2fs", profile_info(b->release), elapsed);
    }

    out_res->target_path = bin_path;
    out_res->compiled_count = compiled_count;
    out_res->total_count = sources.len;

    string_array_free(&objects);
    string_array_free(&sources);
    string_free(&target_dir);
    string_free(&out_dir);
    string_free(&deps_dir);
    string_free(&fingerprint);
    string_free(&fingerprint_path);

    return true;
}

bool builder_check(const Builder *b, String *out_error) {
    double start_time = cast_monotonic_seconds();

    print_status("Checking", COLOR_BOLD_GREEN, "%s v%s (%s)",
                 b->manifest->package.name.data,
                 b->manifest->package.version.data,
                 b->project_dir);

    if (!write_generated_file(b, out_error)) return false;

    Array sources;
    if (!sources_resolve(b->manifest, b->project_dir, b->release, &sources, out_error)) {
        string_array_free(&sources);
        return false;
    }

    ProcessJob *jobs = calloc(sources.len, sizeof(ProcessJob));
    for (size_t i = 0; i < sources.len; i++) {
        const char *src = (const char *)array_get(&sources, i);
        Array args = compiler_check_args(&b->compiler, b->manifest, b->project_dir, src, b->release, b->dependencies ? &b->dependencies->include_dirs : NULL, b->dependencies ? &b->dependencies->compile_flags : NULL);
        if (b->verbose) compiler_print_command(&b->compiler, &args);
        jobs[i] = process_job_create(b->compiler.path.data, &args);
        string_array_free(&args);
    }

    process_run_jobs(jobs, sources.len, b->jobs);

    const char *first_failed_src = NULL;
    for (size_t i = 0; i < sources.len; i++) {
        if (!jobs[i].finished || jobs[i].result.exit_code != 0) {
            if (jobs[i].result.stderr_buf.len > 0) {
                fprintf(stderr, "%s\n", jobs[i].result.stderr_buf.data);
            }
            if (!first_failed_src) first_failed_src = (const char *)array_get(&sources, i);
        }
        process_job_free(&jobs[i]);
    }
    free(jobs);

    if (process_interrupted()) {
        string_append_str(out_error, "interrupted");
        string_array_free(&sources);
        return false;
    }
    if (first_failed_src) {
        string_append_fmt(out_error, "checking `%s` failed", first_failed_src);
        string_array_free(&sources);
        return false;
    }

    double elapsed = b->elapsed_before + cast_monotonic_seconds() - start_time;
    print_status("Finished", COLOR_BOLD_GREEN, "%s target(s) in %.2fs", profile_info(b->release), elapsed);

    string_array_free(&sources);
    return true;
}

/* One build at a time per output directory, across processes. Two
 * Cast runs building the same project or the same cached dependency
 * checkout would otherwise race on objects, depfiles, the generated
 * file, and the fingerprint. The second build waits, then sees the
 * first build's fresh objects and does no redundant work. */
bool builder_build(const Builder *b, BuildResult *out_res, String *out_error) {
    const char *target = b->manifest->build.target_dir.data;
    if (!target || target[0] == '\0' || strcmp(target, ".") == 0 ||
        strcmp(target, "/") == 0 || strstr(target, "..") != NULL ||
        target[0] == '/' || target[0] == '\\') {
        return builder_build_locked(b, out_res, out_error);
    }
    String target_dir = string_create(NULL);
    fs_path_join(b->project_dir, target, &target_dir);
    String out_dir = string_create(NULL);
    fs_path_join(target_dir.data, b->release ? "release" : "debug", &out_dir);
    string_free(&target_dir);
    String reason = string_create(NULL);
    if (!fs_mkdir_p_error(out_dir.data, &reason)) {
        string_append_fmt(out_error, "failed to create build dir %s", reason.data);
        string_free(&reason);
        string_free(&out_dir);
        return false;
    }
    string_free(&reason);
    String lock_path = string_create(NULL);
    fs_path_join(out_dir.data, ".cast-build.lock", &lock_path);
    string_free(&out_dir);
    FsLock lock;
    if (!fs_lock_acquire(lock_path.data, &lock, out_error)) {
        string_free(&lock_path);
        return false;
    }
    string_free(&lock_path);
    bool ok = builder_build_locked(b, out_res, out_error);
    fs_lock_release(&lock);
    return ok;
}
