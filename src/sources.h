#ifndef CAST_SOURCES_H
#define CAST_SOURCES_H

#include "manifest.h"
#include "str.h"
#include "array.h"
#include <stdbool.h>

/* Resolve the project source files from the manifest selection:
 * exact [build] sources list, or discovery under src_dir minus
 * [build] exclude paths. A sources entry naming the recipe generated
 * file resolves to that file under target/<profile>/generated, which
 * is how a single-header library gets its implementation translation
 * unit. On success out_sources holds sorted full paths. On failure
 * out_error names the offending entry. */
bool sources_resolve(const Manifest *manifest, const char *project_dir, bool release, Array *out_sources, String *out_error);

#endif
