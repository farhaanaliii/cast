#ifndef CAST_PROCESS_INTERNAL_H
#define CAST_PROCESS_INTERNAL_H

#include "process.h"
#include <stdbool.h>

/* Shared between process.c (job pool, interactive spawn, and
 * command formatting) and process_job.c (one job's start, output
 * polling, finish check, and termination). */
bool cast_process_job_start(ProcessJob *job);
bool cast_process_job_poll_io(ProcessJob *job);
bool cast_process_job_check_finished(ProcessJob *job);
void cast_process_job_terminate(ProcessJob *job, bool force);
char **cast_process_build_argv(const char *prog, const Array *args);

#endif
