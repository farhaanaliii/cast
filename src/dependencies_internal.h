#ifndef CAST_DEPENDENCIES_INTERNAL_H
#define CAST_DEPENDENCIES_INTERNAL_H

#include "dependencies.h"
#include <stdbool.h>

/* Shared between dependencies.c (dependency tree resolution) and
 * dependencies_pkgconfig.c (pkg-config packages). */
bool cast_dependencies_resolve_pkg_config(const Manifest *manifest, ResolvedDependencies *out, String *out_error);

#endif
