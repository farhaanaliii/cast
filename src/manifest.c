#include "manifest.h"
#include "manifest_internal.h"
#include "toml.h"
#include "fs.h"
#include <stdlib.h>
#include <string.h>

Manifest manifest_create_default(const char *name, bool is_cpp, const char *target_type) {
    Manifest m;
    m.package.name = string_create(name);
    m.package.version = string_create("0.1.0");
    m.package.lang = string_create(is_cpp ? "cpp" : "c");
    m.package.edition = string_create(is_cpp ? "c++20" : "c17");
    m.package.target_type = string_create(target_type ? target_type : "bin");

    m.build.compiler = string_create("auto");
    m.build.flags = string_array_create();
    string_array_push(&m.build.flags, "-Wall");
    string_array_push(&m.build.flags, "-Wextra");
    string_array_push(&m.build.flags, "-Wpedantic");
    string_array_push(&m.build.flags, "-Wshadow");
    string_array_push(&m.build.flags, "-Wconversion");
    string_array_push(&m.build.flags, "-Wdouble-promotion");
    string_array_push(&m.build.flags, "-Wformat=2");
    string_array_push(&m.build.flags, "-Wundef");
    string_array_push(&m.build.flags, "-Wuninitialized");

    m.build.cflags = string_array_create();

    m.build.cxxflags = string_array_create();
    string_array_push(&m.build.cxxflags, "-Wold-style-cast");

    m.build.ldflags = string_array_create();
    m.build.include_dirs = string_array_create();
    string_array_push(&m.build.include_dirs, "include");

    m.build.src_dir = string_create("src");
    m.build.target_dir = string_create("target");
    m.build.libs = string_array_create();
    m.build.pkg_config = string_array_create();
    m.build.sources = string_array_create();
    m.build.exclude = string_array_create();
    m.build.extra_sources = string_array_create();
    m.build.generate_file = string_create(NULL);
    m.build.generate_lines = string_array_create();
    m.build.defines = string_array_create();
    m.build.public_defines = string_array_create();
    m.build.subsystem = string_create(NULL);
    m.build.resources = string_array_create();
    for (int i = 0; i < 3; i++) cast_platform_init(&m.build.platforms[i]);
    m.dependencies = array_create(4);
    m.registries = array_create(2);

    m.profile_debug.opt_level = 0;
    m.profile_debug.debug_info = true;
    m.profile_debug.flags = string_array_create();
    string_array_push(&m.profile_debug.flags, "-g");
    string_array_push(&m.profile_debug.flags, "-Og");
    string_array_push(&m.profile_debug.flags, "-D_GLIBCXX_DEBUG");
    string_array_push(&m.profile_debug.flags, "-fno-omit-frame-pointer");
    string_array_push(&m.profile_debug.flags, "-fstack-protector-strong");
    m.profile_debug.ldflags = string_array_create();

    m.profile_release.opt_level = 3;
    m.profile_release.debug_info = false;
    m.profile_release.flags = string_array_create();
    string_array_push(&m.profile_release.flags, "-O3");
    string_array_push(&m.profile_release.flags, "-DNDEBUG");
    string_array_push(&m.profile_release.flags, "-fstack-protector-strong");
    m.profile_release.ldflags = string_array_create();

    return m;
}

const Registry *manifest_find_registry(const Manifest *manifest, const char *name) {
    for (size_t i = 0; i < manifest->registries.len; i++) {
        const Registry *registry = (const Registry *)array_get(&manifest->registries, i);
        if (string_equals(&registry->name, name)) return registry;
    }
    return NULL;
}

bool cast_is_dylib_target(const char *target_type) {
    return strcmp(target_type, "dylib") == 0 || strcmp(target_type, "sharedlib") == 0 ||
           strcmp(target_type, "cdylib") == 0 || strcmp(target_type, "dll") == 0;
}

bool cast_is_library_target(const char *target_type) {
    return strcmp(target_type, "staticlib") == 0 || cast_is_dylib_target(target_type);
}

