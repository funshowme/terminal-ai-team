#ifndef TEAM_RELAY_H
#define TEAM_RELAY_H

#include "agent.h"
#include "runner.h"

#include <stdbool.h>

int run_relay(const RunOptions *options, AgentKind editor, AgentKind reviewer,
              const char *task, char **paths, unsigned max_rounds);
int run_status(const RunOptions *options, const char *id);
int run_continue(const RunOptions *options, const char *id, const char *message,
                 const AgentKind *editor, const AgentKind *reviewer, unsigned max_rounds);

#endif
