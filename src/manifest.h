#ifndef CAST_MANIFEST_H
#define CAST_MANIFEST_H

#include "str.h"
#include "array.h"
#include <stdbool.h>

typedef struct {
    String name;
    String version;
    String lang;
    String edition;
    String target_type;
} PackageConfig;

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
} BuildConfig;

typedef struct {
    int opt_level;
    bool debug_info;
    Array flags;
} ProfileConfig;

typedef struct {
    String name;
    String path;
} PathDependency;

typedef struct {
    PackageConfig package;
    BuildConfig build;
    ProfileConfig profile_debug;
    ProfileConfig profile_release;
    Array dependencies;
} Manifest;

Manifest manifest_create_default(const char *name, bool is_cpp, const char *target_type);
bool manifest_load_from_dir(const char *dir_path, Manifest *out_manifest, String *out_path, String *out_error);
bool manifest_write_to_file(const Manifest *manifest, const char *filepath);
void manifest_free(Manifest *manifest);

#endif
