#include "process.h"
#include "buf.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <fcntl.h>

ProcessResult process_run(const char *cmd_prog, const Array *args) {
    ProcessResult res;
    res.exit_code = -1;
    res.stdout_buf = string_create(NULL);
    res.stderr_buf = string_create(NULL);

    int stdout_pipe[2];
    int stderr_pipe[2];

    if (pipe(stdout_pipe) != 0 || pipe(stderr_pipe) != 0) {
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
        char **argv = malloc((num_args + 2) * sizeof(char *));
        argv[0] = (char *)cmd_prog;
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
    ssize_t bytes;

    while ((bytes = read(stdout_pipe[0], tmp, sizeof(tmp))) > 0) {
        buffer_append(&out_buf, tmp, (size_t)bytes);
    }
    while ((bytes = read(stderr_pipe[0], tmp, sizeof(tmp))) > 0) {
        buffer_append(&err_buf, tmp, (size_t)bytes);
    }

    close(stdout_pipe[0]);
    close(stderr_pipe[0]);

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

    return res;
}

void process_result_free(ProcessResult *res) {
    string_free(&res->stdout_buf);
    string_free(&res->stderr_buf);
    res->exit_code = -1;
}

String process_format_cmd(const char *cmd_prog, const Array *args) {
    String formatted = string_create(NULL);
    if (strchr(cmd_prog, ' ')) {
        string_append_fmt(&formatted, "\"%s\"", cmd_prog);
    } else {
        string_append_str(&formatted, cmd_prog);
    }

    if (args) {
        for (size_t i = 0; i < args->len; i++) {
            const char *arg = (const char *)array_get(args, i);
            if (strchr(arg, ' ')) {
                string_append_fmt(&formatted, " \"%s\"", arg);
            } else {
                string_append_fmt(&formatted, " %s", arg);
            }
        }
    }

    return formatted;
}
