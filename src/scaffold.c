#include "commands.h"
#include "manifest.h"
#include "manifest_internal.h"
#include "fs.h"
#include "colors.h"
#include "str.h"
#include <stdio.h>
#include <string.h>
#include <ctype.h>

/* Package names become artifact and header file names handed to
 * binutils, which mangles non-ASCII bytes on Windows. A directory
 * named in any language still scaffolds: keep ASCII letters,
 * digits, '-' and '_', fold every other character to '-', and
 * fall back to "app" when nothing usable remains. */
static String sanitize_package_name(const char *name) {
    String out = string_create(NULL);
    const unsigned char *p = (const unsigned char *)name;
    while (*p) {
        unsigned char c = *p;
        if (c < 0x80) {
            if (isalnum(c) || c == '-' || c == '_') {
                string_append_char(&out, (char)c);
            } else if (out.len > 0 && out.data[out.len - 1] != '-') {
                string_append_char(&out, '-');
            }
            p++;
        } else {
            if (out.len > 0 && out.data[out.len - 1] != '-') {
                string_append_char(&out, '-');
            }
            /* Skip the rest of this UTF-8 sequence. */
            p++;
            while ((*p & 0xc0) == 0x80) p++;
        }
    }
    while (out.len > 0 && out.data[out.len - 1] == '-') {
        out.data[--out.len] = '\0';
    }
    if (out.len == 0) string_append_str(&out, "app");
    return out;
}

static bool write_file_in(const char *dir, const char *name, const char *content) {
    String path = string_create(NULL);
    fs_path_join(dir, name, &path);
    bool ok = fs_write_file(path.data, content);
    string_free(&path);
    return ok;
}

static bool create_project_files(const char *dir_path, const char *name, bool is_cpp, const char *target_type) {
    Manifest manifest = manifest_create_default(name, is_cpp, target_type);

    String manifest_path = string_create(NULL);
    fs_path_join(dir_path, "Cast.toml", &manifest_path);
    if (!manifest_write_to_file(&manifest, manifest_path.data)) {
        manifest_free(&manifest);
        string_free(&manifest_path);
        return false;
    }
    manifest_free(&manifest);
    string_free(&manifest_path);

    String src_dir = string_create(NULL);
    String inc_dir = string_create(NULL);
    fs_path_join(dir_path, "src", &src_dir);
    fs_path_join(dir_path, "include", &inc_dir);

    if (!fs_mkdir_p(src_dir.data) || !fs_mkdir_p(inc_dir.data)) {
        string_free(&src_dir);
        string_free(&inc_dir);
        return false;
    }

    String gitignore_path = string_create(NULL);
    fs_path_join(dir_path, ".gitignore", &gitignore_path);
    bool gitignore_ok = fs_write_file(gitignore_path.data, "target/\ncompile_commands.json\n*.o\n*.a\n*.so\n*.dylib\n*.dll\n*.out\n.DS_Store\n");
    if (!gitignore_ok) {
        string_free(&gitignore_path);
        string_free(&src_dir);
        string_free(&inc_dir);
        return false;
    }
    string_free(&gitignore_path);

    bool is_dylib = cast_is_dylib_target(target_type);
    bool is_lib = (is_dylib || strcmp(target_type, "staticlib") == 0);

    String name_safe = string_create(name);
    for (size_t i = 0; i < name_safe.len; i++) {
        if (!isalnum((unsigned char)name_safe.data[i])) name_safe.data[i] = '_';
    }
    String name_upper = string_create(name_safe.data);
    for (size_t i = 0; i < name_upper.len; i++) {
        name_upper.data[i] = (char)toupper((unsigned char)name_upper.data[i]);
    }

    String hdr_name = string_create(NULL);
    string_append_fmt(&hdr_name, "%s.%s", name, is_cpp ? "hpp" : "h");
    String hdr_content = string_create(NULL);
    String src_content = string_create(NULL);
    if (is_lib && is_cpp && is_dylib) {
        string_append_fmt(&hdr_content,
                          "#pragma once\n\n#if defined(_WIN32) || defined(__CYGWIN__)\n  #define EXPORT __declspec(dllexport)\n#else\n  #define EXPORT __attribute__((visibility(\"default\")))\n#endif\n\nnamespace %s {\n    EXPORT void hello();\n}\n",
                          name_safe.data);
    } else if (is_lib && is_cpp) {
        string_append_fmt(&hdr_content, "#pragma once\n\nnamespace %s {\n    void hello();\n}\n", name_safe.data);
    } else if (is_lib && is_dylib) {
        string_append_fmt(&hdr_content,
                          "#ifndef %s_H\n#define %s_H\n\n#if defined(_WIN32) || defined(__CYGWIN__)\n  #define EXPORT __declspec(dllexport)\n#else\n  #define EXPORT __attribute__((visibility(\"default\")))\n#endif\n\nEXPORT void hello(void);\n\n#endif\n",
                          name_upper.data, name_upper.data);
    } else if (is_lib) {
        string_append_fmt(&hdr_content, "#ifndef %s_H\n#define %s_H\n\nvoid hello(void);\n\n#endif\n", name_upper.data, name_upper.data);
    } else if (is_cpp) {
        string_append_fmt(&hdr_content, "#pragma once\n\n// Header file for %s\n", name);
    } else {
        string_append_fmt(&hdr_content, "#ifndef %s_H\n#define %s_H\n\n// Header file for %s\n\n#endif\n",
                          name_upper.data, name_upper.data, name);
    }
    if (is_lib && is_cpp) {
        string_append_fmt(&src_content,
                          "#include <iostream>\n#include \"%s.hpp\"\n\nnamespace %s {\n    void hello() {\n        std::cout << \"Hello from %s library!\" << std::endl;\n    }\n}\n",
                          name, name_safe.data, name);
    } else if (is_lib) {
        string_append_fmt(&src_content,
                          "#include <stdio.h>\n#include \"%s.h\"\n\nvoid hello(void) {\n    printf(\"Hello from %s library!\\n\");\n}\n",
                          name, name);
    } else if (is_cpp) {
        string_append_fmt(&src_content,
                          "#include <iostream>\n#include \"%s.hpp\"\n\nint main(int argc, char* argv[]) {\n    (void)argc; (void)argv;\n    std::cout << \"Hello, World!\" << std::endl;\n    return 0;\n}\n",
                          name);
    } else {
        string_append_fmt(&src_content,
                          "#include <stdio.h>\n#include \"%s.h\"\n\nint main(int argc, char* argv[]) {\n    (void)argc; (void)argv;\n    printf(\"Hello, World!\\n\");\n    return 0;\n}\n",
                          name);
    }
    const char *src_name = is_lib ? (is_cpp ? "lib.cpp" : "lib.c") : (is_cpp ? "main.cpp" : "main.c");
    bool ok = write_file_in(inc_dir.data, hdr_name.data, hdr_content.data) &&
              write_file_in(src_dir.data, src_name, src_content.data);
    string_free(&hdr_name);
    string_free(&hdr_content);
    string_free(&src_content);
    if (!ok) {
        string_free(&name_safe);
        string_free(&name_upper);
        string_free(&src_dir);
        string_free(&inc_dir);
        return false;
    }

    string_free(&name_safe);
    string_free(&name_upper);
    string_free(&src_dir);
    string_free(&inc_dir);
    return true;
}

