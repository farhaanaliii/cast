#ifndef CAST_BUILDER_INTERNAL_H
#define CAST_BUILDER_INTERNAL_H

#include "builder.h"
#include <stdbool.h>

/* Shared between builder.c (build and check orchestration) and the
 * fingerprint and generated/resources modules split out of it. */
bool cast_builder_compute_fingerprint(const Builder *b, const Array *sources, String *out_fingerprint, String *out_error);
bool cast_builder_recompile_needed(const char *src, const char *obj, const char *depfile, bool force);
String cast_builder_object_name(const char *project_dir, const char *src_path);
bool cast_builder_write_compile_commands(const Builder *b, const Array *sources, String *out_error);
bool cast_builder_write_generated(const Builder *b, String *out_error);
bool cast_builder_compile_resources(const Builder *b, const char *deps_dir, Array *out_objects, bool *out_recompiled, String *out_error);

#endif
