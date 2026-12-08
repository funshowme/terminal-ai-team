#include "run_store.h"
#include "json.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { RECORD_LIMIT = 8 * 1024 * 1024, PATH_LIMIT = 1 << 20 };

static const char *const statuses[] = {"running", "edit_failed", "review_failed", "succeeded", "canceled", "handoff_limit"};
static const char *const stages[] = {"edit", "diff", "review", "done"};

const char *run_status_name(RunStatus status)
{
    return statuses[status];
}

const char *run_stage_name(RunStage stage)
{
    return stages[stage];
}

bool run_can_retry(const RunRecord *record)
{
    return record->status == RUN_REVIEW_FAILED
        || (record->status == RUN_CANCELED && record->stage == RUN_REVIEW);
}

static char *join_path(const char *directory, const char *name)
{
    Buffer path = {0};
    if (buffer_append_text(&path, directory, PATH_LIMIT)
        && buffer_append_text(&path, "/", PATH_LIMIT)
        && buffer_append_text(&path, name, PATH_LIMIT)) {
        return path.data;
    }
    free(path.data);
    return NULL;
}

bool run_store_open(RunStore *store, const char *git_directory, bool create)
{
    char *team = join_path(git_directory, "team");
    if (team == NULL) {
        return false;
    }
    store->directory = join_path(team, "runs");
    store->lock_path = join_path(team, "active.lock");
    store->latest_path = join_path(team, "latest");
    bool ok = store->directory != NULL && store->lock_path != NULL && store->latest_path != NULL;
    if (ok && create) {
        ok = run_files_mkdir(team) && run_files_mkdir(store->directory);
    }
    free(team);
    return ok;
}

void run_store_close(RunStore *store)
{
    free(store->directory);
    free(store->lock_path);
    free(store->latest_path);
}

bool run_id_valid(const char *id)
{
    if (strlen(id) != RUN_ID_LENGTH || id[8] != 'T' || id[15] != '-' || id[25] != '-') {
        return false;
    }
    const char digits[] = "0123456789";
    return strspn(id, digits) == 8 && strspn(id + 9, digits) == 6
        && strspn(id + 16, digits) == 9 && strspn(id + 26, digits) == 3;
}

static char *record_path(const RunStore *store, const char *id, const char *suffix)
{
    char name[RUN_ID_LENGTH + sizeof(".json.tmp")];
    snprintf(name, sizeof(name), "%s%s", id, suffix);
    return join_path(store->directory, name);
}

bool run_record_create(RunRecord *record, const RunStore *store, AgentKind editor,
                       AgentKind reviewer, const char *task, const char *head, char **paths)
{
    char prefix[16];
    long nanos = 0;
    if (!run_files_utc_now(record->created_at, prefix, &nanos)) {
        return false;
    }
    /* The caller holds the repo lock. Use a suffix if the clock repeats. */
    bool available = false;
    for (unsigned sequence = 0; sequence < 1000; sequence++) {
        snprintf(record->id, sizeof(record->id), "%s-%09ld-%03u", prefix, nanos, sequence);
        char *path = record_path(store, record->id, ".json");
        if (path == NULL) {
            return false;
        }
        Buffer probe = {0};
        int result = run_file_read(path, &probe, RECORD_LIMIT);
        free(probe.data);
        free(path);
        if (result < 0) {
            return false;
        }
        if (result == 1) {
            available = true;
            break;
        }
    }
    if (!available) {
        return false;
    }
    record->editor = editor;
    record->reviewer = reviewer;
    record->task = copy_text(task);
    record->head = copy_text(head);
    size_t count = 0;
    while (paths[count] != NULL) {
        count++;
    }
    record->paths = calloc(count + 1, sizeof(*record->paths));
    if (record->task == NULL || record->head == NULL || record->paths == NULL) {
        return false;
    }
    for (size_t i = 0; i < count; i++) {
        record->paths[i] = copy_text(paths[i]);
        if (record->paths[i] == NULL) {
            return false;
        }
    }
    return true;
}

