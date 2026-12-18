#ifndef CAST_FS_H
#define CAST_FS_H

#include "str.h"
#include "array.h"
#include <time.h>
#include <stdint.h>
#include <stdbool.h>

bool fs_exists(const char *path);
bool fs_is_dir(const char *path);
bool fs_is_file(const char *path);
bool fs_mkdir_p(const char *path);
bool fs_remove_all(const char *path);
bool fs_read_file(const char *path, String *out_content);
bool fs_write_file(const char *path, const char *content);
bool fs_get_mtime(const char *path, time_t *out_mtime);
bool fs_get_mtime_ns(const char *path, int64_t *out_mtime_ns);

void fs_path_join(const char *base, const char *child, String *out_path);
void fs_path_basename(const char *path, String *out_base);
void fs_path_file_stem(const char *path, String *out_stem);
void fs_path_extension(const char *path, String *out_ext);

Array fs_walk_dir(const char *dir_path, const char **ext_filter, size_t ext_count);
bool fs_which(const char *binary_name, String *out_path);
bool fs_get_cwd(String *out_cwd);
bool fs_canonical_path(const char *path, String *out_path);
bool fs_path_is_absolute(const char *path);

#endif
