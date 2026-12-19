#ifndef CAST_FS_INTERNAL_H
#define CAST_FS_INTERNAL_H

#include "fs.h"
#include <sys/stat.h>

/* Shared between fs.c (file and directory operations) and
 * fs_path.c (path handling, walking, and lookup). */
bool cast_fs_path_is_sep(char c);

#ifdef _WIN32
#define lstat(p, s) stat(p, s)
#ifndef S_ISLNK
#define S_ISLNK(m) 0
#endif
#endif

#endif
