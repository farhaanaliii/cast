#ifndef CAST_DEPFILE_H
#define CAST_DEPFILE_H

#include "array.h"
#include <stdbool.h>

/* Parse a compiler depfile (-MMD output). The rule target may be a
 * Windows path with a drive-letter colon; only a colon followed by
 * whitespace or a line continuation starts the dependency list.
 * Backslashes only unescape make-special characters, so Windows
 * path separators stay intact. Returns false when no rule or no
 * dependencies are present. */
bool cast_depfile_parse_text(const char *content, Array *out_deps);
bool cast_depfile_parse_file(const char *depfile_path, Array *out_deps);

#endif
