#include "builder_internal.h"
#include "fs.h"
#include <string.h>

/* compile_commands.json at the project root, where clangd finds
 * it with no .clangd file. Entries reuse compiler_compile_args,
 * the same assembly the build runs, so editor flags can never
 * drift from build flags: dependency include dirs, public
 * defines, platform appends, and the generated-header directory
 * are all already in those arguments. */

static void append_json_string(String *out, const char *text) {
    string_append_char(out, '"');
    for (const unsigned char *p = (const unsigned char *)text; *p; p++) {
        switch (*p) {
            case '"': string_append_str(out, "\\\""); break;
            case '\\': string_append_str(out, "\\\\"); break;
            case '\b': string_append_str(out, "\\b"); break;
            case '\f': string_append_str(out, "\\f"); break;
            case '\n': string_append_str(out, "\\n"); break;
            case '\r': string_append_str(out, "\\r"); break;
            case '\t': string_append_str(out, "\\t"); break;
            default:
                if (*p < 0x20) {
                    string_append_fmt(out, "\\u%04x", *p);
                } else {
                    string_append_char(out, (char)*p);
                }
        }
    }
    string_append_char(out, '"');
}

bool cast_builder_write_compile_commands(const Builder *b, const Array *sources, String *out_error) {
    if (!b->write_compile_commands) return true;

    String deps_dir = string_create(NULL);
    String target_dir = string_create(NULL);
    fs_path_join(b->project_dir, b->manifest->build.target_dir.data, &target_dir);
    String out_dir = string_create(NULL);
    fs_path_join(target_dir.data, b->release ? "release" : "debug", &out_dir);
    fs_path_join(out_dir.data, "deps", &deps_dir);
    string_free(&target_dir);
    string_free(&out_dir);

    String json = string_create(NULL);
    string_append_str(&json, "[\n");
    for (size_t i = 0; i < sources->len; i++) {
        const char *src = (const char *)array_get(sources, i);
        String obj_name = cast_builder_object_name(b->project_dir, src);
        String obj_path = string_create(NULL);
        fs_path_join(deps_dir.data, obj_name.data, &obj_path);
        String depfile_path = string_create(obj_path.data);
        string_append_str(&depfile_path, ".d");
        string_free(&obj_name);

        Array args = compiler_compile_args(&b->compiler, b->manifest, b->project_dir, src, obj_path.data, depfile_path.data, b->release,
                                           b->dependencies ? &b->dependencies->include_dirs : NULL,
                                           b->dependencies ? &b->dependencies->compile_flags : NULL);
        string_free(&obj_path);
        string_free(&depfile_path);

        string_append_str(&json, "  {\n    \"directory\": ");
        append_json_string(&json, b->project_dir);
        string_append_str(&json, ",\n    \"file\": ");
        append_json_string(&json, src);
        string_append_str(&json, ",\n    \"arguments\": [");
        append_json_string(&json, b->compiler.path.data);
        for (size_t j = 0; j < args.len; j++) {
            string_append_str(&json, ", ");
            append_json_string(&json, string_array_get(&args, j));
        }
        string_array_free(&args);
        string_append_fmt(&json, "]\n  }%s\n", i + 1 < sources->len ? "," : "");
    }
    string_append_str(&json, "]\n");
    string_free(&deps_dir);

    String path = string_create(NULL);
    fs_path_join(b->project_dir, "compile_commands.json", &path);
    String existing = string_create(NULL);
    bool unchanged = fs_read_file(path.data, &existing) && string_equals(&existing, json.data);
    string_free(&existing);
    bool ok = unchanged || fs_write_file(path.data, json.data);
    if (!ok) {
        string_append_fmt(out_error, "failed to write `%s`", path.data);
    }
    string_free(&path);
    string_free(&json);
    return ok;
}
