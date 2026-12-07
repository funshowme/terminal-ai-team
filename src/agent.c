#include "agent.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

enum { MAX_REVIEW_BYTES = 4 * 1024 * 1024 };

static const struct {
    const char *name;
    const char *display;
    const char *bin_env;
    const char *model_env;
    const char *default_bin;
} agent_specs[] = {
    {"codex", "Codex", "TEAM_CODEX", "TEAM_CODEX_MODEL", "codex"},
    {"claude", "Claude Code", "TEAM_CLAUDE", "TEAM_CLAUDE_MODEL", "claude"},
    {"agy", "agy", "TEAM_AGY", "TEAM_AGY_MODEL", "agy"},
    {"opencode", "OpenCode", "TEAM_OPENCODE", "TEAM_OPENCODE_MODEL", "opencode"}
};

bool agent_kind_parse(const char *text, AgentKind *out)
{
    if (text == NULL) {
        return false;
    }
    for (size_t i = 0; i < sizeof(agent_specs) / sizeof(agent_specs[0]); i++) {
        if (strcmp(text, agent_specs[i].name) == 0) {
            *out = (AgentKind)i;
            return true;
        }
    }
    return false;
}

const char *agent_kind_name(AgentKind kind)
{
    return agent_specs[kind].name;
}

const char *agent_kind_display(AgentKind kind)
{
    return agent_specs[kind].display;
}

const char *agent_bin_env(AgentKind kind)
{
    return agent_specs[kind].bin_env;
}

const char *agent_model_env(AgentKind kind)
{
    return agent_specs[kind].model_env;
}

const char *agent_default_bin(AgentKind kind)
{
    return agent_specs[kind].default_bin;
}

void agent_state_destroy(AgentState *agent)
{
    free(agent->id);
    free(agent->review);
    free(agent->review_buf.data);
    free(agent->line.data);
    free(agent->diagnostic.data);
    *agent = (AgentState){0};
}

void agent_classify(AgentState *agent, const char *message)
{
    if (message == NULL) {
        return;
    }
    char lower[8192];
    size_t i = 0;
    for (; message[i] != '\0' && i < sizeof(lower) - 1; i++) {
        lower[i] = (char)tolower((unsigned char)message[i]);
    }
    lower[i] = '\0';
    agent->auth |= strstr(lower, "not logged in") != NULL
        || strstr(lower, "not authenticated") != NULL || strstr(lower, "unauthorized") != NULL
        || strstr(lower, "authentication") != NULL || strstr(lower, "invalid api key") != NULL
        || strstr(lower, "please run /login") != NULL || strstr(lower, "please log in") != NULL
        || strstr(lower, "login required") != NULL || strstr(lower, "auth_required") != NULL
        || strstr(lower, "401") != NULL;
    agent->quota |= strstr(lower, "quota") != NULL || strstr(lower, "rate limit") != NULL
        || strstr(lower, "rate_limit") != NULL || strstr(lower, "usage limit") != NULL
        || strstr(lower, "hit your limit") != NULL || strstr(lower, "out of credits") != NULL
        || strstr(lower, "credit balance") != NULL || strstr(lower, "429") != NULL
        || strstr(lower, "budget") != NULL;
    agent->model |= strstr(lower, "model_not_found") != NULL
        || strstr(lower, "model_not_in_accessible_catalog") != NULL;
    agent->certificate |= strstr(lower, "certificate") != NULL
        && (strstr(lower, "ssl") != NULL || strstr(lower, "tls") != NULL
            || strstr(lower, "verify") != NULL);
}

static void classify_json(AgentState *agent, Json value)
{
    char *message = json_string(value);
    if (message != NULL) {
        agent_classify(agent, message);
    } else if (value.begin != NULL) {
        char raw[8192];
        size_t length = (size_t)(value.end - value.begin);
        if (length >= sizeof(raw)) {
            length = sizeof(raw) - 1;
        }
        memcpy(raw, value.begin, length);
        raw[length] = '\0';
        agent_classify(agent, raw);
    }
    free(message);
}

