#include "manifest.h"
#include "manifest_internal.h"
#include "toml.h"
#include "fs.h"
#include <stdlib.h>
#include <string.h>
#include <stddef.h>

/* Build string-array fields with their [build] keys, listed once
 * for default creation, loading, and freeing. A NULL key means the
 * field is not read from [build] (extra_sources and generate_lines
 * come from platform appends and recipes). */
static const struct {
    const char *key;
    size_t offset;
} build_array_fields[] = {
    { "flags", offsetof(BuildConfig, flags) },
    { "cflags", offsetof(BuildConfig, cflags) },
    { "cxxflags", offsetof(BuildConfig, cxxflags) },
    { "ldflags", offsetof(BuildConfig, ldflags) },
    { "include_dirs", offsetof(BuildConfig, include_dirs) },
    { "libs", offsetof(BuildConfig, libs) },
    { "pkg_config", offsetof(BuildConfig, pkg_config) },
    { "sources", offsetof(BuildConfig, sources) },
    { "exclude", offsetof(BuildConfig, exclude) },
    { NULL, offsetof(BuildConfig, extra_sources) },
    { NULL, offsetof(BuildConfig, generate_lines) },
    { "defines", offsetof(BuildConfig, defines) },
    { "public_defines", offsetof(BuildConfig, public_defines) },
    { "resources", offsetof(BuildConfig, resources) },
};
static const size_t build_string_offsets[] = {
    offsetof(BuildConfig, compiler),
    offsetof(BuildConfig, src_dir),
    offsetof(BuildConfig, target_dir),
    offsetof(BuildConfig, generate_file),
    offsetof(BuildConfig, subsystem),
};
static const size_t package_string_offsets[] = {
    offsetof(PackageConfig, name),
    offsetof(PackageConfig, version),
    offsetof(PackageConfig, lang),
    offsetof(PackageConfig, edition),
    offsetof(PackageConfig, target_type),
};
static const size_t dependency_string_offsets[] = {
    offsetof(Dependency, name),
    offsetof(Dependency, path),
    offsetof(Dependency, git),
    offsetof(Dependency, tag),
    offsetof(Dependency, rev),
    offsetof(Dependency, version),
    offsetof(Dependency, registry),
};

static Array *build_array(BuildConfig *build, size_t offset) {
    return (Array *)((char *)build + offset);
}

static void push_all(Array *arr, const char *const *values, size_t count) {
    for (size_t i = 0; i < count; i++) string_array_push(arr, values[i]);
}

Manifest manifest_create_default(const char *name, bool is_cpp, const char *target_type) {
    Manifest m;
    m.package.name = string_create(name);
    m.package.version = string_create("0.1.0");
    m.package.lang = string_create(is_cpp ? "cpp" : "c");
    m.package.edition = string_create(is_cpp ? "c++20" : "c17");
    m.package.target_type = string_create(target_type ? target_type : "bin");

    m.build.compiler = string_create("auto");
    for (size_t i = 0; i < sizeof(build_array_fields) / sizeof(build_array_fields[0]); i++) {
        *build_array(&m.build, build_array_fields[i].offset) = string_array_create();
    }
    static const char *const default_flags[] = {
        "-Wall",
        "-Wextra",
        "-Wpedantic",
        "-Wshadow",
        "-Wconversion",
        "-Wdouble-promotion",
        "-Wformat=2",
        "-Wundef",
        "-Wuninitialized",
    };
    push_all(&m.build.flags, default_flags, sizeof(default_flags) / sizeof(default_flags[0]));
    string_array_push(&m.build.cxxflags, "-Wold-style-cast");
    string_array_push(&m.build.include_dirs, "include");
    m.build.src_dir = string_create("src");
    m.build.target_dir = string_create("target");
    m.build.generate_file = string_create(NULL);
    m.build.subsystem = string_create(NULL);
    for (int i = 0; i < 3; i++) cast_platform_init(&m.build.platforms[i]);
    m.dependencies = array_create(4);
    m.registries = array_create(2);

    m.profile_debug.opt_level = 0;
    m.profile_debug.debug_info = true;
    m.profile_debug.flags = string_array_create();
    static const char *const debug_flags[] = {
        "-g",
        "-Og",
        "-D_GLIBCXX_DEBUG",
        "-fno-omit-frame-pointer",
        "-fstack-protector-strong",
    };
    push_all(&m.profile_debug.flags, debug_flags, sizeof(debug_flags) / sizeof(debug_flags[0]));
    m.profile_debug.ldflags = string_array_create();

    m.profile_release.opt_level = 3;
    m.profile_release.debug_info = false;
    m.profile_release.flags = string_array_create();
    static const char *const release_flags[] = { "-O3", "-DNDEBUG", "-fstack-protector-strong" };
    push_all(&m.profile_release.flags, release_flags, sizeof(release_flags) / sizeof(release_flags[0]));
    m.profile_release.ldflags = string_array_create();

    return m;
}

