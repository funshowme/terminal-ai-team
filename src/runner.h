#ifndef TEAM_RUNNER_H
#define TEAM_RUNNER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    const char *cwd;
    char **args;
    uint64_t timeout_ms;
    bool (*interrupted)(void);
    const char *input;
    size_t input_size;
    /* Optional output consumer. Return false to stop the process. */
    bool (*output)(void *context, int stream, const char *bytes, size_t length);
    void *context;
} RunOptions;

int run_process(const RunOptions *options);

#endif
