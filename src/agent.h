#ifndef TEAM_AGENT_H
#define TEAM_AGENT_H

#include "buffer.h"
#include "json.h"

#include <stdbool.h>
#include <stddef.h>

typedef enum {
    AGENT_CODEX,
    AGENT_CLAUDE,
    AGENT_AGY,
    AGENT_OPENCODE
} AgentKind;

typedef enum {
    AGENT_ROLE_EDITOR,
    AGENT_ROLE_REVIEWER
} AgentRole;

typedef struct {
    AgentKind kind;
    AgentRole role;
    bool completed;
    bool failed;
    bool unsafe;
    bool initialized;
    bool invalid;
    bool quota;
    bool auth;
    bool model;
    bool certificate;
    const char *error;
    char *id;
    char *review;
    Buffer review_buf;
    Buffer line;
    Buffer diagnostic;
} AgentState;

bool agent_kind_parse(const char *text, AgentKind *out);
const char *agent_kind_name(AgentKind kind);
const char *agent_kind_display(AgentKind kind);
const char *agent_bin_env(AgentKind kind);
const char *agent_model_env(AgentKind kind);
const char *agent_default_bin(AgentKind kind);

void agent_state_destroy(AgentState *agent);
void agent_classify(AgentState *agent, const char *message);
bool agent_handle_event(AgentState *agent, Json event, Json type);
void agent_finalize_review(AgentState *agent);
bool agent_succeeded(const AgentState *agent, int exit_code);

/* Fills a NULL-terminated argv array (caller supplies capacity >= 24).
 * binary, model, and review_instructions must outlive argv. */
size_t agent_build_args(AgentKind kind, AgentRole role, const char *binary,
                        const char *model, const char *review_instructions,
                        char **argv, size_t capacity);

#endif