static RunTurn *new_turn(RunRecord *record)
{
    size_t count = record->turn_count + 1;
    RunTurn *turns = realloc(record->turns, count * sizeof(*turns));
    if (turns == NULL) {
        return NULL;
    }
    record->turns = turns;
    RunTurn *turn = &turns[record->turn_count++];
    *turn = (RunTurn){0};
    return turn;
}

bool run_add_turn(RunRecord *record, const char *role, const char *agent, const char *session,
                  const char *status, int code, const char *handoff, const char *message)
{
    RunTurn *turn = new_turn(record);
    if (turn == NULL) {
        return false;
    }
    turn->round = record->round;
    turn->exit_code = code;
    turn->role = copy_text(role);
    turn->agent = copy_text(agent);
    turn->status = copy_text(status);
    turn->session_id = session ? copy_text(session) : NULL;
    turn->handoff_to = handoff ? copy_text(handoff) : NULL;
    const char *text = message ? message : "";
    size_t length = strlen(text);
    /* Keep full user instructions; older reviews need only a timeline summary. */
    if (strcmp(role, "review") == 0 && length > 4096) {
        length = 4096;
        while (((unsigned char)text[length] & 0xc0) == 0x80) {
            length--;
        }
    }
    turn->message = malloc(length + 1);
    if (turn->message) {
        memcpy(turn->message, text, length);
        turn->message[length] = '\0';
    }
    return turn->role && turn->agent && turn->status && turn->message
        && (!session || turn->session_id) && (!handoff || turn->handoff_to);
}

void run_record_free(RunRecord *record)
{
    if (record->paths != NULL) {
        for (size_t i = 0; record->paths[i] != NULL; i++) {
            free(record->paths[i]);
        }
    }
    for (size_t i = 0; i < record->turn_count; i++) {
        RunTurn *turn = &record->turns[i];
        free(turn->role);
        free(turn->agent);
        free(turn->session_id);
        free(turn->status);
        free(turn->handoff_to);
        free(turn->message);
    }
    free(record->turns);
    free(record->paths);
    free(record->task);
    free(record->head);
    free(record->editor_id);
    free(record->reviewer_id);
    free(record->error);
    free(record->review);
    *record = (RunRecord){0};
}

static bool write_text(Buffer *body, const char *text)
{
    return buffer_append_text(body, text, RECORD_LIMIT);
}

static bool write_string(Buffer *body, const char *text)
{
    if (text == NULL) {
        return write_text(body, "null");
    }
    if (!write_text(body, "\"")) {
        return false;
    }
    const char *chunk = text;
    for (const char *p = text; *p != '\0'; p++) {
        unsigned char c = (unsigned char)*p;
        if (c < 32 || c == '\\' || c == '"') {
            char escaped[7];
            const char controls[] = "\b\f\n\r\t";
            const char *control = strchr(controls, c);
            if (control != NULL) {
                escaped[0] = '\\';
                escaped[1] = "bfnrt"[control - controls];
                escaped[2] = '\0';
            } else if (c < 32) {
                snprintf(escaped, sizeof(escaped), "\\u%04x", (unsigned)c);
            } else {
                escaped[0] = '\\';
                escaped[1] = *p;
                escaped[2] = '\0';
            }
            if (!buffer_append(body, chunk, (size_t)(p - chunk), RECORD_LIMIT)
                || !write_text(body, escaped)) {
                return false;
            }
            chunk = p + 1;
        }
    }
    return write_text(body, chunk) && write_text(body, "\"");
}

