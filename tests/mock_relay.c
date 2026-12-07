#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#include <wchar.h>
#else
#include <signal.h>
#include <time.h>
#include <unistd.h>
#endif

static const char *flag_value(char **args, const char *flag)
{
    for (size_t i = 1; args[i] != NULL; i++) {
        if (strcmp(args[i], flag) == 0) {
            return args[i + 1];
        }
    }
    return NULL;
}

static int has_flag(char **args, const char *flag)
{
    for (size_t i = 1; args[i] != NULL; i++) {
        if (strcmp(args[i], flag) == 0) {
            return 1;
        }
    }
    return 0;
}

static int write_file(const char *path, const char *text)
{
    FILE *file = fopen(path, "wb");
    if (file == NULL) {
        return 1;
    }
    int written = fputs(text, file);
    return fclose(file) != 0 || written == EOF;
}

static int has_unicode_model(char **args)
{
#ifdef _WIN32
    (void)args;
    /* The runner quotes each argument. Read the original command line in UTF-16. */
    return wcsstr(GetCommandLineW(), L"\"--model\" \"\u6a21\u578b \u8986\u5beb\"") != NULL;
#else
    const char *model = flag_value(args, "--model");
    return model != NULL && strcmp(model, u8"\u6a21\u578b \u8986\u5beb") == 0;
#endif
}

static int check_isolated_review_input(const char *input)
{
    FILE *project_file = fopen("selected data.txt", "rb");
    if (project_file != NULL) {
        fclose(project_file);
        return 20;
    }
    if (!strstr(input, "change the fixture & keep quotes")
        || !strstr(input, "-original") || !strstr(input, "+updated with \"quotes\"")
        || strstr(input, "OUT_OF_SCOPE") || strstr(input, "private.txt")) {
        return 21;
    }
    return 0;
}

static int codex_editor(const char *test, const char *input, char **args)
{
    const char *sandbox = flag_value(args, "--sandbox");
    if (sandbox == NULL || strcmp(sandbox, "workspace-write") != 0
        || flag_value(args, "--json") == NULL || !strstr(input, "change the fixture & keep quotes")
        || !strstr(input, "selected data.txt") || strstr(input, "OUT_OF_SCOPE")) {
        return 10;
    }
    if (strcmp(test, "codex_unicode_override") == 0 && !has_unicode_model(args)) {
        return 14;
    }
    if (strcmp(test, "auth") == 0) {
        fputs("Not logged in; run the login command\n", stderr);
        return 1;
    }
    puts("{\"type\":\"thread.started\",\"thread_id\":\"codex-fixture\"}");
    if (strcmp(test, "quota") == 0) {
        puts("{\"type\":\"turn.failed\",\"error\":{\"message\":\"Usage limit reached\"}}");
        return 0;
    }
    if (strcmp(test, "timeout") == 0 || strcmp(test, "interrupt") == 0) {
        fflush(stdout);
#ifdef _WIN32
        Sleep(5000);
#else
        if (strcmp(test, "interrupt") == 0 && kill(getppid(), SIGINT) != 0) {
            return 13;
        }
        const struct timespec delay = {.tv_sec = 5};
        nanosleep(&delay, NULL);
#endif
        return 11;
    }
    if (strcmp(test, "no_diff") != 0
        && (write_file("selected data.txt", "updated with \"quotes\"\n") != 0
            || write_file("private.txt", "OUT_OF_SCOPE\n") != 0)) {
        return 12;
    }
    if (strcmp(test, "no_terminal_event") != 0) {
        puts("{\"type\":\"turn.completed\",\"usage\":{\"input_tokens\":1}}");
    }
    return 0;
}

static int codex_reviewer(const char *test, const char *input, char **args)
{
    (void)test;
    const char *sandbox = flag_value(args, "--sandbox");
    int check = check_isolated_review_input(input);
    if (check != 0) {
        return check;
    }
    if (sandbox == NULL || strcmp(sandbox, "read-only") != 0
        || !has_flag(args, "--skip-git-repo-check")
        || !strstr(input, "You are a code reviewer.")) {
        return 25;
    }
    puts("{\"type\":\"thread.started\",\"thread_id\":\"codex-review-1\"}");
    puts("{\"type\":\"item.completed\",\"item\":{\"id\":\"item_1\",\"type\":\"agent_message\","
         "\"text\":\"Codex review: LGTM\\nUnicode: \\u5be9\\u67e5\\u901a\\u904e\"}}");
    puts("{\"type\":\"turn.completed\",\"usage\":{\"input_tokens\":10}}");
    return 0;
}

