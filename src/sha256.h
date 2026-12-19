#ifndef CAST_SHA256_H
#define CAST_SHA256_H

#include "str.h"
#include <stdbool.h>
#include <stddef.h>

void cast_sha256_hex(const unsigned char *data, size_t len, String *out_hex);
bool cast_sha256_file_hex(const char *path, String *out_hex);

#endif