bool manifest_load_from_dir(const char *dir_path, Manifest *out_manifest, String *out_path, String *out_error) {
    fs_path_join(dir_path, "Cast.toml", out_path);
    if (!fs_exists(out_path->data)) {
        string_append_fmt(out_error, "could not find `Cast.toml` in `%s`", dir_path);
        return false;
    }

    String content = string_create(NULL);
    if (!fs_read_file(out_path->data, &content)) {
        string_append_fmt(out_error, "could not read `Cast.toml` in `%s`", dir_path);
        string_free(&content);
        return false;
    }

    TomlDoc doc;
    String parse_error = string_create(NULL);
    bool parsed = toml_parse(content.data, &doc, &parse_error);
    string_free(&content);
    if (!parsed) {
        string_append_fmt(out_error, "invalid manifest in `%s`: %s", out_path->data, parse_error.data);
        string_free(&parse_error);
        return false;
    }
    string_free(&parse_error);

    if (!cast_manifest_validate(&doc, out_path->data, out_error)) {
        toml_free(&doc);
        return false;
    }

    const TomlSection *pkg_sec = toml_get_section(&doc, "package");
    const TomlSection *bld_sec = toml_get_section(&doc, "build");
    const TomlSection *dbg_sec = toml_get_section(&doc, "profile.debug");
    const TomlSection *rel_sec = toml_get_section(&doc, "profile.release");

    Manifest m;
    m.package.name = string_create(toml_require_pair(pkg_sec, "name")->s_val);
    m.package.version = string_create(toml_require_pair(pkg_sec, "version")->s_val);
    m.package.lang = string_create(toml_require_pair(pkg_sec, "lang")->s_val);
    m.package.edition = string_create(toml_require_pair(pkg_sec, "edition")->s_val);
    m.package.target_type = string_create(toml_require_pair(pkg_sec, "target_type")->s_val);

    m.build.compiler = string_create(toml_get_string(bld_sec, "compiler", "auto"));
    m.build.flags = toml_get_string_array(bld_sec, "flags");
    m.build.cflags = toml_get_string_array(bld_sec, "cflags");
    m.build.cxxflags = toml_get_string_array(bld_sec, "cxxflags");
    m.build.ldflags = toml_get_string_array(bld_sec, "ldflags");

    m.build.include_dirs = toml_get_string_array(bld_sec, "include_dirs");
    if (m.build.include_dirs.len == 0) {
        string_array_push(&m.build.include_dirs, "include");
    }

    m.build.src_dir = string_create(toml_get_string(bld_sec, "src_dir", "src"));
    m.build.target_dir = string_create(toml_get_string(bld_sec, "target_dir", "target"));
    m.build.libs = toml_get_string_array(bld_sec, "libs");
    m.build.pkg_config = toml_get_string_array(bld_sec, "pkg_config");
    m.build.sources = toml_get_string_array(bld_sec, "sources");
    m.build.exclude = toml_get_string_array(bld_sec, "exclude");
    m.build.extra_sources = string_array_create();
    m.build.generate_file = string_create(NULL);
    m.build.generate_lines = string_array_create();
    m.build.defines = toml_get_string_array(bld_sec, "defines");
    m.build.public_defines = toml_get_string_array(bld_sec, "public_defines");
    m.build.subsystem = string_create(toml_get_string(bld_sec, "subsystem", ""));
    m.build.resources = toml_get_string_array(bld_sec, "resources");
    for (int i = 0; i < 3; i++) {
        cast_platform_init(&m.build.platforms[i]);
        String section_name = string_create(NULL);
        string_append_fmt(&section_name, "platforms.%s", recipe_platform_name(i));
        const TomlSection *platform_sec = toml_get_section(&doc, section_name.data);
        string_free(&section_name);
        if (platform_sec) {
            String platform_error = string_create(NULL);
            PlatformConfig platform_parsed;
            if (cast_parse_platform_section(platform_sec, "invalid manifest", false, &platform_parsed, &platform_error)) {
                cast_platform_free(&m.build.platforms[i]);
                m.build.platforms[i] = platform_parsed;
            }
            string_free(&platform_error);
        }
        static const char *const profile_names[] = { "debug", "release" };
        for (int profile = 0; profile < 2; profile++) {
            String profile_section = string_create(NULL);
            string_append_fmt(&profile_section, "platforms.%s.profile.%s", recipe_platform_name(i), profile_names[profile]);
            const TomlSection *profile_sec = toml_get_section(&doc, profile_section.data);
            string_free(&profile_section);
            if (!profile_sec) continue;
            String profile_error = string_create(NULL);
            Array *flags = profile == 0 ? &m.build.platforms[i].profile_debug_flags : &m.build.platforms[i].profile_release_flags;
            Array *ldflags = profile == 0 ? &m.build.platforms[i].profile_debug_ldflags : &m.build.platforms[i].profile_release_ldflags;
            cast_parse_platform_profile_section(profile_sec, "invalid manifest", flags, ldflags, &profile_error);
            string_free(&profile_error);
        }
    }
    /* Apply the current platform appends to the effective build
     * config, the same shape recipe synthesis produces. Other
     * platforms stay stored for inspection and writing. */
    {
        const PlatformConfig *append = &m.build.platforms[recipe_current_platform()];
        string_array_append_all(&m.build.extra_sources, &append->sources);
        string_array_append_all(&m.build.defines, &append->defines);
        string_array_append_all(&m.build.public_defines, &append->public_defines);
        string_array_append_all(&m.build.libs, &append->libs);
        string_array_append_all(&m.build.pkg_config, &append->pkg_config);
        string_array_append_all(&m.build.flags, &append->flags);
        string_array_append_all(&m.build.ldflags, &append->ldflags);
        string_array_append_all(&m.build.include_dirs, &append->include_dirs);
        string_array_append_all(&m.build.resources, &append->resources);
        if (append->subsystem.len > 0) {
            string_free(&m.build.subsystem);
            m.build.subsystem = string_clone(&append->subsystem);
        }
    }
    m.dependencies = array_create(4);
    m.registries = array_create(2);

    m.profile_debug.opt_level = (int)toml_get_number(dbg_sec, "opt_level", 0);
    m.profile_debug.debug_info = toml_get_bool(dbg_sec, "debug_info", true);
    m.profile_debug.flags = toml_get_string_array(dbg_sec, "flags");
    m.profile_debug.ldflags = toml_get_string_array(dbg_sec, "ldflags");

    m.profile_release.opt_level = (int)toml_get_number(rel_sec, "opt_level", 3);
    m.profile_release.debug_info = toml_get_bool(rel_sec, "debug_info", false);
    m.profile_release.flags = toml_get_string_array(rel_sec, "flags");
    m.profile_release.ldflags = toml_get_string_array(rel_sec, "ldflags");
    {
        const PlatformConfig *append = &m.build.platforms[recipe_current_platform()];
        string_array_append_all(&m.profile_debug.flags, &append->profile_debug_flags);
        string_array_append_all(&m.profile_debug.ldflags, &append->profile_debug_ldflags);
        string_array_append_all(&m.profile_release.flags, &append->profile_release_flags);
        string_array_append_all(&m.profile_release.ldflags, &append->profile_release_ldflags);
    }

    const TomlSection *registries_sec = toml_get_section(&doc, "registries");
    if (registries_sec) {
        for (size_t i = 0; i < registries_sec->pairs.len; i++) {
            const TomlPair *pair = (const TomlPair *)array_get(&registries_sec->pairs, i);
            Registry *registry = malloc(sizeof(Registry));
            registry->name = string_create(pair->key);
            registry->url = string_create(pair->s_val);
            array_push(&m.registries, registry);
        }
    }

    const TomlSection *deps_sec = toml_get_section(&doc, "dependencies");
    if (deps_sec) {
        for (size_t i = 0; i < deps_sec->pairs.len; i++) {
            const TomlPair *pair = (const TomlPair *)array_get(&deps_sec->pairs, i);
            Dependency *dependency = malloc(sizeof(Dependency));
            dependency->name = string_create(pair->key);
            dependency->kind = DEP_PATH;
            dependency->path = string_create(pair->s_val);
            dependency->git = string_create(NULL);
            dependency->tag = string_create(NULL);
            dependency->rev = string_create(NULL);
            dependency->version = string_create(NULL);
            dependency->registry = string_create(NULL);
            recipe_init(&dependency->recipe);
            array_push(&m.dependencies, dependency);
        }
    }
    for (size_t i = 0; i < doc.sections.len; i++) {
        const TomlSection *sec = (const TomlSection *)array_get(&doc.sections, i);
        const char *name = cast_manifest_dependency_section_name(sec);
        if (!name) continue;
        Dependency *dependency = malloc(sizeof(Dependency));
        dependency->name = string_create(name);
        dependency->path = string_create(NULL);
        dependency->git = string_create(toml_get_string(sec, "git", ""));
        dependency->tag = string_create(toml_get_string(sec, "tag", ""));
        dependency->rev = string_create(toml_get_string(sec, "rev", ""));
        dependency->version = string_create(toml_get_string(sec, "version", ""));
        dependency->registry = string_create(toml_get_string(sec, "registry", ""));
        dependency->kind = dependency->git.len > 0 ? DEP_GIT : DEP_REGISTRY;
        String recipe_error = string_create(NULL);
        recipe_parse_section(sec, "invalid manifest", &dependency->recipe, &recipe_error);
        for (size_t j = 0; j < doc.sections.len; j++) {
            const TomlSection *sub = (const TomlSection *)array_get(&doc.sections, j);
            size_t sec_len = strlen(sec->name);
            if (strncmp(sub->name, sec->name, sec_len) == 0 && sub->name[sec_len] == '.') {
                recipe_parse_subsection(sub, sec->name, "invalid manifest", &dependency->recipe, &recipe_error);
            }
        }
        string_free(&recipe_error);
        array_push(&m.dependencies, dependency);
    }

    toml_free(&doc);
    *out_manifest = m;
    return true;
}

