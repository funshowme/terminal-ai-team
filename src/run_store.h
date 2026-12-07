#ifndef TEAM_RUN_STORE_H
#define TEAM_RUN_STORE_H

#include "agent.h"
#include "run_files.h"

enum { RUN_ID_LENGTH = 29, RUN_TIME_LENGTH = 20, RUN_RECENT_COUNT = 5 };

typedef enum { RUN_RUNNING, RUN_EDIT_FAILED, RUN_REVIEW_FAILED, RUN_SUCCEEDED, RUN_CANCELED, RUN_HANDOFF_LIMIT } RunStatus;
typedef enum { RUN_EDIT, RUN_DIFF, RUN_REVIEW, RUN_DONE } RunStage;

typedef struct {
    unsigned round;
    int exit_code;
    char *role, *agent, *session_id, *status, *handoff_to, *message;
} RunTurn;

typedef struct {
    unsigned round, max_rounds, round_limit;
    RunTurn *turns;
    size_t turn_count;
    char id[RUN_ID_LENGTH + 1];
    char created_at[RUN_TIME_LENGTH + 1], updated_at[RUN_TIME_LENGTH + 1];
    RunStatus status;
    RunStage stage;
    AgentKind editor;
    AgentKind reviewer;
    char *task, *head, **paths;
    char *editor_id, *reviewer_id, *error, *review;
    int exit_code;
    unsigned retry_count;
} RunRecord;

typedef struct {
    char *directory;
    char *lock_path;
    char *latest_path;
} RunStore;

typedef struct {
    char ids[RUN_RECENT_COUNT][RUN_ID_LENGTH + 1];
    size_t count;
} RecentRuns;

const char *run_status_name(RunStatus status);
const char *run_stage_name(RunStage stage);
bool run_can_retry(const RunRecord *record);

bool run_id_valid(const char *id);
bool run_store_open(RunStore *store, const char *git_directory, bool create);
void run_store_close(RunStore *store);
bool run_record_create(RunRecord *record, const RunStore *store, AgentKind editor,
                       AgentKind reviewer, const char *task, const char *head, char **paths);
bool run_add_turn(RunRecord *record, const char *role, const char *agent, const char *session,
                  const char *status, int code, const char *handoff, const char *message);
void run_record_free(RunRecord *record);

/* Read/list return 0 on success (including an empty list), 1 for an unknown ID, -1 on error. */
int run_record_read(RunRecord *record, const RunStore *store, const char *id);
int run_store_recent(const RunStore *store, RecentRuns *recent);
bool run_record_save(RunRecord *record, const RunStore *store);

#endif
