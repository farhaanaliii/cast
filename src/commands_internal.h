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
 * the error is printed and cwd and manifest_path are left for the
 * caller to free, matching cast_cmd_load_manifest. */
bool cast_cmd_load_cwd_manifest(String *cwd, Manifest *manifest, String *manifest_path);
/* Free cwd and manifest_path, plus the manifest when non-NULL
 * (it is not loaded yet on the load-failure path). */
void cast_cmd_free_cwd_manifest(String *cwd, Manifest *manifest, String *manifest_path);
void cast_cmd_free_resolved_project(ResolvedDependencies *resolved, String *cwd, Manifest *manifest, String *manifest_path);
bool cast_cmd_build_project(Manifest *manifest, const char *cwd, bool release, bool verbose, size_t jobs, bool offline, BuildResult *out_res, ResolvedDependencies *out_resolved);

#endif