static void record_id(AgentState *agent, Json value)
{
    char *id = json_string(value);
    if (id == NULL || *id == '\0' || strlen(id) > 128
        || id[strspn(id, "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz_-")] != '\0'
        || (agent->id != NULL && strcmp(agent->id, id) != 0)) {
        agent->invalid = true;
    } else if (agent->id == NULL) {
        agent->id = id;
        return;
    }
    free(id);
}

static void record_optional_id(AgentState *agent, Json value)
{
    if (json_has_string(value)) {
        record_id(agent, value);
    }
}

static void append_review_chunk(AgentState *agent, const char *text)
{
    if (text == NULL || *text == '\0') {
        return;
    }
    if (agent->review_buf.size > 0 && agent->review_buf.data[agent->review_buf.size - 1] != '\n'
        && text[0] != '\n') {
        buffer_append_text(&agent->review_buf, "\n", MAX_REVIEW_BYTES);
    }
    buffer_append_text(&agent->review_buf, text, MAX_REVIEW_BYTES);
}

static void handle_codex(AgentState *agent, Json event, Json type)
{
    if (json_is(type, "\"thread.started\"")) {
        record_id(agent, json_member(event, "thread_id"));
    } else if (json_is(type, "\"item.completed\"")) {
        if (agent->role == AGENT_ROLE_REVIEWER) {
            Json item = json_member(event, "item");
            Json item_type = json_member(item, "type");
            if (json_is(item_type, "\"agent_message\"") || json_is(item_type, "\"message\"")) {
                char *text = json_string(json_member(item, "text"));
                append_review_chunk(agent, text);
                free(text);
            }
        }
    } else if (json_is(type, "\"turn.completed\"")) {
        agent->completed = true;
    } else if (json_is(type, "\"turn.failed\"") || json_is(type, "\"error\"")) {
        if (json_is(type, "\"turn.failed\"")) {
            agent->failed = true;
        }
        Json error = json_member(event, "error");
        classify_json(agent, json_member(event, "message"));
        classify_json(agent, json_member(error, "message"));
        classify_json(agent, json_member(error, "code"));
    }
}

static void handle_claude(AgentState *agent, Json event, Json type)
{
    Json subtype = json_member(event, "subtype");
    if (json_is(type, "\"system\"") && json_is(subtype, "\"init\"")) {
        record_id(agent, json_member(event, "session_id"));
        agent->initialized = true;
        if (agent->role == AGENT_ROLE_REVIEWER) {
            agent->unsafe = !json_empty_array(json_member(event, "tools"))
                || !json_empty_array(json_member(event, "mcp_servers"));
        }
    } else if (json_is(type, "\"result\"")) {
        record_id(agent, json_member(event, "session_id"));
        if (agent->completed || !agent->initialized) {
            agent->invalid = true;
        }
        agent->completed = true;
        agent->failed = !json_is(subtype, "\"success\"")
            || !json_is(json_member(event, "is_error"), "false");
        Json review = json_member(event, "result");
        if (agent->failed) {
            classify_json(agent, review);
            classify_json(agent, subtype);
            classify_json(agent, json_member(event, "errors"));
        } else {
            free(agent->review);
            agent->review = json_string(review);
        }
    } else if (json_is(type, "\"rate_limit_event\"")) {
        Json info = json_member(event, "rate_limit_info");
        agent->quota |= json_is(json_member(info, "status"), "\"rejected\"");
    } else if (json_is(type, "\"assistant\"")) {
        classify_json(agent, json_member(event, "error"));
    }
}

static void record_agy_id(AgentState *agent, Json event)
{
    Json sid = json_member(event, "session_id");
    if (json_has_string(sid)) {
        record_id(agent, sid);
        return;
    }
    Json cid = json_member(event, "conversation_id");
    if (json_has_string(cid)) {
        record_id(agent, cid);
    }
}

