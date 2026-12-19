#include "builder_internal.h"
#include "colors.h"
#include "fs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Object name from the project-relative source path plus a short
 * hash of that path, so a/b_c.c and a_b/c.c cannot collide and
 * sources outside src_dir still get a stable name. */
String cast_builder_object_name(const char *project_dir, const char *src_path) {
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

/* Parent directory of path, or fallback when path has no separator.
 * A leading separator alone keeps the empty parent the hand-rolled
 * truncation produced, which fs_path_parent reports as no parent. */
static void parent_dir_or(const char *path, const char *fallback, String *out_parent) {
    if (!fs_path_parent(path, out_parent) && path[0] != '/' && path[0] != '\\') {
        string_append_str(out_parent, fallback);
    }
}

/* Write the recipe generated file into target/<profile>/generated.
 * Lines are opaque; the generated directory is on the include path. */
bool cast_builder_write_generated(const Builder *b, String *out_error) {
    if (b->manifest->build.generate_file.len == 0) return true;
    String dir = string_create(NULL);
    fs_path_join(b->project_dir, b->manifest->build.target_dir.data, &dir);
    String profile_dir = string_create(NULL);
    fs_path_join(dir.data, b->release ? "release" : "debug", &profile_dir);
    String generated_dir = string_create(NULL);
    fs_path_join(profile_dir.data, "generated", &generated_dir);
    String path = string_create(NULL);
    fs_path_join(generated_dir.data, b->manifest->build.generate_file.data, &path);
    String parent = string_create(NULL);
    parent_dir_or(path.data, path.data, &parent);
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

#if defined(_WIN32)
static void append_include_flag(Array *args, const char *dir) {
    String rel_dir = string_create(NULL);
    fs_path_relative_to_cwd(dir, &rel_dir);
    String inc_flag = string_create(NULL);
    string_append_fmt(&inc_flag, "-I%s", rel_dir.data);
    string_array_push(args, inc_flag.data);
    string_free(&rel_dir);
    string_free(&inc_flag);
}
#endif

/* Windows resources declared by this package or propagated from a
 * dependency compile with windres into the final executable. On
 * other platforms they are skipped with a plain note. Returns false
 * on error; out_objects gains compiled resource objects and
 * out_recompiled reports whether any resource recompiled. */
bool cast_builder_compile_resources(const Builder *b, const char *deps_dir, Array *out_objects, bool *out_recompiled, String *out_error) {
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
        String obj_name = cast_builder_object_name(b->project_dir, resource);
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
            String resource_dir = string_create(NULL);
            parent_dir_or(resource, ".", &resource_dir);
            append_include_flag(&args, resource_dir.data);
            string_free(&resource_dir);
            for (size_t j = 0; j < b->manifest->build.include_dirs.len; j++) {
                const char *inc = (const char *)array_get(&b->manifest->build.include_dirs, j);
                String full_inc = string_create(NULL);
                if (fs_path_is_absolute(inc)) string_append_str(&full_inc, inc);
                else fs_path_join(b->project_dir, inc, &full_inc);
                append_include_flag(&args, full_inc.data);
                string_free(&full_inc);
            }
            if (b->dependencies) {
                for (size_t j = 0; j < b->dependencies->include_dirs.len; j++) {
                    append_include_flag(&args, (const char *)array_get(&b->dependencies->include_dirs, j));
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
