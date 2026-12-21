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
/* mkdir -p that never creates a root prefix (drive, UNC share, or
 * extended-length root) and appends the OS reason to out_error. */
bool fs_mkdir_p_error(const char *path, String *out_error);
size_t fs_path_root_prefix_len(const char *path);
bool fs_remove_all(const char *path);
/* Remove a tree, clearing read-only bits git leaves on pack files.
 * On failure out_error gets the first failing path and OS reason. */
bool fs_remove_all_error(const char *path, String *out_error);
void fs_tree_stats(const char *path, size_t *out_files, uint64_t *out_bytes);
/* Remove and count in one walk; clean used to scan twice. */
bool fs_remove_all_stats(const char *path, String *out_error, size_t *out_files, uint64_t *out_bytes);
bool fs_read_file(const char *path, String *out_content);
/* Atomic write: content lands in a temp file in the same directory,
 * is flushed to disk, then renamed over the target. A crash leaves
 * either the old file or the new file, never a torn one. Used for
 * Cast.lock, the build fingerprint, generated files, and manifests. */
bool fs_write_file(const char *path, const char *content);
/* Plain create/touch for check stamps: no temp, fsync, or rename. */
bool fs_touch_file(const char *path);
bool fs_remove_file(const char *path);
bool fs_copy_file(const char *src, const char *dst);

/* Cross-process advisory lock on a lock file. The OS releases it if
 * the holder dies, so no stale lock can wedge later builds. */
typedef struct {
    int fd;
    void *handle;
    String path;
} FsLock;

bool fs_lock_acquire(const char *lock_path, FsLock *out_lock, String *out_error);
void fs_lock_release(FsLock *lock);
bool fs_get_mtime_ns(const char *path, int64_t *out_mtime_ns);

String fs_path_join(const char *base, const char *child);
/* <project_dir>/<target_dir>/<release|debug>/generated */
String fs_path_generated_dir(const char *project_dir, const char *target_dir, bool release);
/* Create path's parent directory when it has one. Errors read
 * "could not create <kind> directory <reason>". */
bool fs_ensure_parent_dir(const char *path, const char *kind, String *out_error);
bool fs_path_parent(const char *path, String *out_parent);
long fs_process_id(void);
String fs_path_basename(const char *path);
String fs_path_file_stem(const char *path);
String fs_path_extension(const char *path);

Array fs_walk_dir(const char *dir_path, const char **ext_filter, size_t ext_count);
bool fs_which(const char *binary_name, String *out_path);
bool fs_get_cwd(String *out_cwd);
bool fs_canonical_path(const char *path, String *out_path);
bool fs_path_is_absolute(const char *path);
/* A target_dir that is empty, the project root, absolute, or
 * escapes through `..` must never be built into or deleted. */
bool fs_target_dir_unsafe(const char *target);
/* Express path relative to base_dir when both are absolute and share
 * a root (same drive or UNC share on Windows). Relative input is
 * copied unchanged; a different root copies the original path.
 * Child tools like the MinGW assembler mangle non-ASCII bytes in
 * absolute paths, so build arguments go out relative to the working
 * directory whenever possible and never carry the project's own
 * directory name. */
String fs_path_relative_to(const char *base_dir, const char *path);
String fs_path_relative_to_cwd(const char *path);

#endif