static void handle_agy(AgentState *agent, Json event, Json type)
{
    Json subtype = json_member(event, "subtype");
    record_agy_id(agent, event);
    if (json_is(type, "\"system\"") && json_is(subtype, "\"init\"")) {
        agent->initialized = true;
    } else if (json_is(type, "\"result\"")) {
        if (agent->completed) {
            agent->invalid = true;
        }
        agent->completed = true;
        Json is_error = json_member(event, "is_error");
        bool has_error = json_is(is_error, "true")
            || (json_has_string(subtype) && !json_is(subtype, "\"success\""));
        agent->failed |= has_error;
        Json review = json_member(event, "result");
        if (!json_has_string(review)) {
            review = json_member(event, "text");
        }
        if (agent->failed) {
            classify_json(agent, review);
            classify_json(agent, subtype);
            classify_json(agent, json_member(event, "error"));
            classify_json(agent, json_member(event, "errors"));
        } else if (json_has_string(review)) {
            free(agent->review);
            agent->review = json_string(review);
        }
    } else if (json_is(type, "\"assistant\"") || json_is(type, "\"text\"")) {
        classify_json(agent, json_member(event, "error"));
        if (agent->role == AGENT_ROLE_REVIEWER) {
            char *text = json_string(json_member(event, "text"));
            if (text == NULL) {
                text = json_string(json_member(json_member(event, "message"), "content"));
            }
            append_review_chunk(agent, text);
            free(text);
        }
    } else if (json_is(type, "\"error\"") || json_is(type, "\"turn.failed\"")) {
        agent->failed = true;
        Json error = json_member(event, "error");
        classify_json(agent, json_member(event, "message"));
        classify_json(agent, error);
        classify_json(agent, json_member(error, "message"));
    } else if (json_is(type, "\"rate_limit_event\"")) {
        Json info = json_member(event, "rate_limit_info");
        agent->quota |= json_is(json_member(info, "status"), "\"rejected\"");
    }
}

static void handle_opencode(AgentState *agent, Json event, Json type)
{
    Json sid = json_member(event, "sessionID");
    if (!json_has_string(sid)) {
        sid = json_member(event, "session_id");
    }
    record_optional_id(agent, sid);
    Json part = json_member(event, "part");
    if (json_is(type, "\"step_start\"")) {
        agent->initialized = true;
    } else if (json_is(type, "\"text\"")) {
        char *text = json_string(json_member(part, "text"));
        if (text == NULL) {
            text = json_string(json_member(event, "text"));
        }
        if (agent->role == AGENT_ROLE_REVIEWER) {
            append_review_chunk(agent, text);
        }
        free(text);
    } else if (json_is(type, "\"step_finish\"")) {
        Json reason = json_member(part, "reason");
        if (json_is(reason, "\"error\"")) {
            agent->failed = true;
        } else {
            agent->completed = true;
        }
    } else if (json_is(type, "\"error\"")) {
        agent->failed = true;
        Json error = json_member(event, "error");
        Json data = json_member(error, "data");
        classify_json(agent, json_member(event, "message"));
        classify_json(agent, error);
        classify_json(agent, json_member(error, "message"));
        classify_json(agent, json_member(data, "message"));
    }
}

bool agent_handle_event(AgentState *agent, Json event, Json type)
{
    switch (agent->kind) {
    case AGENT_CODEX:
        handle_codex(agent, event, type);
        break;
    case AGENT_CLAUDE:
        handle_claude(agent, event, type);
        break;
    case AGENT_AGY:
        handle_agy(agent, event, type);
        break;
    case AGENT_OPENCODE:
        handle_opencode(agent, event, type);
        break;
    }
    return !agent->unsafe;
}

void agent_finalize_review(AgentState *agent)
{
    if (agent->review == NULL && agent->review_buf.size > 0) {
        agent->review = copy_text(agent->review_buf.data);
    }
}

bool agent_succeeded(const AgentState *agent, int exit_code)
{
    bool has_review = agent->role != AGENT_ROLE_REVIEWER
        || (agent->review != NULL && agent->review[strspn(agent->review, " \t\r\n")] != '\0');
    return exit_code == 0 && !agent->invalid && !agent->failed && agent->completed
        && agent->id != NULL && has_review;
}

static bool push_arg(char **argv, size_t *count, size_t capacity, const char *value)
{
    if (*count + 1 >= capacity) {
        return false;
    }
    argv[(*count)++] = (char *)value;
    argv[*count] = NULL;
    return true;
}