void manifest_free(Manifest *manifest) {
    string_free(&manifest->package.name);
    string_free(&manifest->package.version);
    string_free(&manifest->package.lang);
    string_free(&manifest->package.edition);
    string_free(&manifest->package.target_type);

    string_free(&manifest->build.compiler);
    string_array_free(&manifest->build.flags);
    string_array_free(&manifest->build.cflags);
    string_array_free(&manifest->build.cxxflags);
    string_array_free(&manifest->build.ldflags);
    string_array_free(&manifest->build.include_dirs);
    string_free(&manifest->build.src_dir);
    string_free(&manifest->build.target_dir);
    string_array_free(&manifest->build.libs);
    string_array_free(&manifest->build.pkg_config);
    string_array_free(&manifest->build.sources);
    string_array_free(&manifest->build.exclude);
    string_array_free(&manifest->build.extra_sources);
    string_free(&manifest->build.generate_file);
    string_array_free(&manifest->build.generate_lines);
    string_array_free(&manifest->build.defines);
    string_array_free(&manifest->build.public_defines);
    string_free(&manifest->build.subsystem);
    string_array_free(&manifest->build.resources);
    for (int i = 0; i < 3; i++) cast_platform_free(&manifest->build.platforms[i]);

    for (size_t i = 0; i < manifest->dependencies.len; i++) {
        Dependency *dependency = (Dependency *)array_get(&manifest->dependencies, i);
        string_free(&dependency->name);
        string_free(&dependency->path);
        string_free(&dependency->git);
        string_free(&dependency->tag);
        string_free(&dependency->rev);
        string_free(&dependency->version);
        string_free(&dependency->registry);
        recipe_free(&dependency->recipe);
        free(dependency);
    }
    array_free(&manifest->dependencies);

    for (size_t i = 0; i < manifest->registries.len; i++) {
        Registry *registry = (Registry *)array_get(&manifest->registries, i);
        string_free(&registry->name);
        string_free(&registry->url);
        free(registry);
    }
    array_free(&manifest->registries);

    string_array_free(&manifest->profile_debug.flags);
    string_array_free(&manifest->profile_debug.ldflags);
    string_array_free(&manifest->profile_release.flags);
    string_array_free(&manifest->profile_release.ldflags);
}
