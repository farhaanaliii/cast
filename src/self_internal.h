#ifndef CAST_SELF_INTERNAL_H
#define CAST_SELF_INTERNAL_H

#include "str.h"
#include <stdbool.h>

/* Shared between self.c orchestration and the release download and
 * binary replacement modules split out of it. */
bool cast_self_select_tag(const char *ls_remote, const char *current_version, String *out_tag);
bool cast_self_list_tags(const char *repo_url, String *out_tags, String *out_error);
bool cast_self_download(const char *url, const char *dst, String *out_error);
void cast_self_join_url(const char *base, const char *child, String *out_url);
bool cast_self_expected_checksum(const char *sums_path, const char *asset, String *out_hex);
bool cast_self_extract(const char *archive, const char *dir, String *out_error);
bool cast_self_version_matches(const char *binary, const char *tag);

bool cast_self_exe_path(String *out_path);
const char *cast_self_asset_name(void);
const char *cast_self_binary_name(void);
bool cast_self_dir_writable(const char *dir);
bool cast_self_replace_binary(const char *downloaded, const char *exe, String *out_error);

#endif
