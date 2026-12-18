#ifndef CAST_DEPENDENCIES_H
#define CAST_DEPENDENCIES_H

#include "manifest.h"
#include "str.h"
#include "array.h"
#include <stdbool.h>
#include <stddef.h>

typedef struct {
    Array include_dirs;
    Array link_artifacts;
    Array compile_flags;
    Array link_args;
    String fingerprint_input;
} ResolvedDependencies;

bool dependencies_resolve(const Manifest *manifest, const char *project_dir, bool release, bool verbose, size_t jobs, bool build_dependencies, bool offline, ResolvedDependencies *out_resolved, String *out_error);
void dependencies_free(ResolvedDependencies *resolved);

#endif
