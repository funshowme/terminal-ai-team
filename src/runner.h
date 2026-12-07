#ifndef TEAM_RUNNER_H
#define TEAM_RUNNER_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    const char *cwd;
    char **args;
    uint64_t timeout_ms;
    bool (*interrupted)(void);
} RunOptions;

int run_process(const RunOptions *options);

#endif