static bool write_record(Buffer *body, const RunRecord *record)
{
    const struct { const char *key; const char *value; } fields[] = {
        {"run_id", record->id}, {"status", run_status_name(record->status)},
        {"stage", run_stage_name(record->stage)},
        {"editor", agent_kind_name(record->editor)},
        {"reviewer", agent_kind_name(record->reviewer)},
        {"task", record->task}, {"head", record->head},
        {"editor_session_id", record->editor_id}, {"reviewer_session_id", record->reviewer_id},
        {"error", record->error}, {"review", record->review},
        {"created_at", record->created_at}, {"updated_at", record->updated_at}
    };
    if (!write_text(body, "{")) {
        return false;
    }
    for (size_t i = 0; i < sizeof(fields) / sizeof(fields[0]); i++) {
        if (!write_text(body, "\n  ") || !write_string(body, fields[i].key)
            || !write_text(body, ": ") || !write_string(body, fields[i].value)
            || !write_text(body, ",")) {
            return false;
        }
    }
    char numbers[96];
    snprintf(numbers, sizeof(numbers), "\n  \"exit_code\": %d,\n  \"retry_count\": %u,\n  \"paths\": [",
             record->exit_code, record->retry_count);
    if (!write_text(body, numbers)) {
        return false;
    }
    for (size_t i = 0; record->paths[i] != NULL; i++) {
        if ((i != 0 && !write_text(body, ", ")) || !write_string(body, record->paths[i])) {
            return false;
        }
    }
    char rounds[160];
    snprintf(rounds, sizeof(rounds),
             "],\n  \"round\": %u, \"max_rounds\": %u, \"round_limit\": %u,\n  \"turns\": [",
             record->round, record->max_rounds, record->round_limit);
    if (!write_text(body, rounds)) {
        return false;
    }
    for (size_t i = 0; i < record->turn_count; i++) {
        const RunTurn *turn = &record->turns[i];
        snprintf(numbers, sizeof(numbers), "%s\n    {\"round\": %u, \"exit_code\": %d",
                 i ? "," : "", turn->round, turn->exit_code);
        if (!write_text(body, numbers)) {
            return false;
        }
        const struct { const char *key, *value; } fields[] = {
            {"role", turn->role}, {"agent", turn->agent}, {"session_id", turn->session_id},
            {"status", turn->status}, {"handoff_to", turn->handoff_to}, {"message", turn->message}
        };
        for (size_t j = 0; j < sizeof(fields) / sizeof(fields[0]); j++) {
            if (!write_text(body, ", ") || !write_string(body, fields[j].key)
                || !write_text(body, ": ") || !write_string(body, fields[j].value)) {
                return false;
            }
        }
        if (!write_text(body, "}")) {
            return false;
        }
    }
    return write_text(body, "]\n}\n");
}

bool run_record_save(RunRecord *record, const RunStore *store)
{
    char *path = record_path(store, record->id, ".json");
    char *temporary = record_path(store, record->id, ".json.tmp");
    Buffer body = {0};
    long nanos = 0;
    bool saved = path != NULL && temporary != NULL
        && run_files_utc_now(record->updated_at, NULL, &nanos)
        && write_record(&body, record) && run_file_replace(path, temporary, &body);
    if (saved && record->retry_count == 0 && record->stage == RUN_EDIT
        && record->status == RUN_RUNNING) {
        Buffer latest = {0};
        Buffer temp_path = {0};
        if (buffer_append_text(&latest, record->id, 64)
            && buffer_append_text(&latest, "\n", 64)
            && buffer_append_text(&temp_path, store->latest_path, PATH_LIMIT)
            && buffer_append_text(&temp_path, ".tmp", PATH_LIMIT)) {
            saved = run_file_replace(store->latest_path, temp_path.data, &latest);
        } else {
            saved = false;
        }
        free(latest.data);
        free(temp_path.data);
    }
    free(path);
    free(temporary);
    free(body.data);
    return saved;
}

static int enum_index(Json object, const char *key, const char *const *names, size_t count)
{
    char *text = json_string(json_member(object, key));
    int value = -1;
    if (text != NULL) {
        for (size_t i = 0; i < count; i++) {
            if (strcmp(text, names[i]) == 0) {
                value = (int)i;
                break;
            }
        }
    }
    free(text);
    return value;
}

