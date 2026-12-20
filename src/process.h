#ifndef CAST_PROCESS_H
#define CAST_PROCESS_H

#include "str.h"
#include "array.h"
#include <stdbool.h>
#include <stddef.h>

typedef struct {
    int exit_code;
    String stdout_buf;
    String stderr_buf;
} ProcessResult;

typedef struct {
    String prog;
    Array args;
    ProcessResult result;
    bool started;
    bool finished;
    long pid;
    int stdout_fd;
    int stderr_fd;
    void *process_handle;
    void *thread_handle;
    void *stdout_handle;
    void *stderr_handle;
    String stdout_data;
    String stderr_data;
} ProcessJob;

ProcessResult process_run(const char *cmd_prog, const Array *args);
int process_spawn_interactive(const char *cmd_prog, const Array *args);
void process_result_free(ProcessResult *res);
String process_format_cmd(const char *cmd_prog, const Array *args);
/* Print a command the way verbose builds show it: Running `...`. */
void process_print_command(const char *cmd_prog, const Array *args);

ProcessJob process_job_create(const char *cmd_prog, const Array *args);
void process_job_free(ProcessJob *job);
/* A job that never finished, or finished with a nonzero exit. */
bool process_job_failed(const ProcessJob *job);
/* Print captured child output to stderr when it is non-empty. */
void process_print_captured(const String *captured);
bool process_run_jobs(ProcessJob *jobs, size_t count, size_t max_parallel);
/* True after SIGINT/SIGTERM (or console Ctrl+C) interrupted a job
 * pool. The pool stops launching, terminates running children, and
 * reports their jobs as failed with exit code 130. */
bool process_interrupted(void);
int process_interrupt_exit_code(void);
size_t process_default_jobs(void);

#endif
