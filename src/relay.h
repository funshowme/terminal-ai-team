#ifndef TEAM_RELAY_H
#define TEAM_RELAY_H

#include "agent.h"
#include "runner.h"

#include <stdbool.h>

int run_relay(const RunOptions *options, AgentKind editor, AgentKind reviewer,
              const char *task, char **paths);
int run_status(const RunOptions *options, const char *id);
int run_retry(const RunOptions *options, const char *id, bool override_reviewer,
              AgentKind reviewer);

#endif