size_t agent_build_args(AgentKind kind, AgentRole role, const char *binary,
                        const char *model, const char *review_instructions,
                        char **argv, size_t capacity)
{
    size_t n = 0;
    bool has_model = model != NULL && *model != '\0';
    const char *exe = (binary != NULL && *binary != '\0') ? binary : agent_default_bin(kind);
    if (!push_arg(argv, &n, capacity, exe)) {
        return 0;
    }

    switch (kind) {
    case AGENT_CODEX:
        push_arg(argv, &n, capacity, "--ask-for-approval");
        push_arg(argv, &n, capacity, "never");
        push_arg(argv, &n, capacity, "exec");
        push_arg(argv, &n, capacity, "--json");
        push_arg(argv, &n, capacity, "--sandbox");
        if (role == AGENT_ROLE_EDITOR) {
            push_arg(argv, &n, capacity, "workspace-write");
        } else {
            push_arg(argv, &n, capacity, "read-only");
            push_arg(argv, &n, capacity, "--skip-git-repo-check");
        }
        if (has_model) {
            push_arg(argv, &n, capacity, "--model");
            push_arg(argv, &n, capacity, model);
        }
        push_arg(argv, &n, capacity, "-");
        break;

    case AGENT_CLAUDE:
        push_arg(argv, &n, capacity, "-p");
        push_arg(argv, &n, capacity, "--output-format");
        push_arg(argv, &n, capacity, "stream-json");
        push_arg(argv, &n, capacity, "--verbose");
        if (role == AGENT_ROLE_EDITOR) {
            push_arg(argv, &n, capacity, "--permission-mode");
            push_arg(argv, &n, capacity, "acceptEdits");
            push_arg(argv, &n, capacity, "--allowedTools");
            push_arg(argv, &n, capacity, "Edit,Write,Read");
        } else {
            push_arg(argv, &n, capacity, "--restricted");
            push_arg(argv, &n, capacity, "--tools");
            push_arg(argv, &n, capacity, "");
            push_arg(argv, &n, capacity, "--strict-mcp-config");
            push_arg(argv, &n, capacity, "--mcp-config");
            push_arg(argv, &n, capacity, "{\"mcpServers\":{}}");
            push_arg(argv, &n, capacity, "--disallowedTools");
            push_arg(argv, &n, capacity, "mcp__*");
            push_arg(argv, &n, capacity, "--disable-slash-commands");
            push_arg(argv, &n, capacity, "--settings");
            push_arg(argv, &n, capacity, "{\"disableAllHooks\":true}");
            push_arg(argv, &n, capacity, "--system-prompt");
            push_arg(argv, &n, capacity, review_instructions);
        }
        if (has_model) {
            push_arg(argv, &n, capacity, "--model");
            push_arg(argv, &n, capacity, model);
        }
        break;

    case AGENT_AGY:
        push_arg(argv, &n, capacity, "--output-format");
        push_arg(argv, &n, capacity, "stream-json");
        push_arg(argv, &n, capacity, "--disable-slash-commands");
        push_arg(argv, &n, capacity, "--mode");
        push_arg(argv, &n, capacity, role == AGENT_ROLE_EDITOR ? "accept-edits" : "plan");
        if (has_model) {
            push_arg(argv, &n, capacity, "--model");
            push_arg(argv, &n, capacity, model);
        }
        push_arg(argv, &n, capacity, "-p");
        push_arg(argv, &n, capacity, "-");
        break;

    case AGENT_OPENCODE:
        push_arg(argv, &n, capacity, "run");
        push_arg(argv, &n, capacity, "--format");
        push_arg(argv, &n, capacity, "json");
        push_arg(argv, &n, capacity, "--archived");
        if (role == AGENT_ROLE_EDITOR) {
            push_arg(argv, &n, capacity, "--auto");
        } else {
            push_arg(argv, &n, capacity, "--agent");
            push_arg(argv, &n, capacity, "plan");
        }
        if (has_model) {
            push_arg(argv, &n, capacity, "--model");
            push_arg(argv, &n, capacity, model);
        }
        break;
    }

    return n;
}
