#include "process.h"
#include "process_internal.h"
#include "array.h"
#include "str.h"
#include "colors.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <signal.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <poll.h>
#include <errno.h>
#include <time.h>
#endif

static volatile sig_atomic_t interrupted_signal = 0;

bool process_interrupted(void) {
    return interrupted_signal != 0;
}

int process_interrupt_exit_code(void) {
    return interrupted_signal != 0 ? 128 + (int)interrupted_signal : 0;
}

#ifdef _WIN32
static BOOL WINAPI console_ctrl_handler(DWORD ctrl_type) {
    if (ctrl_type == CTRL_C_EVENT || ctrl_type == CTRL_BREAK_EVENT) {
        interrupted_signal = SIGINT;
        return TRUE;
    }
    return FALSE;
}
#else
static void signal_handler(int sig) {
    interrupted_signal = sig;
}
#endif

ProcessJob process_job_create(const char *cmd_prog, const Array *args) {
    ProcessJob job;
    job.prog = string_create(cmd_prog);
    job.args = string_array_create();
    if (args) string_array_append_all(&job.args, args);
    job.result.exit_code = -1;
    job.result.stdout_buf = string_create(NULL);
    job.result.stderr_buf = string_create(NULL);
    job.started = false;
    job.finished = false;
    job.pid = 0;
    job.stdout_fd = -1;
    job.stderr_fd = -1;
    job.process_handle = NULL;
    job.thread_handle = NULL;
    job.stdout_handle = NULL;
    job.stderr_handle = NULL;
    job.stdout_data = string_create(NULL);
    job.stderr_data = string_create(NULL);
    return job;
}

void process_job_free(ProcessJob *job) {
    string_free(&job->prog);
    string_array_free(&job->args);
    process_result_free(&job->result);
    string_free(&job->stdout_data);
    string_free(&job->stderr_data);
}

bool process_job_failed(const ProcessJob *job) {
    return !job->finished || job->result.exit_code != 0;
}

void process_print_captured(const String *captured) {
    if (captured->len > 0) fprintf(stderr, "%s\n", captured->data);
}

size_t process_default_jobs(void) {
#ifdef _WIN32
    SYSTEM_INFO info;
    GetSystemInfo(&info);
    if (info.dwNumberOfProcessors > 0) return (size_t)info.dwNumberOfProcessors;
    return 1;
#else
    long count = sysconf(_SC_NPROCESSORS_ONLN);
    if (count > 0) return (size_t)count;
    return 1;
#endif
}

static long monotonic_ms(void) {
#ifdef _WIN32
    return (long)GetTickCount64();
#else
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (long)now.tv_sec * 1000L + now.tv_nsec / 1000000L;
#endif
}

bool process_run_jobs(ProcessJob *jobs, size_t count, size_t max_parallel) {
    if (count == 0) return true;
    if (max_parallel == 0) max_parallel = 1;

    size_t next = 0;
    size_t running = 0;
    size_t finished = 0;
    bool failed = false;
    bool terminate_sent = false;
    bool kill_sent = false;
    long terminate_at_ms = 0;
#ifdef _WIN32
    SetConsoleCtrlHandler(console_ctrl_handler, TRUE);
#else
    struct sigaction action;
    struct sigaction old_int;
    struct sigaction old_term;
    memset(&action, 0, sizeof(action));
    action.sa_handler = signal_handler;
    sigemptyset(&action.sa_mask);
    sigaction(SIGINT, &action, &old_int);
    sigaction(SIGTERM, &action, &old_term);
#endif

    while (finished < count) {
        if (process_interrupted() && !terminate_sent) {
            failed = true;
            terminate_sent = true;
            terminate_at_ms = monotonic_ms();
            for (size_t i = 0; i < count; i++) cast_process_job_terminate(&jobs[i], false);
        }
        if (terminate_sent && !kill_sent && running > 0) {
            long now_ms = monotonic_ms();
            if (now_ms - terminate_at_ms > 2000) {
                kill_sent = true;
                for (size_t i = 0; i < count; i++) cast_process_job_terminate(&jobs[i], true);
            }
        }
        while (!failed && next < count && running < max_parallel) {
            ProcessJob *job = &jobs[next];
            next++;
            if (!cast_process_job_start(job)) {
                job->started = false;
                job->finished = true;
                job->result.exit_code = -1;
                finished++;
                failed = true;
            } else {
                running++;
            }
        }

        if (running == 0) break;

        bool progress = false;
        for (size_t i = 0; i < count; i++) {
            ProcessJob *job = &jobs[i];
            if (!job->started || job->finished) continue;
            if (cast_process_job_poll_io(job)) progress = true;
            if (cast_process_job_check_finished(job)) {
                running--;
                finished++;
                if (job->result.exit_code != 0) failed = true;
                progress = true;
            }
        }

        if (!progress) {
#ifdef _WIN32
            Sleep(1);
#else
            struct timespec delay = { .tv_sec = 0, .tv_nsec = 1000000 };
            nanosleep(&delay, NULL);
#endif
        }
    }

    for (size_t i = 0; i < count; i++) {
        if (!jobs[i].started && !jobs[i].finished) {
            jobs[i].finished = true;
            jobs[i].result.exit_code = process_interrupted() ? process_interrupt_exit_code() : -1;
        }
    }
#ifdef _WIN32
    SetConsoleCtrlHandler(console_ctrl_handler, FALSE);
#else
    sigaction(SIGINT, &old_int, NULL);
    sigaction(SIGTERM, &old_term, NULL);
#endif
    return !failed && finished == count;
}

