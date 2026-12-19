#ifndef CAST_COMMANDS_INTERNAL_H
#define CAST_COMMANDS_INTERNAL_H

#include "manifest.h"
#include "builder.h"
#include "dependencies.h"
#include "str.h"
#include <stdbool.h>
#include <stddef.h>

/* Shared by commands.c and commands_test.c. */
bool cast_cmd_load_manifest(const char *cwd, Manifest *manifest, String *manifest_path);
bool cast_cmd_build_project(Manifest *manifest, const char *cwd, bool release, bool verbose, size_t jobs, bool offline, BuildResult *out_res, ResolvedDependencies *out_resolved);

#endif
