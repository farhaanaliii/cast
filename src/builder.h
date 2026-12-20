#ifndef CAST_BUILDER_H
#define CAST_BUILDER_H

#include "manifest.h"
#include "compiler.h"
#include "dependencies.h"
#include <stddef.h>

typedef struct {
    String target_path;
    size_t compiled_count;
    size_t total_count;
} BuildResult;

typedef struct {
    const Manifest *manifest;
    const char *project_dir;
    Compiler compiler;
    bool release;
    bool verbose;
    size_t jobs;
    const ResolvedDependencies *dependencies;
    bool report_finished;
    bool show_path;
    bool write_compile_commands;
    double elapsed_before;
} Builder;

bool builder_init(Builder *b, const Manifest *manifest, const char *project_dir, bool release, bool verbose, size_t jobs, const ResolvedDependencies *dependencies, String *out_error);
void builder_free(Builder *b);

double cast_monotonic_seconds(void);
bool builder_build(const Builder *b, BuildResult *out_res, String *out_error);
bool builder_check(const Builder *b, String *out_error);
/* Depfile freshness shared by build, check, and test compiles. */
bool cast_builder_recompile_needed(const char *src, const char *obj, const char *depfile, bool force);

#endif
