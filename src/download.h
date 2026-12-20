#ifndef CAST_DOWNLOAD_H
#define CAST_DOWNLOAD_H

#include "array.h"
#include "str.h"
#include <stdbool.h>
#include <stdint.h>

/* Central hardened download through the system curl. One place owns
 * the flags so every caller gets the same contract: no curlrc, no
 * URL globbing, https only with https-only redirects and TLS 1.2
 * floor, connect and total timeouts, and a hard size cap checked
 * before and after transfer. file:// is allowed only so the self
 * update test override can serve a fake local release; every other
 * scheme is rejected before curl runs. */
bool cast_download_args(const char *url, const char *dst, uint64_t max_bytes, Array *out_args,
                        String *out_error);
bool cast_download_file(const char *url, const char *dst, uint64_t max_bytes, String *out_error);

/* Prefer the Windows System32 copy of a tool (curl.exe, tar.exe)
 * over an MSYS2 one earlier on PATH, whose path and archive
 * semantics differ. Elsewhere plain PATH lookup. */
bool cast_find_system_tool(const char *name, String *out_path);

#endif
