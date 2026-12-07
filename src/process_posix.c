#include "process.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static int open_pipe(int ends[2], int read_flags)
{
    if (pipe(ends) != 0) {
        return -1;
    }
    if (fcntl(ends[0], F_SETFD, FD_CLOEXEC) == -1
        || fcntl(ends[1], F_SETFD, FD_CLOEXEC) == -1
        || fcntl(ends[0], F_SETFL, read_flags) == -1) {
        return -1;
    }
    return 0;
}

static void report_start_error(int fd)
{
    char failed = 1;
    while (write(fd, &failed, 1) == -1 && errno == EINTR) {
        ;
    }
    _exit(125);
}

static void launch_child(int pipes[3][2], const char *cwd, char *const args[],
                         int input_fd)
{
    int input = input_fd == -1 ? open("/dev/null", O_RDONLY) : input_fd;
    if (input == -1 || setpgid(0, 0) == -1
        || signal(SIGPIPE, SIG_DFL) == SIG_ERR
        || (cwd != NULL && chdir(cwd) == -1)
        || dup2(input, STDIN_FILENO) == -1
        || dup2(pipes[0][1], STDOUT_FILENO) == -1
        || dup2(pipes[1][1], STDERR_FILENO) == -1) {
        report_start_error(pipes[2][1]);
    }
    if (input != STDIN_FILENO) {
        close(input);
    }
    execvp(args[0], args);
    report_start_error(pipes[2][1]);
}

int process_start(Process *process, const char *cwd, char *const args[],
                  const char *input, size_t input_size)
{
    int pipes[3][2] = {{-1, -1}, {-1, -1}, {-1, -1}};
    int result = -1;
    FILE *input_file = NULL;
    if (input != NULL) {
        input_file = tmpfile();
        if (input_file == NULL || fwrite(input, 1, input_size, input_file) != input_size
            || fseek(input_file, 0, SEEK_SET) != 0) {
            goto done;
        }
    }
    if (open_pipe(pipes[0], O_NONBLOCK) != 0
        || open_pipe(pipes[1], O_NONBLOCK) != 0
        || open_pipe(pipes[2], 0) != 0) {
        goto done;
    }

    /* The runner is single-threaded. The third pipe closes on successful exec. */
    pid_t child = fork();
    if (child == -1) {
        goto done;
    }
    if (child == 0) {
        launch_child(pipes, cwd, args, input_file == NULL ? -1 : fileno(input_file));
    }
    close(pipes[2][1]);
    pipes[2][1] = -1;
    char failed;
    ssize_t count;
    do {
        count = read(pipes[2][0], &failed, 1);
    } while (count == -1 && errno == EINTR);
    if (count != 0) {
        if (count < 0) {
            kill(-child, SIGKILL);
            kill(child, SIGKILL);
        }
        while (waitpid(child, NULL, 0) == -1 && errno == EINTR) {
            ;
        }
        goto done;
    }
    process->child = child;
    process->output[0] = pipes[0][0];
    process->output[1] = pipes[1][0];
    pipes[0][0] = pipes[1][0] = -1;
    result = 0;

done:
    if (input_file != NULL) {
        fclose(input_file);
    }
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 2; j++) {
            if (pipes[i][j] != -1) {
                close(pipes[i][j]);
            }
        }
    }
    return result;
}

int process_read(Process *process, int stream, char *buffer, size_t capacity)
{
    ssize_t count = read(process->output[stream], buffer, capacity);
    if (count == -1) {
        return errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK
            ? PROCESS_READ_IDLE : PROCESS_READ_ERROR;
    }
    return (int)count;
}

int process_status(Process *process, int *exit_code)
{
    siginfo_t info = {0};
    /* Keep the child's PID reserved until process_close has cleared the group. */
    if (waitid(P_PID, (id_t)process->child, &info, WEXITED | WNOHANG | WNOWAIT) == -1) {
        return errno == EINTR ? 0 : -1;
    }
    if (info.si_pid == 0) {
        return 0;
    }
    *exit_code = info.si_code == CLD_EXITED ? info.si_status : 128 + info.si_status;
    return 1;
}

int process_cancel(Process *process)
{
    return kill(-process->child, SIGKILL) == 0 || errno == ESRCH ? 0 : -1;
}

void process_close(Process *process)
{
    process_cancel(process);
    close(process->output[0]);
    close(process->output[1]);
    while (waitpid(process->child, NULL, 0) == -1 && errno == EINTR) {
        ;
    }
}

uint64_t process_now_ms(void)
{
    struct timespec time = {0};
    clock_gettime(CLOCK_MONOTONIC, &time);
    return (uint64_t)time.tv_sec * 1000 + (uint64_t)time.tv_nsec / 1000000;
}

void process_pause(void)
{
    const struct timespec delay = {.tv_nsec = 10000000};
    nanosleep(&delay, NULL);
}

bool process_getenv_utf8(const char *name, char **value)
{
    const char *environment = getenv(name);
    *value = environment == NULL ? NULL : strdup(environment);
    return environment == NULL || *value != NULL;
}

char *process_temp_dir(void)
{
    const char *root = getenv("TMPDIR");
    if (root == NULL || *root != '/') {
        root = "/tmp";
    }
    const char suffix[] = "/team-review-XXXXXX";
    size_t size = strlen(root) + sizeof(suffix);
    char *path = malloc(size);
    if (path != NULL) {
        snprintf(path, size, "%s%s", root, suffix);
        if (mkdtemp(path) == NULL) {
            free(path);
            path = NULL;
        }
    }
    return path;
}

void process_remove_temp_dir(const char *path)
{
    rmdir(path);
}
