#ifndef CAST_MANIFEST_H
#define CAST_MANIFEST_H

#include "str.h"
#include "array.h"
#include "toml.h"
#include <stdbool.h>

typedef struct {
    String name;
    String version;
    String lang;
    String edition;
    String target_type;
} PackageConfig;

/* Append-only per-platform additions, shared by native manifests and
 * recipes. Index order is fixed: 0 windows, 1 linux, 2 macos. */
typedef struct {
    Array sources;
    Array defines;
    Array public_defines;
    Array libs;
    Array pkg_config;
    Array flags;
    Array ldflags;
    Array include_dirs;
    Array generate_lines;
    Array resources;
    String subsystem;
    Array profile_debug_flags;
    Array profile_debug_ldflags;
    Array profile_release_flags;
    Array profile_release_ldflags;
} PlatformConfig;

typedef struct {
    String compiler;
    Array flags;
    Array cflags;
    Array cxxflags;
    Array ldflags;
    Array include_dirs;
    String src_dir;
    String target_dir;
    Array libs;
    Array pkg_config;
    Array sources;
    Array exclude;
    Array extra_sources;
    String generate_file;
    Array generate_lines;
    Array defines;
    Array public_defines;
    String subsystem;
    Array resources;
    PlatformConfig platforms[3];
} BuildConfig;

typedef struct {
    int opt_level;
    bool debug_info;
    Array flags;
    Array ldflags;
} ProfileConfig;

/* A recipe describes how to build an upstream tree as-is, without a
 * native Cast.toml. Present only when at least one recipe field was
 * declared; lang, edition, and target_type are then all required. */
typedef struct {
    bool present;
    String lang;
    String edition;
    String target_type;
    Array sources;
    Array exclude;
    Array include_dirs;
    Array defines;
    Array flags;
    Array libs;
    Array pkg_config;
    Array depends;
    Array public_defines;
    Array ldflags;
    String subsystem;
    Array resources;
    String generate_file;
    Array generate_lines;
    PlatformConfig platforms[3];
} Recipe;

typedef enum {
    DEP_PATH,
    DEP_GIT,
    DEP_REGISTRY
} DependencyKind;

typedef struct {
    String name;
    DependencyKind kind;
    bool shorthand;
    String path;
    String git;
    String tag;
    String rev;
    String version;
    String registry;
    Recipe recipe;
} Dependency;

typedef struct {
    String name;
    String url;
} Registry;

typedef struct {
    PackageConfig package;
    BuildConfig build;
    ProfileConfig profile_debug;
    ProfileConfig profile_release;
    Array dependencies;
    Array registries;
} Manifest;

#define CAST_DEFAULT_REGISTRY_NAME "cast"
#define CAST_DEFAULT_REGISTRY_URL "https://github.com/farhaanaliii/cast-index.git"

Manifest manifest_create_default(const char *name, bool is_cpp, const char *target_type);
bool manifest_load_from_dir(const char *dir_path, Manifest *out_manifest, String *out_path, String *out_error);
bool manifest_write_to_file(const Manifest *manifest, const char *filepath);
void manifest_free(Manifest *manifest);

const Registry *manifest_find_registry(const Manifest *manifest, const char *name);
void recipe_init(Recipe *recipe);
void recipe_free(Recipe *recipe);
void recipe_clone(const Recipe *src, Recipe *dst);
/* Validate and read the recipe fields of one TOML section. Non-recipe
 * keys are the caller's responsibility. Errors carry line numbers and
 * the given context, for example "invalid manifest in `Cast.toml`". */
bool recipe_parse_section(const TomlSection *sec, const char *context, Recipe *out_recipe, String *out_error);
/* Parse one recipe subsection: "<prefix>.generate" or
 * "<prefix>.platforms.windows|linux|macos". Returns false with an
 * error for unknown platforms, keys, or unsafe generated paths. */
bool recipe_parse_subsection(const TomlSection *sec, const char *prefix, const char *context, Recipe *recipe, String *out_error);
bool recipe_validate_complete(const Recipe *recipe, const char *context, const char *where, int line, String *out_error);
int recipe_current_platform(void);
const char *recipe_platform_name(int platform);
bool cast_version_shorthand(const char *value);
bool cast_valid_remote(const char *url);
bool cast_valid_tag(const char *tag);
bool cast_valid_rev(const char *rev, bool full);

#endif
