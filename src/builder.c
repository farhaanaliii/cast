#include "builder.h"
#include "builder_internal.h"
#include "manifest_internal.h"
#include "fs.h"
#include "sources.h"
#include "colors.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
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
    } else if (cast_is_library_target(target_type)) {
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

static bool target_dir_unsafe(const char *target) {
    return !target || target[0] == '\0' || strcmp(target, ".") == 0 ||
           strcmp(target, "/") == 0 || strstr(target, "..") != NULL ||
           target[0] == '/' || target[0] == '\\';
}

static bool builder_build_locked(const Builder *b, BuildResult *out_res, String *out_error) {
    double start_time = cast_monotonic_seconds();
    const char *mode_str = b->release ? "release" : "debug";

    bool compiling_printed = false;

    const char *target = b->manifest->build.target_dir.data;
    if (target_dir_unsafe(target)) {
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

    if (!cast_builder_write_generated(b, out_error)) {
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
    if (!cast_builder_compute_fingerprint(b, &sources, &fingerprint, out_error)) {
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

        String obj_name = cast_builder_object_name(b->project_dir, src_path);

        String obj_path = string_create(NULL);
        fs_path_join(deps_dir.data, obj_name.data, &obj_path);

        String depfile_name = string_create(obj_name.data);
        string_append_str(&depfile_name, ".d");
        String depfile_path = string_create(NULL);
        fs_path_join(deps_dir.data, depfile_name.data, &depfile_path);
        string_free(&depfile_name);
        string_free(&obj_name);

        string_array_push(&objects, obj_path.data);

        if (cast_builder_recompile_needed(src_path, obj_path.data, depfile_path.data, force_recompile)) {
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
        !cast_builder_compile_resources(b, deps_dir.data, &resource_objects, &resources_recompiled, out_error)) {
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
        string_array_append_all(&link_objects, &objects);
        string_array_append_all(&link_objects, &resource_objects);
        Array link_args = string_array_create();
        if (b->dependencies) string_array_append_all(&link_args, &b->dependencies->link_args);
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

    if (!cast_builder_write_generated(b, out_error)) return false;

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
    if (target_dir_unsafe(target)) {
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
