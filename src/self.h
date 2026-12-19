#ifndef CAST_SELF_H
#define CAST_SELF_H

#include "str.h"
#include <stdbool.h>
#include <stddef.h>

bool cmd_self_update(bool check_only);
/* Remove the renamed previous binary a Windows self update leaves
 * behind. Called on every run; failures are ignored because another
 * running Cast may still hold the old file. */
void cast_self_cleanup_old(void);

/* Exposed for unit tests. */
bool cast_self_select_release(const char *json, const char *current_version, String *out_tag);
void cast_sha256_hex(const unsigned char *data, size_t len, String *out_hex);

#endif