ProcessResult process_run(const char *cmd_prog, const Array *args) {
    ProcessJob job = process_job_create(cmd_prog, args);
    process_run_jobs(&job, 1, 1);
    ProcessResult res = job.result;
    job.result.stdout_buf = string_create(NULL);
    job.result.stderr_buf = string_create(NULL);
    process_job_free(&job);
    return res;
}

char **cast_process_build_argv(const char *prog, const Array *args) {
    size_t num_args = args ? args->len : 0;
    char **argv = (char **)malloc((num_args + 2) * sizeof(char *));
    if (!argv) return NULL;
    argv[0] = (char *)(uintptr_t)prog;
    for (size_t i = 0; i < num_args; i++) {
        argv[i + 1] = (char *)array_get(args, i);
    }
    argv[num_args + 1] = NULL;
    return argv;
}

int process_spawn_interactive(const char *cmd_prog, const Array *args) {
#ifdef _WIN32
    STARTUPINFOA si;
    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);

    PROCESS_INFORMATION pi;
    ZeroMemory(&pi, sizeof(pi));

    String cmdline = process_format_cmd(cmd_prog, args);
    BOOL success = CreateProcessA(NULL, cmdline.data, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi);
    string_free(&cmdline);

    if (!success) return -1;

    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD exit_code = 0;
    GetExitCodeProcess(pi.hProcess, &exit_code);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return (int)exit_code;
#else
    pid_t pid = fork();
    if (pid < 0) return -1;

    if (pid == 0) {
        signal(SIGINT, SIG_DFL);
        signal(SIGTERM, SIG_DFL);
        char **argv = cast_process_build_argv(cmd_prog, args);
        if (!argv) _exit(127);

        execvp(cmd_prog, argv);
        perror("execvp");
        _exit(127);
    }

    void (*old_int)(int) = signal(SIGINT, SIG_IGN);
    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
    }
    signal(SIGINT, old_int);

    if (WIFEXITED(status)) return WEXITSTATUS(status);
    if (WIFSIGNALED(status)) return 128 + WTERMSIG(status);
    return -1;
#endif
}

void process_result_free(ProcessResult *res) {
    string_free(&res->stdout_buf);
    string_free(&res->stderr_buf);
    res->exit_code = -1;
}

static void append_escaped_arg(String *out, const char *arg) {
    /* MSYS2 and Cygwin programs expand braces and globs in unquoted
     * arguments when a native Windows process launches them, which
     * mangles arguments like refs/tags/v1.0.0^{commit} passed to
     * MSYS2 git. Quote those characters too, the same set git's own
     * Windows quoting uses. */
    bool needs_quotes = strpbrk(arg, " \t\n\v\"*?{'") != NULL || *arg == '\0';
    if (!needs_quotes) {
        string_append_str(out, arg);
        return;
    }

    string_append_char(out, '"');
    size_t slashes = 0;
    for (const char *p = arg; *p; p++) {
        if (*p == '\\') {
            slashes++;
        } else if (*p == '"') {
            for (size_t i = 0; i < slashes * 2 + 1; i++) {
                string_append_char(out, '\\');
            }
            slashes = 0;
            string_append_char(out, '"');
        } else {
            for (size_t i = 0; i < slashes; i++) {
                string_append_char(out, '\\');
            }
            slashes = 0;
            string_append_char(out, *p);
        }
    }
    for (size_t i = 0; i < slashes * 2; i++) {
        string_append_char(out, '\\');
    }
    string_append_char(out, '"');
}

String process_format_cmd(const char *cmd_prog, const Array *args) {
    String formatted = string_create(NULL);
    append_escaped_arg(&formatted, cmd_prog);

    if (args) {
        for (size_t i = 0; i < args->len; i++) {
            const char *arg = (const char *)array_get(args, i);
            string_append_char(&formatted, ' ');
            append_escaped_arg(&formatted, arg);
        }
    }

    return formatted;
}

void process_print_command(const char *cmd_prog, const Array *args) {
    String formatted = process_format_cmd(cmd_prog, args);
    print_status("Running", COLOR_BOLD_GREEN, "`%s`", formatted.data);
    string_free(&formatted);
}
