#ifndef TEAM_RELAY_H
#define TEAM_RELAY_H

#include "runner.h"

int run_relay(const RunOptions *options, const char *task, char **paths);
int run_status(const RunOptions *options, const char *id);
int run_retry(const RunOptions *options, const char *id);

#endif
