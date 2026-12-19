#include "process.h"
#include "process_internal.h"
#include "array.h"
#include "str.h"
#include "buf.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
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
#endif

#ifdef _WIN32
static bool create_pipe(HANDLE *read_end, HANDLE *write_end, SECURITY_ATTRIBUTES *sa) {
    if (!CreatePipe(read_end, write_end, sa, 0)) return false;
    if (!SetHandleInformation(*read_end, HANDLE_FLAG_INHERIT, 0)) {
        CloseHandle(*read_end);
        CloseHandle(*write_end);
        return false;
    }
    return true;
}
#endif

bool cast_process_job_start(ProcessJob *job) {
#ifdef _WIN32
    HANDLE stdout_read = NULL;
    HANDLE stdout_write = NULL;
    HANDLE stderr_read = NULL;
    HANDLE stderr_write = NULL;

    SECURITY_ATTRIBUTES sa;
    sa.nLength = sizeof(SECURITY_ATTRIBUTES);
    sa.bInheritHandle = TRUE;
    sa.lpSecurityDescriptor = NULL;

    if (!create_pipe(&stdout_read, &stdout_write, &sa)) return false;
    if (!create_pipe(&stderr_read, &stderr_write, &sa)) {
        CloseHandle(stdout_read);
        CloseHandle(stdout_write);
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

        char **argv = cast_process_build_argv(job->prog.data, &job->args);
        if (!argv) _exit(127);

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

bool cast_process_job_poll_io(ProcessJob *job) {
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

bool cast_process_job_check_finished(ProcessJob *job) {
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

void cast_process_job_terminate(ProcessJob *job, bool force) {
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

