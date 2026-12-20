#ifndef CAST_COMMANDS_INTERNAL_H
#define CAST_COMMANDS_INTERNAL_H

#include "manifest.h"
#include "builder.h"
#include "dependencies.h"
#include "str.h"
#include <stdbool.h>
#include <stddef.h>

/* Shared by commands.c, commands_maintenance.c, and commands_test.c. */
bool cast_cmd_load_manifest(const char *cwd, Manifest *manifest, String *manifest_path);
/* Resolve the working directory and load its manifest. On failure
 * the error is printed and cwd and manifest_path are freed. */
bool cast_cmd_load_cwd_manifest(String *cwd, Manifest *manifest, String *manifest_path);
/* Free cwd and manifest_path, plus the manifest when non-NULL. */
void cast_cmd_free_cwd_manifest(String *cwd, Manifest *manifest, String *manifest_path);
void cast_cmd_free_resolved_project(ResolvedDependencies *resolved, String *cwd, Manifest *manifest, String *manifest_path);
/* Build, or only check when check_only (dependencies are resolved
 * without building them and out_res is unused). The caller frees
 * out_resolved either way. */
/* Print "Updating name old -> new" and "Removing name version"
 * change lines from registry_collect in Cargo status style. */
void cast_cmd_print_registry_changes(const Array *changes);
/* Line-based Cast.toml dependency edits preserving user text. */
bool cast_manifest_text_add_dependency(String *content, const char *name, const char *version, const char *registry_name);
bool cast_manifest_text_remove_dependency(String *content, const char *name);
bool cast_cmd_build_project(Manifest *manifest, const char *cwd, bool release, bool verbose, size_t jobs, bool offline, bool check_only, BuildResult *out_res, ResolvedDependencies *out_resolved);

#endif
