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

/* Commit a build of project_dir is made from: CAST_BUILD_COMMIT
 * from the environment (release workflows set it) when it is a
 * commit hash, else the repository HEAD, else "unknown". The
 * ${CAST_GIT_HEAD} token in compile flags and defines expands to
 * it, so a project can embed its own commit. */
void compiler_build_commit(const char *project_dir, String *out_commit);
bool compiler_discover(const Manifest *manifest, Compiler *out_compiler, String *out_error);
void compiler_free(Compiler *compiler);

Array compiler_compile_args(const Compiler *compiler, const Manifest *manifest, const char *project_dir, const char *src, const char *out_obj, const char *depfile, bool release, const Array *extra_include_dirs, const Array *extra_flags);
Array compiler_check_args(const Compiler *compiler, const Manifest *manifest, const char *project_dir, const char *src, bool release, const Array *extra_include_dirs, const Array *extra_flags);
void compiler_print_command(const Compiler *compiler, const Array *args);
ProcessResult compiler_compile_object(const Compiler *compiler, const Manifest *manifest, const char *project_dir, const char *src, const char *out_obj, const char *depfile, bool release, bool verbose, const Array *extra_include_dirs, const Array *extra_flags);
ProcessResult compiler_check_syntax(const Compiler *compiler, const Manifest *manifest, const char *project_dir, const char *src, bool release, bool verbose, const Array *extra_include_dirs, const Array *extra_flags);
ProcessResult compiler_link_binary(const Compiler *compiler, const Manifest *manifest, const char *project_dir, const Array *objects, const char *out_bin, bool release, bool verbose, const Array *extra_link_inputs, const Array *extra_link_args);
ProcessResult compiler_link_executable(const Compiler *compiler, const Manifest *manifest, const char *project_dir, const Array *objects, const char *out_bin, bool release, bool verbose, const Array *extra_link_inputs, const Array *extra_link_args);

#endif