static const char *target_kind_name(const char *target_type) {
    if (cast_is_dylib_target(target_type)) return "dynamic library (so/dll)";
    if (strcmp(target_type, "staticlib") == 0) return "static library (a/lib)";
    return "binary (application)";
}

bool cmd_new(const char *name, bool is_cpp, const char *target_type) {
    if (fs_exists(name)) {
        print_error("destination `%s` already exists", name);
        return false;
    }

    if (!fs_mkdir_p(name)) {
        print_error("failed to create directory `%s`", name);
        return false;
    }

    String base = string_create(NULL);
    fs_path_basename(name, &base);
    String package_name = sanitize_package_name(base.data);

    if (!create_project_files(name, package_name.data, is_cpp, target_type)) {
        print_error("failed to create project files for `%s`", name);
        string_free(&base);
        string_free(&package_name);
        return false;
    }

    const char *target_kind = target_kind_name(target_type);

    print_status("Creating", COLOR_BOLD_GREEN, "%s `%s` package", target_kind, package_name.data);
    print_note("see more `Cast.toml` keys and their definitions in the Cast README");
    string_free(&base);
    string_free(&package_name);
    return true;
}

bool cmd_init(bool is_cpp, const char *target_type) {
    String cwd = string_create(NULL);
    if (!fs_get_cwd(&cwd)) {
        print_error("could not get current working directory");
        string_free(&cwd);
        return false;
    }

    String cast_toml = string_create(NULL);
    fs_path_join(cwd.data, "Cast.toml", &cast_toml);
    if (fs_exists(cast_toml.data)) {
        print_error("`cast init` cannot be run on existing Cast packages");
        string_free(&cwd);
        string_free(&cast_toml);
        return false;
    }
    string_free(&cast_toml);

    static const char *const scaffold_files[] = { ".gitignore", "src/main.c", "src/main.cpp" };
    for (size_t i = 0; i < sizeof(scaffold_files) / sizeof(scaffold_files[0]); i++) {
        String existing = string_create(NULL);
        fs_path_join(cwd.data, scaffold_files[i], &existing);
        bool exists = fs_exists(existing.data);
        if (exists) print_error("`cast init` would overwrite existing `%s`, move it aside first", scaffold_files[i]);
        string_free(&existing);
        if (exists) {
            string_free(&cwd);
            return false;
        }
    }

    String name = string_create(NULL);
    fs_path_basename(cwd.data, &name);
    String package_name = sanitize_package_name(name.data);

    if (!create_project_files(cwd.data, package_name.data, is_cpp, target_type)) {
        print_error("failed to initialize package in `%s`", cwd.data);
        string_free(&cwd);
        string_free(&name);
        string_free(&package_name);
        return false;
    }

    const char *target_kind = target_kind_name(target_type);

    print_status("Creating", COLOR_BOLD_GREEN, "%s `%s` package", target_kind, package_name.data);
    print_note("see more `Cast.toml` keys and their definitions in the Cast README");
    string_free(&cwd);
    string_free(&name);
    string_free(&package_name);
    return true;
}
