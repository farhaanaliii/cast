#include "process.h"
#include "array.h"
#include "str.h"
#include "buf.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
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

ProcessResult process_run(const char *cmd_prog, const Array *args) {
    ProcessResult res;
    res.exit_code = -1;
    res.stdout_buf = string_create(NULL);
    res.stderr_buf = string_create(NULL);

#ifdef _WIN32
    HANDLE stdout_read = NULL;
    HANDLE stdout_write = NULL;
    HANDLE stderr_read = NULL;
    HANDLE stderr_write = NULL;

    SECURITY_ATTRIBUTES sa;
    sa.nLength = sizeof(SECURITY_ATTRIBUTES);
    sa.bInheritHandle = TRUE;
    sa.lpSecurityDescriptor = NULL;

    if (!CreatePipe(&stdout_read, &stdout_write, &sa, 0)) {
        return res;
    }
    if (!SetHandleInformation(stdout_read, HANDLE_FLAG_INHERIT, 0)) {
        CloseHandle(stdout_read);
        CloseHandle(stdout_write);
        return res;
    }

    if (!CreatePipe(&stderr_read, &stderr_write, &sa, 0)) {
        CloseHandle(stdout_read);
        CloseHandle(stdout_write);
        return res;
    }
    if (!SetHandleInformation(stderr_read, HANDLE_FLAG_INHERIT, 0)) {
        CloseHandle(stdout_read);
        CloseHandle(stdout_write);
        CloseHandle(stderr_read);
        CloseHandle(stderr_write);
        return res;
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

    String cmdline = process_format_cmd(cmd_prog, args);

    BOOL success = CreateProcessA(
        NULL,
        cmdline.data,
        NULL,
        NULL,
        TRUE,
        0,
        NULL,
        NULL,
        &si,
        &pi
    );

    string_free(&cmdline);
    CloseHandle(stdout_write);
    CloseHandle(stderr_write);

    if (!success) {
        CloseHandle(stdout_read);
        CloseHandle(stderr_read);
        return res;
    }

    Buffer out_buf = buffer_create(1024);
    Buffer err_buf = buffer_create(1024);
    char tmp[512];
    DWORD bytes_read = 0;
    DWORD bytes_avail = 0;
    bool out_closed = false;
    bool err_closed = false;

    while (!out_closed || !err_closed) {
        bool read_any = false;

        if (!out_closed) {
            if (PeekNamedPipe(stdout_read, NULL, 0, NULL, &bytes_avail, NULL) && bytes_avail > 0) {
                if (ReadFile(stdout_read, tmp, sizeof(tmp), &bytes_read, NULL) && bytes_read > 0) {
                    buffer_append(&out_buf, tmp, (size_t)bytes_read);
                    read_any = true;
                }
            } else if (WaitForSingleObject(pi.hProcess, 0) == WAIT_OBJECT_0) {
                while (ReadFile(stdout_read, tmp, sizeof(tmp), &bytes_read, NULL) && bytes_read > 0) {
                    buffer_append(&out_buf, tmp, (size_t)bytes_read);
                }
                out_closed = true;
            }
        }

        if (!err_closed) {
            if (PeekNamedPipe(stderr_read, NULL, 0, NULL, &bytes_avail, NULL) && bytes_avail > 0) {
                if (ReadFile(stderr_read, tmp, sizeof(tmp), &bytes_read, NULL) && bytes_read > 0) {
                    buffer_append(&err_buf, tmp, (size_t)bytes_read);
                    read_any = true;
                }
            } else if (WaitForSingleObject(pi.hProcess, 0) == WAIT_OBJECT_0) {
                while (ReadFile(stderr_read, tmp, sizeof(tmp), &bytes_read, NULL) && bytes_read > 0) {
                    buffer_append(&err_buf, tmp, (size_t)bytes_read);
                }
                err_closed = true;
            }
        }

        if (!read_any && (!out_closed || !err_closed)) {
            Sleep(5);
        }
    }

    CloseHandle(stdout_read);
    CloseHandle(stderr_read);

    WaitForSingleObject(pi.hProcess, INFINITE);

    DWORD exit_code = 0;
    if (GetExitCodeProcess(pi.hProcess, &exit_code)) {
        res.exit_code = (int)exit_code;
    }

    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);

    char *out_str = buffer_to_cstring(&out_buf);
    char *err_str = buffer_to_cstring(&err_buf);

    string_append_str(&res.stdout_buf, out_str);
    string_append_str(&res.stderr_buf, err_str);

    buffer_free(&out_buf);
    buffer_free(&err_buf);
#else
    int stdout_pipe[2];
    int stderr_pipe[2];

    if (pipe(stdout_pipe) != 0) {
        return res;
    }
    if (pipe(stderr_pipe) != 0) {
        close(stdout_pipe[0]);
        close(stdout_pipe[1]);
        return res;
    }

    pid_t pid = fork();
    if (pid < 0) {
        close(stdout_pipe[0]); close(stdout_pipe[1]);
        close(stderr_pipe[0]); close(stderr_pipe[1]);
        return res;
    }

    if (pid == 0) {
        close(stdout_pipe[0]);
        close(stderr_pipe[0]);

        dup2(stdout_pipe[1], STDOUT_FILENO);
        dup2(stderr_pipe[1], STDERR_FILENO);

        close(stdout_pipe[1]);
        close(stderr_pipe[1]);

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

    close(stdout_pipe[1]);
    close(stderr_pipe[1]);

    Buffer out_buf = buffer_create(1024);
    Buffer err_buf = buffer_create(1024);
    char tmp[512];

    struct pollfd fds[2];
    fds[0].fd = stdout_pipe[0];
    fds[0].events = POLLIN;
    fds[1].fd = stderr_pipe[0];
    fds[1].events = POLLIN;

    int active_fds = 2;
    while (active_fds > 0) {
        int poll_res = poll(fds, 2, -1);
        if (poll_res < 0) {
            if (errno == EINTR) continue;
            break;
        }

        for (int i = 0; i < 2; i++) {
            if (fds[i].fd == -1) continue;

            if (fds[i].revents & (POLLIN | POLLHUP | POLLERR)) {
                ssize_t bytes = read(fds[i].fd, tmp, sizeof(tmp));
                if (bytes > 0) {
                    if (i == 0) {
                        buffer_append(&out_buf, tmp, (size_t)bytes);
                    } else {
                        buffer_append(&err_buf, tmp, (size_t)bytes);
                    }
                } else if (bytes == 0 || (bytes < 0 && errno != EAGAIN && errno != EINTR)) {
                    close(fds[i].fd);
                    fds[i].fd = -1;
                    active_fds--;
                }
            }
        }
    }

    if (fds[0].fd != -1) close(fds[0].fd);
    if (fds[1].fd != -1) close(fds[1].fd);

    int status = 0;
    waitpid(pid, &status, 0);

    if (WIFEXITED(status)) {
        res.exit_code = WEXITSTATUS(status);
    } else if (WIFSIGNALED(status)) {
        res.exit_code = 128 + WTERMSIG(status);
    }

    char *out_str = buffer_to_cstring(&out_buf);
    char *err_str = buffer_to_cstring(&err_buf);

    string_append_str(&res.stdout_buf, out_str);
    string_append_str(&res.stderr_buf, err_str);

    buffer_free(&out_buf);
    buffer_free(&err_buf);
#endif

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

    BOOL success = CreateProcessA(
        NULL,
        cmdline.data,
        NULL,
        NULL,
        FALSE,
        0,
        NULL,
        NULL,
        &si,
        &pi
    );

    string_free(&cmdline);

    if (!success) {
        return -1;
    }

    WaitForSingleObject(pi.hProcess, INFINITE);

    DWORD exit_code = 0;
    GetExitCodeProcess(pi.hProcess, &exit_code);

    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);

    return (int)exit_code;
#else
    pid_t pid = fork();
    if (pid < 0) {
        return -1;
    }

    if (pid == 0) {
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

    int status = 0;
    waitpid(pid, &status, 0);

    if (WIFEXITED(status)) {
        return WEXITSTATUS(status);
    } else if (WIFSIGNALED(status)) {
        return 128 + WTERMSIG(status);
    }

    return -1;
#endif
}

void process_result_free(ProcessResult *res) {
    string_free(&res->stdout_buf);
    string_free(&res->stderr_buf);
    res->exit_code = -1;
}

static void append_escaped_arg(String *out, const char *arg) {
    bool needs_quotes = strpbrk(arg, " \t\n\v\"") != NULL || *arg == '\0';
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
