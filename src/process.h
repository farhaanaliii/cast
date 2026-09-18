#ifndef CAST_PROCESS_H
#define CAST_PROCESS_H

#include "str.h"
#include "array.h"
#include <stdbool.h>

typedef struct {
    int exit_code;
    String stdout_buf;
    String stderr_buf;
} ProcessResult;

ProcessResult process_run(const char *cmd_prog, const Array *args);
int process_spawn_interactive(const char *cmd_prog, const Array *args);
void process_result_free(ProcessResult *res);
String process_format_cmd(const char *cmd_prog, const Array *args);

#endif