static int claude_editor(const char *test, const char *input, char **args)
{
    (void)test;
    const char *perm = flag_value(args, "--permission-mode");
    const char *allowed = flag_value(args, "--allowedTools");
    if (perm == NULL || strcmp(perm, "acceptEdits") != 0
        || allowed == NULL || strcmp(allowed, "Edit,Write,Read") != 0
        || !strstr(input, "change the fixture & keep quotes")
        || !strstr(input, "selected data.txt")) {
        return 15;
    }
    if (write_file("selected data.txt", "updated with \"quotes\"\n") != 0
        || write_file("private.txt", "OUT_OF_SCOPE\n") != 0) {
        return 12;
    }
    puts("{\"type\":\"system\",\"subtype\":\"init\",\"session_id\":\"claude-edit-1\","
         "\"tools\":[\"Edit\",\"Write\",\"Read\"],\"mcp_servers\":[]}");
    puts("{\"type\":\"result\",\"subtype\":\"success\",\"is_error\":false,"
         "\"session_id\":\"claude-edit-1\",\"result\":\"Edited selected data.txt\"}");
    return 0;
}

static int claude_reviewer(const char *test, const char *input, char **args)
{
    const char *tools = flag_value(args, "--tools");
    const char *mcp = flag_value(args, "--mcp-config");
    int check = check_isolated_review_input(input);
    if (check != 0) {
        return check;
    }
    fputs("reviewer invoked\n", stderr);
    if (tools == NULL || *tools != '\0' || mcp == NULL || strcmp(mcp, "{\"mcpServers\":{}}") != 0
        || flag_value(args, "--restricted") == NULL || flag_value(args, "--strict-mcp-config") == NULL
        || strstr(input, "codex-fixture")) {
        return 21;
    }
    if (strcmp(test, "claude_unicode_override") == 0 && !has_unicode_model(args)) {
        return 22;
    }
    if (strcmp(test, "unsafe") == 0) {
        puts("{\"type\":\"system\",\"subtype\":\"init\",\"session_id\":\"claude-fixture\","
             "\"tools\":[\"Read\"],\"mcp_servers\":[]}");
        return 0;
    }
    const char *sid = strcmp(test, "retry_success") == 0 ? "claude-retry" : "claude-fixture";
    printf("{\"type\":\"system\",\"subtype\":\"init\",\"session_id\":\"%s\","
           "\"tools\":[],\"mcp_servers\":[]}\n", sid);
    if (strcmp(test, "handoff_limit") == 0
        || (strcmp(test, "handoff_pass") == 0 && !strstr(input, "+second edit"))) {
        if (!strstr(input, "HANDOFF: @<agent>")) {
            return 51;
        }
        puts("{\"type\":\"result\",\"subtype\":\"success\",\"is_error\":false,"
             "\"session_id\":\"claude-fixture\",\"result\":\"Review detail\\n"
             "  HANDOFF: @opencode add second line\\r\\n\"}");
        return 0;
    }
    if (strcmp(test, "invalid_handoff") == 0) {
        puts("{\"type\":\"result\",\"subtype\":\"success\",\"is_error\":false,"
             "\"session_id\":\"claude-fixture\",\"result\":\"HANDOFF: @bad fix\\n"
             "HANDOFF: @opencode  \\nquoted HANDOFF: @codex edit\"}");
        return 0;
    }
    if (strcmp(test, "review_interrupt") == 0) {
        fflush(stdout);
#ifdef _WIN32
        Sleep(5000);
#else
        if (kill(getppid(), SIGINT) != 0) {
            return 23;
        }
        const struct timespec delay = {.tv_sec = 5};
        nanosleep(&delay, NULL);
#endif
        return 24;
    }
    if (strcmp(test, "review_auth") == 0) {
        puts("{\"type\":\"result\",\"subtype\":\"error_during_execution\",\"is_error\":true,"
             "\"session_id\":\"claude-fixture\",\"errors\":[\"Not logged in\"]}");
        return 1;
    }
    if (strcmp(test, "retry_success") == 0) {
        fputs("{\"type\":\"result\",\"subtype\":\"success\",\"is_error\":false,"
              "\"session_id\":\"claude-retry\",\"result\":\"Retry review passed"
              "\\nUnicode: \\u91cd\\u8a66\\u6210\\u529f\"}", stdout);
        return 0;
    }
    fputs("{\"type\":\"result\",\"subtype\":\"success\",\"is_error\":false,"
          "\"session_id\":\"claude-fixture\",\"result\":\"Checked \\\"quotes\\\""
          "\\nUnicode: \\u6e2c\\u8a66 \\ud83d\\ude00\"}", stdout);
    return 0;
}

