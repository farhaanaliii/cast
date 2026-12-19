#ifndef CAST_COMPILER_INTERNAL_H
#define CAST_COMPILER_INTERNAL_H

#include "compiler.h"

/* Shared between compiler.c (discovery and compile arguments) and
 * compiler_link.c (static, shared, and executable linking). */
void cast_compiler_push_expanded_flag(Array *args, const char *flag, const char *project_dir);
void cast_compiler_push_expanded_flags(Array *args, const Array *flags, const char *project_dir);
void cast_compiler_push_path_arg(Array *args, const char *path);
void cast_compiler_push_prefixed_path_arg(Array *args, const char *prefix, const char *path);
void cast_compiler_push_maybe_relative_flag(Array *args, const char *flag, const char *out_bin);
Array cast_compiler_args_with_prefix(const Compiler *compiler);

#endif
