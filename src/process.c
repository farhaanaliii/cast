#include "process.h"
#include "array.h"
#include "str.h"
#include "buf.h"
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
    if (args) {
        for (size_t i = 0; i < args->len; i++) {
            string_array_push(&job.args, (const char *)array_get(args, i));
        }
    }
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
    job.stdout_data = buffer_create(1024);
    job.stderr_data = buffer_create(1024);
    return job;
}

void process_job_free(ProcessJob *job) {
    string_free(&job->prog);
    string_array_free(&job->args);
    process_result_free(&job->result);
    buffer_free(&job->stdout_data);
    buffer_free(&job->stderr_data);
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

static bool job_start(ProcessJob *job) {
#ifdef _WIN32
    HANDLE stdout_read = NULL;
    HANDLE stdout_write = NULL;
    HANDLE stderr_read = NULL;
    HANDLE stderr_write = NULL;

    SECURITY_ATTRIBUTES sa;
    sa.nLength = sizeof(SECURITY_ATTRIBUTES);
    sa.bInheritHandle = TRUE;
    sa.lpSecurityDescriptor = NULL;

    if (!CreatePipe(&stdout_read, &stdout_write, &sa, 0)) return false;
    if (!SetHandleInformation(stdout_read, HANDLE_FLAG_INHERIT, 0)) {
        CloseHandle(stdout_read);
        CloseHandle(stdout_write);
        return false;
    }
    if (!CreatePipe(&stderr_read, &stderr_write, &sa, 0)) {
        CloseHandle(stdout_read);
        CloseHandle(stdout_write);
        return false;
    }
    if (!SetHandleInformation(stderr_read, HANDLE_FLAG_INHERIT, 0)) {
        CloseHandle(stdout_read);
        CloseHandle(stdout_write);
        CloseHandle(stderr_read);
        CloseHandle(stderr_write);
        return false;
    }

    STARTUPINFOA si;
    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    si.hStdOutput = stdout_write;
    si.hStdError = stderr_write;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    si.dwFlags |= STARTF_USESTDHANDLES;

    PROCESS_INFORMATION pi;
    ZeroMemory(&pi, sizeof(pi));

    String cmdline = process_format_cmd(job->prog.data, &job->args);
    BOOL success = CreateProcessA(NULL, cmdline.data, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi);
    string_free(&cmdline);
    CloseHandle(stdout_write);
    CloseHandle(stderr_write);

    if (!success) {
        CloseHandle(stdout_read);
        CloseHandle(stderr_read);
        return false;
    }

    job->process_handle = pi.hProcess;
    job->thread_handle = pi.hThread;
    job->stdout_handle = stdout_read;
    job->stderr_handle = stderr_read;
    job->started = true;
    return true;
#else
    int stdout_pipe[2];
    int stderr_pipe[2];

    if (pipe(stdout_pipe) != 0) return false;
    if (pipe(stderr_pipe) != 0) {
        close(stdout_pipe[0]);
        close(stdout_pipe[1]);
        return false;
    }

    pid_t pid = fork();
    if (pid < 0) {
        close(stdout_pipe[0]);
        close(stdout_pipe[1]);
        close(stderr_pipe[0]);
        close(stderr_pipe[1]);
        return false;
    }

    if (pid == 0) {
        signal(SIGINT, SIG_DFL);
        signal(SIGTERM, SIG_DFL);
        close(stdout_pipe[0]);
        close(stderr_pipe[0]);
        dup2(stdout_pipe[1], STDOUT_FILENO);
        dup2(stderr_pipe[1], STDERR_FILENO);
        close(stdout_pipe[1]);
        close(stderr_pipe[1]);

        size_t num_args = job->args.len;
        char **argv = (char **)malloc((num_args + 2) * sizeof(char *));
        if (!argv) _exit(127);
        argv[0] = job->prog.data;
        for (size_t i = 0; i < num_args; i++) {
            argv[i + 1] = (char *)array_get(&job->args, i);
        }
        argv[num_args + 1] = NULL;

        execvp(job->prog.data, argv);
        perror("execvp");
        _exit(127);
    }

    close(stdout_pipe[1]);
    close(stderr_pipe[1]);
    job->pid = (long)pid;
    job->stdout_fd = stdout_pipe[0];
    job->stderr_fd = stderr_pipe[0];
    job->started = true;
    return true;
#endif
}

static bool job_poll_io(ProcessJob *job) {
    bool progress = false;
    char tmp[4096];
#ifdef _WIN32
    HANDLE handles[2] = { (HANDLE)job->stdout_handle, (HANDLE)job->stderr_handle };
    for (int i = 0; i < 2; i++) {
        if (!handles[i]) continue;
        DWORD bytes_avail = 0;
        DWORD bytes_read = 0;
        if (PeekNamedPipe(handles[i], NULL, 0, NULL, &bytes_avail, NULL) && bytes_avail > 0) {
            DWORD to_read = bytes_avail < sizeof(tmp) ? bytes_avail : (DWORD)sizeof(tmp);
            if (ReadFile(handles[i], tmp, to_read, &bytes_read, NULL) && bytes_read > 0) {
                buffer_append(i == 0 ? &job->stdout_data : &job->stderr_data, tmp, (size_t)bytes_read);
                progress = true;
            }
        } else if (WaitForSingleObject((HANDLE)job->process_handle, 0) == WAIT_OBJECT_0) {
            while (ReadFile(handles[i], tmp, sizeof(tmp), &bytes_read, NULL) && bytes_read > 0) {
                buffer_append(i == 0 ? &job->stdout_data : &job->stderr_data, tmp, (size_t)bytes_read);
            }
            CloseHandle(handles[i]);
            if (i == 0) job->stdout_handle = NULL;
            else job->stderr_handle = NULL;
            progress = true;
        }
    }
#else
    int fds[2] = { job->stdout_fd, job->stderr_fd };
    for (int i = 0; i < 2; i++) {
        if (fds[i] < 0) continue;
        struct pollfd pfd;
        pfd.fd = fds[i];
        pfd.events = POLLIN;
        pfd.revents = 0;
        int poll_res = poll(&pfd, 1, 0);
        if (poll_res > 0 && (pfd.revents & (POLLIN | POLLHUP | POLLERR))) {
            ssize_t bytes = read(fds[i], tmp, sizeof(tmp));
            if (bytes > 0) {
                buffer_append(i == 0 ? &job->stdout_data : &job->stderr_data, tmp, (size_t)bytes);
                progress = true;
            } else if (bytes == 0 || (bytes < 0 && errno != EAGAIN && errno != EINTR)) {
                close(fds[i]);
                if (i == 0) job->stdout_fd = -1;
                else job->stderr_fd = -1;
                progress = true;
            }
        }
    }
#endif
    return progress;
}

static bool job_check_finished(ProcessJob *job) {
    if (job->finished) return true;
#ifdef _WIN32
    if (job->stdout_handle || job->stderr_handle) return false;
    WaitForSingleObject((HANDLE)job->process_handle, INFINITE);
    DWORD exit_code = 0;
    if (GetExitCodeProcess((HANDLE)job->process_handle, &exit_code)) {
        job->result.exit_code = (int)exit_code;
    }
    CloseHandle((HANDLE)job->process_handle);
    CloseHandle((HANDLE)job->thread_handle);
    job->process_handle = NULL;
    job->thread_handle = NULL;
#else
    if (job->pid > 0) {
        int status = 0;
        pid_t waited = waitpid((pid_t)job->pid, &status, WNOHANG);
        if (waited == (pid_t)job->pid) {
            if (WIFEXITED(status)) {
                job->result.exit_code = WEXITSTATUS(status);
            } else if (WIFSIGNALED(status)) {
                job->result.exit_code = 128 + WTERMSIG(status);
            }
            job->pid = 0;
        } else if (waited < 0 && errno != EINTR) {
            job->pid = 0;
        }
    }
    if (job->pid > 0) return false;
    if (job->stdout_fd >= 0 || job->stderr_fd >= 0) return false;
#endif
    char *out_str = buffer_to_cstring(&job->stdout_data);
    char *err_str = buffer_to_cstring(&job->stderr_data);
    string_clear(&job->result.stdout_buf);
    string_clear(&job->result.stderr_buf);
    string_append_str(&job->result.stdout_buf, out_str);
    string_append_str(&job->result.stderr_buf, err_str);
    job->finished = true;
    return true;
}

static void job_terminate(ProcessJob *job, bool force) {
    if (!job->started || job->finished) return;
#ifdef _WIN32
    (void)force;
    if (job->process_handle) {
        TerminateProcess((HANDLE)job->process_handle, 130);
    }
#else
    if (job->pid > 0) {
        kill((pid_t)job->pid, force ? SIGKILL : SIGTERM);
    }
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
#ifdef _WIN32
            terminate_at_ms = (long)GetTickCount64();
#else
            struct timespec now;
            clock_gettime(CLOCK_MONOTONIC, &now);
            terminate_at_ms = (long)now.tv_sec * 1000L + now.tv_nsec / 1000000L;
#endif
            for (size_t i = 0; i < count; i++) job_terminate(&jobs[i], false);
        }
        if (terminate_sent && !kill_sent && running > 0) {
            long now_ms;
#ifdef _WIN32
            now_ms = (long)GetTickCount64();
#else
            struct timespec now;
            clock_gettime(CLOCK_MONOTONIC, &now);
            now_ms = (long)now.tv_sec * 1000L + now.tv_nsec / 1000000L;
#endif
            if (now_ms - terminate_at_ms > 2000) {
                kill_sent = true;
                for (size_t i = 0; i < count; i++) job_terminate(&jobs[i], true);
            }
        }
        while (!failed && next < count && running < max_parallel) {
            ProcessJob *job = &jobs[next];
            next++;
            if (!job_start(job)) {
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
            if (job_poll_io(job)) progress = true;
            if (job_check_finished(job)) {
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
        size_t num_args = (args ? args->len : 0);
        char **argv = (char **)malloc((num_args + 2) * sizeof(char *));
        if (!argv) _exit(127);
        argv[0] = (char *)(uintptr_t)cmd_prog;
        for (size_t i = 0; i < num_args; i++) {
            argv[i + 1] = (char *)array_get(args, i);
        }
        argv[num_args + 1] = NULL;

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