static int agy_mock(const char *test, const char *input, char **args)
{
    const char *fmt = flag_value(args, "--output-format");
    const char *mode = flag_value(args, "--mode");
    if (fmt == NULL || strcmp(fmt, "stream-json") != 0
        || !has_flag(args, "--disable-slash-commands")
        || !has_flag(args, "-p") || mode == NULL) {
        return 30;
    }
    if (strcmp(test, "agy_opencode_unicode") == 0 && !has_unicode_model(args)) {
        return 31;
    }
    if (strcmp(mode, "accept-edits") == 0) {
        if (!strstr(input, "change the fixture & keep quotes")
            || !strstr(input, "selected data.txt")) {
            return 32;
        }
        if (write_file("selected data.txt", "updated with \"quotes\"\n") != 0
            || write_file("private.txt", "OUT_OF_SCOPE\n") != 0) {
            return 12;
        }
        puts("{\"type\":\"system\",\"subtype\":\"init\",\"conversation_id\":\"agy-edit-1\"}");
        puts("{\"type\":\"result\",\"subtype\":\"success\",\"is_error\":false,"
             "\"conversation_id\":\"agy-edit-1\",\"result\":\"agy edited file\"}");
        return 0;
    }
    if (strcmp(mode, "plan") == 0) {
        int check = check_isolated_review_input(input);
        if (check != 0) {
            return check;
        }
        if (!strstr(input, "You are a code reviewer.")) {
            return 33;
        }
        puts("{\"type\":\"system\",\"subtype\":\"init\",\"conversation_id\":\"agy-review-1\"}");
        puts("{\"type\":\"result\",\"subtype\":\"success\",\"is_error\":false,"
             "\"conversation_id\":\"agy-review-1\",\"result\":\"agy review: OK\"}");
        return 0;
    }
    return 34;
}

static int opencode_mock(const char *test, const char *input, char **args)
{
    const char *fmt = flag_value(args, "--format");
    if (fmt == NULL || strcmp(fmt, "json") != 0 || !has_flag(args, "--archived")) {
        return 40;
    }
    if (strcmp(test, "agy_opencode_unicode") == 0 && !has_unicode_model(args)) {
        return 41;
    }
    if (has_flag(args, "--auto")) {
        if (!strstr(input, "change the fixture & keep quotes")
            || !strstr(input, "selected data.txt")) {
            return 42;
        }
        if (write_file("selected data.txt", "updated with \"quotes\"\n") != 0
            || write_file("private.txt", "OUT_OF_SCOPE\n") != 0) {
            return 12;
        }
        if (strncmp(test, "handoff_", 8) == 0) {
            if (!strstr(input, "Review detail") || !strstr(input, "Requested correction:\nadd second line")
                || write_file("selected data.txt", "updated with \"quotes\"\nsecond edit\n")) {
                return 52;
            }
        }
        if (strcmp(test, "followup") == 0 &&
            (!strstr(input, "User follow-up:\nfollow up") || !strstr(input, "Previous review (context):"))) {
            return 53;
        }
        puts("{\"type\":\"step_start\",\"sessionID\":\"ses_oc_edit_1\","
             "\"part\":{\"type\":\"step-start\"}}");
        puts("{\"type\":\"text\",\"sessionID\":\"ses_oc_edit_1\","
             "\"part\":{\"type\":\"text\",\"text\":\"Updated selected data.txt\"}}");
        puts("{\"type\":\"step_finish\",\"sessionID\":\"ses_oc_edit_1\","
             "\"part\":{\"type\":\"step-finish\",\"reason\":\"stop\"}}");
        return 0;
    }
    const char *agent = flag_value(args, "--agent");
    if (agent != NULL && strcmp(agent, "plan") == 0) {
        int check = check_isolated_review_input(input);
        if (check != 0) {
            return check;
        }
        if (!strstr(input, "You are a code reviewer.")) {
            return 43;
        }
        puts("{\"type\":\"step_start\",\"sessionID\":\"ses_oc_rev_1\","
             "\"part\":{\"type\":\"step-start\"}}");
        puts("{\"type\":\"text\",\"sessionID\":\"ses_oc_rev_1\","
             "\"part\":{\"type\":\"text\",\"text\":\"OpenCode review: no issues found\\nUnicode: \\u5be9\\u67e5\\u5b8c\\u6210\"}}");
        puts("{\"type\":\"step_finish\",\"sessionID\":\"ses_oc_rev_1\","
             "\"part\":{\"type\":\"step-finish\",\"reason\":\"stop\"}}");
        return 0;
    }
    return 44;
}

int main(int argc, char **argv)
{
    const char *test = getenv("TEAM_TEST_CASE");
    char input[32768];
    size_t length = fread(input, 1, sizeof(input) - 1, stdin);
    if (argc < 2 || test == NULL || ferror(stdin) || !feof(stdin)) {
        return 2;
    }
    input[length] = '\0';
    if (strcmp(argv[1], "run") == 0) {
        return opencode_mock(test, input, argv);
    }
    if (strcmp(argv[1], "--output-format") == 0) {
        return agy_mock(test, input, argv);
    }
    if (strcmp(argv[1], "-p") == 0) {
        return has_flag(argv, "--permission-mode")
            ? claude_editor(test, input, argv)
            : claude_reviewer(test, input, argv);
    }
    const char *sandbox = flag_value(argv, "--sandbox");
    if (sandbox != NULL && strcmp(sandbox, "read-only") == 0) {
        return codex_reviewer(test, input, argv);
    }
    return codex_editor(test, input, argv);
}