static bool read_uint(Json object, const char *key, unsigned *out)
{
    Json value = json_member(object, key);
    unsigned result = 0;
    if (value.begin == NULL || value.begin == value.end) {
        return false;
    }
    for (const char *p = value.begin; p < value.end; p++) {
        if (*p < '0' || *p > '9' || result > (UINT_MAX - (unsigned)(*p - '0')) / 10) {
            return false;
        }
        result = result * 10 + (unsigned)(*p - '0');
    }
    *out = result;
    return true;
}

static bool read_string(Json object, const char *key, char **out)
{
    Json value = json_member(object, key);
    *out = json_string(value);
    return *out != NULL || json_is(value, "null");
}

static bool read_paths(Json object, RunRecord *record)
{
    Json items = json_items(json_member(object, "paths"));
    if (items.begin == NULL) {
        return false;
    }
    size_t count = 0, capacity = 0;
    for (Json path = json_next(&items); path.begin != NULL; path = json_next(&items)) {
        if (count + 1 >= capacity) {
            size_t next = capacity == 0 ? 8 : capacity * 2;
            char **paths = realloc(record->paths, next * sizeof(*paths));
            if (paths == NULL) {
                return false;
            }
            record->paths = paths;
            capacity = next;
        }
        record->paths[count] = json_string(path);
        record->paths[count + 1] = NULL;
        if (record->paths[count] == NULL) {
            return false;
        }
        count++;
    }
    return count != 0;
}

static bool read_time(Json object, const char *key, char output[RUN_TIME_LENGTH + 1])
{
    char *value = json_string(json_member(object, key));
    bool valid = value != NULL && strlen(value) == RUN_TIME_LENGTH
        && strspn(value, "0123456789-:TZ") == RUN_TIME_LENGTH;
    if (valid) {
        memcpy(output, value, RUN_TIME_LENGTH + 1);
    }
    free(value);
    return valid;
}

static bool read_agent_field(Json object, const char *key, AgentKind fallback, AgentKind *out)
{
    Json value = json_member(object, key);
    if (value.begin == NULL) {
        *out = fallback;
        return true;
    }
    char *text = json_string(value);
    bool ok = text != NULL && agent_kind_parse(text, out);
    free(text);
    return ok;
}

static bool read_session_field(Json object, const char *primary, const char *legacy, char **out)
{
    Json value = json_member(object, primary);
    if (value.begin == NULL) {
        value = json_member(object, legacy);
    }
    *out = json_string(value);
    return *out != NULL || json_is(value, "null");
}

static bool read_timeline(RunRecord *record, Json object)
{
    record->round = record->max_rounds = record->round_limit = 1;
    Json turns = json_member(object, "turns");
    if (!turns.begin) {
        return true;
    }
    Json items = json_items(turns);
    if (!items.begin || !read_uint(object, "round", &record->round) || !record->round
        || !read_uint(object, "max_rounds", &record->max_rounds) || !record->max_rounds
        || record->max_rounds > 10 || !read_uint(object, "round_limit", &record->round_limit)
        || record->round_limit < record->round
        || record->round_limit - record->round >= record->max_rounds) {
        return false;
    }
    for (Json item = json_next(&items); item.begin; item = json_next(&items)) {
        RunTurn *turn = new_turn(record);
        unsigned code;
        if (!turn || !read_uint(item, "round", &turn->round) || !turn->round
            || turn->round > record->round || !read_uint(item, "exit_code", &code)
            || code > INT_MAX || !read_string(item, "role", &turn->role) || !turn->role
            || !read_string(item, "agent", &turn->agent) || !turn->agent
            || !read_string(item, "session_id", &turn->session_id)
            || !read_string(item, "status", &turn->status) || !turn->status
            || !read_string(item, "handoff_to", &turn->handoff_to)
            || !read_string(item, "message", &turn->message) || !turn->message) {
            return false;
        }
        turn->exit_code = (int)code;
    }
    return true;
}