const Registry *manifest_find_registry(const Manifest *manifest, const char *name) {
    for (size_t i = 0; i < manifest->registries.len; i++) {
        const Registry *registry = (const Registry *)array_get(&manifest->registries, i);
        if (string_equals(&registry->name, name)) return registry;
    }
    if (strcmp(name, CAST_DEFAULT_REGISTRY_NAME) == 0) {
        static char default_name[] = CAST_DEFAULT_REGISTRY_NAME;
        static char default_url[] = CAST_DEFAULT_REGISTRY_URL;
        static Registry default_registry = {
            { default_name, sizeof(default_name) - 1, sizeof(default_name) },
            { default_url, sizeof(default_url) - 1, sizeof(default_url) },
        };
        return &default_registry;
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
    if (!toml_parse_content(&content, out_path->data, "manifest", "", &doc, out_error)) return false;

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
    for (size_t i = 0; i < sizeof(build_array_fields) / sizeof(build_array_fields[0]); i++) {
        const char *key = build_array_fields[i].key;
        *build_array(&m.build, build_array_fields[i].offset) =
            key ? toml_get_string_array(bld_sec, key) : string_array_create();
    }
    if (m.build.include_dirs.len == 0) string_array_push(&m.build.include_dirs, "include");
    m.build.src_dir = string_create(toml_get_string(bld_sec, "src_dir", "src"));
    m.build.target_dir = string_create(toml_get_string(bld_sec, "target_dir", "target"));
    m.build.generate_file = string_create(NULL);
    m.build.subsystem = string_create(toml_get_string(bld_sec, "subsystem", ""));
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
        static const struct {
            size_t build_offset;
            size_t platform_offset;
        } appends[] = {
            { offsetof(BuildConfig, extra_sources), offsetof(PlatformConfig, sources) },
            { offsetof(BuildConfig, defines), offsetof(PlatformConfig, defines) },
            { offsetof(BuildConfig, public_defines), offsetof(PlatformConfig, public_defines) },
            { offsetof(BuildConfig, libs), offsetof(PlatformConfig, libs) },
            { offsetof(BuildConfig, pkg_config), offsetof(PlatformConfig, pkg_config) },
            { offsetof(BuildConfig, flags), offsetof(PlatformConfig, flags) },
            { offsetof(BuildConfig, ldflags), offsetof(PlatformConfig, ldflags) },
            { offsetof(BuildConfig, include_dirs), offsetof(PlatformConfig, include_dirs) },
            { offsetof(BuildConfig, resources), offsetof(PlatformConfig, resources) },
        };
        for (size_t i = 0; i < sizeof(appends) / sizeof(appends[0]); i++) {
            string_array_append_all(build_array(&m.build, appends[i].build_offset),
                                    (const Array *)((const char *)append + appends[i].platform_offset));
        }
        if (append->subsystem.len > 0) {
            string_free(&m.build.subsystem);
            m.build.subsystem = string_clone(&append->subsystem);
        }
    }
    m.dependencies = array_create(4);
    m.registries = array_create(2);

    {
        const PlatformConfig *append = &m.build.platforms[recipe_current_platform()];
        struct {
            const TomlSection *sec;
            ProfileConfig *profile;
            int opt_level;
            bool debug_info;
            const Array *append_flags;
            const Array *append_ldflags;
        } profiles[] = {
            { dbg_sec, &m.profile_debug, 0, true, &append->profile_debug_flags, &append->profile_debug_ldflags },
            { rel_sec, &m.profile_release, 3, false, &append->profile_release_flags, &append->profile_release_ldflags },
        };
        for (size_t i = 0; i < sizeof(profiles) / sizeof(profiles[0]); i++) {
            profiles[i].profile->opt_level = (int)toml_get_number(profiles[i].sec, "opt_level", profiles[i].opt_level);
            profiles[i].profile->debug_info = toml_get_bool(profiles[i].sec, "debug_info", profiles[i].debug_info);
            profiles[i].profile->flags = toml_get_string_array(profiles[i].sec, "flags");
            profiles[i].profile->ldflags = toml_get_string_array(profiles[i].sec, "ldflags");
            string_array_append_all(&profiles[i].profile->flags, profiles[i].append_flags);
            string_array_append_all(&profiles[i].profile->ldflags, profiles[i].append_ldflags);
        }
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
            bool shorthand = cast_version_shorthand(pair->s_val);
            dependency->kind = shorthand ? DEP_REGISTRY : DEP_PATH;
            dependency->shorthand = shorthand;
            for (size_t j = 0; j < sizeof(dependency_string_offsets) / sizeof(dependency_string_offsets[0]); j++) {
                *(String *)((char *)dependency + dependency_string_offsets[j]) = string_create(NULL);
            }
            string_free(&dependency->name);
            dependency->name = string_create(pair->key);
            if (shorthand) {
                string_free(&dependency->version);
                dependency->version = string_create(pair->s_val);
                string_free(&dependency->registry);
                dependency->registry = string_create(CAST_DEFAULT_REGISTRY_NAME);
            } else {
                string_free(&dependency->path);
                dependency->path = string_create(pair->s_val);
            }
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
        dependency->shorthand = false;
        dependency->version = string_create(toml_get_string(sec, "version", ""));
        dependency->registry = string_create(toml_get_string(sec, "registry", CAST_DEFAULT_REGISTRY_NAME));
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
    for (size_t i = 0; i < sizeof(package_string_offsets) / sizeof(package_string_offsets[0]); i++) {
        string_free((String *)((char *)&manifest->package + package_string_offsets[i]));
    }
    for (size_t i = 0; i < sizeof(build_string_offsets) / sizeof(build_string_offsets[0]); i++) {
        string_free((String *)((char *)&manifest->build + build_string_offsets[i]));
    }
    for (size_t i = 0; i < sizeof(build_array_fields) / sizeof(build_array_fields[0]); i++) {
        string_array_free(build_array(&manifest->build, build_array_fields[i].offset));
    }
    for (int i = 0; i < 3; i++) cast_platform_free(&manifest->build.platforms[i]);

    for (size_t i = 0; i < manifest->dependencies.len; i++) {
        Dependency *dependency = (Dependency *)array_get(&manifest->dependencies, i);
        for (size_t j = 0; j < sizeof(dependency_string_offsets) / sizeof(dependency_string_offsets[0]); j++) {
            string_free((String *)((char *)dependency + dependency_string_offsets[j]));
        }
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
