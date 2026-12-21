#ifndef CAST_COMPILER_H
#define CAST_COMPILER_H

#include "manifest.h"
#include "process.h"
#include <stdbool.h>

typedef struct {
    String path;
    /* Leading arguments from a CC/CXX value like "ccache gcc":
     * the resolved program is ccache, prefix_args holds "gcc". */
    Array prefix_args;
    bool is_cpp;
} Compiler;

/* Build commit from the CAST_BUILD_COMMIT environment variable
 * when it is a commit hash, else "unknown". CMake embeds the same
 * define, falling back to git HEAD; a Cast self-host build sets
 * the variable itself. */
String compiler_build_commit(void);
bool compiler_discover(const Manifest *manifest, Compiler *out_compiler, String *out_error);
void compiler_free(Compiler *compiler);

Array compiler_compile_args(const Compiler *compiler, const Manifest *manifest, const char *project_dir, const char *src, const char *out_obj, const char *depfile, bool release, const Array *extra_include_dirs, const Array *extra_flags);
Array compiler_check_args(const Compiler *compiler, const Manifest *manifest, const char *project_dir, const char *src, const char *depfile, bool release, const Array *extra_include_dirs, const Array *extra_flags);
ProcessResult compiler_link_binary(const Compiler *compiler, const Manifest *manifest, const Array *objects, const char *out_bin, bool release, bool verbose, const Array *extra_link_inputs, const Array *extra_link_args);
ProcessResult compiler_link_executable(const Compiler *compiler, const Manifest *manifest, const Array *objects, const char *out_bin, bool release, bool verbose, const Array *extra_link_inputs, const Array *extra_link_args);
void compiler_print_link_hint(const String *linker_stderr);

#endif