static bool read_record(RunRecord *record, Json object, const char *id)
{
    int status = enum_index(object, "status", statuses, sizeof(statuses) / sizeof(statuses[0]));
    int stage = enum_index(object, "stage", stages, sizeof(stages) / sizeof(stages[0]));
    char *stored_id = json_string(json_member(object, "run_id"));
    bool same_id = stored_id != NULL && strcmp(id, stored_id) == 0;
    free(stored_id);
    unsigned exit_code;
    AgentKind editor = AGENT_CODEX;
    AgentKind reviewer = AGENT_CLAUDE;
    if (!same_id || status < 0 || stage < 0
        || !read_agent_field(object, "editor", AGENT_CODEX, &editor)
        || !read_agent_field(object, "reviewer", AGENT_CLAUDE, &reviewer)
        || !read_uint(object, "exit_code", &exit_code) || exit_code > INT_MAX
        || !read_uint(object, "retry_count", &record->retry_count)
        || !read_string(object, "task", &record->task) || record->task == NULL
        || !read_string(object, "head", &record->head) || record->head == NULL
        || !read_session_field(object, "editor_session_id", "codex_session_id", &record->editor_id)
        || !read_session_field(object, "reviewer_session_id", "claude_session_id", &record->reviewer_id)
        || !read_string(object, "error", &record->error)
        || !read_string(object, "review", &record->review)
        || !read_time(object, "created_at", record->created_at)
        || !read_time(object, "updated_at", record->updated_at)
        || !read_timeline(record, object) || !read_paths(object, record)) {
        return false;
    }
    size_t head_length = strlen(record->head);
    if ((head_length != 40 && head_length != 64)
        || strspn(record->head, "0123456789abcdef") != head_length) {
        return false;
    }
    memcpy(record->id, id, sizeof(record->id));
    record->status = (RunStatus)status;
    record->stage = (RunStage)stage;
    record->editor = editor;
    record->reviewer = reviewer;
    record->exit_code = (int)exit_code;
    return true;
}

int run_record_read(RunRecord *record, const RunStore *store, const char *id)
{
    if (!run_id_valid(id)) {
        return 1;
    }
    char *path = record_path(store, id, ".json");
    if (path == NULL) {
        return -1;
    }
    Buffer body = {0};
    int result = run_file_read(path, &body, RECORD_LIMIT);
    if (result == 0 && (body.size == 0 || memchr(body.data, '\0', body.size) != NULL
                       || !read_record(record, json_parse(body.data), id))) {
        run_record_free(record);
        result = -1;
    }
    free(path);
    free(body.data);
    return result;
}

static void remember_recent(void *context, const char *name)
{
    if (strlen(name) != RUN_ID_LENGTH + 5 || strcmp(name + RUN_ID_LENGTH, ".json") != 0) {
        return;
    }
    char id[RUN_ID_LENGTH + 1];
    memcpy(id, name, RUN_ID_LENGTH);
    id[RUN_ID_LENGTH] = '\0';
    if (!run_id_valid(id)) {
        return;
    }
    RecentRuns *recent = context;
    size_t position = 0;
    while (position < recent->count && strcmp(recent->ids[position], id) > 0) {
        position++;
    }
    if (position == RUN_RECENT_COUNT) {
        return;
    }
    if (recent->count < RUN_RECENT_COUNT) {
        recent->count++;
    }
    memmove(recent->ids + position + 1, recent->ids + position,
            (recent->count - position - 1) * sizeof(recent->ids[0]));
    memcpy(recent->ids[position], id, sizeof(id));
}

int run_store_recent(const RunStore *store, RecentRuns *recent)
{
    int result = run_files_list(store->directory, remember_recent, recent);
    return result < 0 ? -1 : 0;
}
