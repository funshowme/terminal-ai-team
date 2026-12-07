#ifndef TEAM_PROCESS_H
#define TEAM_PROCESS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef _WIN32
#include <windows.h>
typedef struct {
    HANDLE child;
    HANDLE job;
    HANDLE output[2];
} Process;
#else
#include <sys/types.h>
typedef struct {
    pid_t child;
    int output[2];
} Process;
#endif

enum {
    PROCESS_READ_ERROR = -1,
    PROCESS_READ_IDLE = -2,
    PROCESS_READ_EOF = 0
};

/* On success, the caller owns the process and must close it. */
int process_start(Process *process, const char *cwd, char *const args[],
                  const char *input, size_t input_size);
int process_read(Process *process, int stream, char *buffer, size_t capacity);
/* Returns 1 for exited, 0 for running and -1 for error. */
int process_status(Process *process, int *exit_code);
int process_cancel(Process *process);
void process_close(Process *process);
uint64_t process_now_ms(void);
void process_pause(void);
/* Success gives the caller an owned UTF-8 value, or NULL if unset. */
bool process_getenv_utf8(const char *name, char **value);
/* The caller owns the returned path and removes the empty directory. */
char *process_temp_dir(void);
void process_remove_temp_dir(const char *path);

#endif
