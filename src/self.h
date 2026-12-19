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


#endif
