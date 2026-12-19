#ifndef CAST_MANIFEST_INTERNAL_H
#define CAST_MANIFEST_INTERNAL_H

#include "manifest.h"

/* Shared between manifest.c (native Cast.toml load), its
 * validation and writing modules, and recipe.c (consumer/index
 * recipes and platform sections). */
bool cast_is_library_target(const char *target_type);
bool cast_is_dylib_target(const char *target_type);
bool cast_manifest_validate(const TomlDoc *doc, const char *path, String *out_error);
const char *cast_manifest_dependency_section_name(const TomlSection *sec);
void cast_platform_init(PlatformConfig *platform);
void cast_platform_free(PlatformConfig *platform);
bool cast_platform_is_empty(const PlatformConfig *platform);
bool cast_parse_platform_section(const TomlSection *sec, const char *context, bool allow_generate_lines, PlatformConfig *out_platform, String *out_error);
bool cast_parse_platform_profile_section(const TomlSection *sec, const char *context, Array *out_flags, Array *out_ldflags, String *out_error);
bool cast_value_in(const char *value, const char *const *options, size_t count);
const char *cast_toml_type_name(TomlType type);
bool cast_valid_lang_edition_target(const char *lang, const char *edition, const char *target_type,
                                    const char *context, int lang_line, int edition_line, int target_line,
                                    const char *where, String *out_error);
bool cast_recipe_relative_path(const char *entry);
bool cast_valid_subsystem(const char *value);
bool cast_valid_resource_path(const char *entry);
bool cast_valid_pkg_config_entry(const char *entry);

#endif
