#ifndef CAST_COMPILER_H
#define CAST_COMPILER_H

#include "manifest.h"
#include "process.h"
#include <stdbool.h>

typedef struct {
    String path;
    bool is_cpp;
} Compiler;

bool compiler_discover(const Manifest *manifest, Compiler *out_compiler, String *out_error);
void compiler_free(Compiler *compiler);

ProcessResult compiler_compile_object(const Compiler *compiler, const Manifest *manifest, const char *project_dir, const char *src, const char *out_obj, const char *depfile, bool release, bool verbose);
ProcessResult compiler_check_syntax(const Compiler *compiler, const Manifest *manifest, const char *project_dir, const char *src, bool release, bool verbose);
ProcessResult compiler_link_binary(const Compiler *compiler, const Manifest *manifest, const char *project_dir, const Array *objects, const char *out_bin, bool release, bool verbose);
ProcessResult compiler_link_executable(const Compiler *compiler, const Manifest *manifest, const char *project_dir, const Array *objects, const char *out_bin, bool release, bool verbose);

#endif
