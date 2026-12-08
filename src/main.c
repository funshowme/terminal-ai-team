#include "runner.h"
#include "relay.h"
#include "ui.h"

#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <windows.h>
static volatile LONG was_interrupted;

static BOOL WINAPI interrupt_handler(DWORD event)
{
    if (event != CTRL_C_EVENT && event != CTRL_BREAK_EVENT) {
        return FALSE;
    }
    InterlockedExchange(&was_interrupted, 1);
    return TRUE;
}

static bool interrupted(void)
{
    return InterlockedCompareExchange(&was_interrupted, 0, 0) != 0;
}
#else
static volatile sig_atomic_t was_interrupted, terminating;

static void interrupt_handler(int signal_number)
{
    if (signal_number == SIGTERM) terminating = 1;
    was_interrupted = 1;
}

static bool interrupted(void)
{
    return was_interrupted != 0 || terminating;
}
#endif

static void clear_cancel(void)
{
#ifdef _WIN32
    InterlockedExchange(&was_interrupted, 0);
#else
    was_interrupted = 0;
#endif
}

static int usage(FILE *stream)
{
    fputs("Usage: team run [--cwd DIRECTORY] [--timeout-ms N] -- PROGRAM [ARG ...]\n"
          "       team relay --cwd REPO [--editor AGENT] [--reviewer AGENT] [--max-rounds N] [--timeout-ms N] --task TASK -- PATH [PATH ...]\n"
          "       team status --cwd REPO [--run ID]\n"
          "       team retry --cwd REPO [--run ID] [--reviewer AGENT] [--timeout-ms N]\n"
          "       team send --cwd REPO [--run ID] [--editor AGENT] [--reviewer AGENT] [--max-rounds N] [--timeout-ms N] --message TEXT\n"
          "       team ui --cwd REPO [--run ID] [--render-once] [--width N] [--height N]\n"
          "       AGENT: codex | claude | agy | opencode\n",
          stream);
    return stream == stdout ? 0 : 2;
}

static int command_main(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "--help") == 0) {
        return usage(stdout);
    }
    if (argc < 2) {
        return usage(stderr);
    }
    bool run = strcmp(argv[1], "run") == 0;
    bool relay = strcmp(argv[1], "relay") == 0;
    bool status = strcmp(argv[1], "status") == 0;
    bool retry = strcmp(argv[1], "retry") == 0;
    bool send = strcmp(argv[1], "send") == 0;
    bool ui = strcmp(argv[1], "ui") == 0;
    bool once = false;
    int width = 0, height = 0;
    if (!run && !relay && !status && !retry && !send && !ui) {
        return usage(stderr);
    }

    RunOptions options = {.timeout_ms = 300000, .interrupted = interrupted};
    const char *task = NULL;
    const char *run_id = NULL;
    AgentKind editor = AGENT_CODEX;
    AgentKind reviewer = AGENT_CLAUDE;
    const char *message = NULL;
    unsigned max_rounds = 1;
    bool override_editor = false;
    bool override_reviewer = false;
    int index = 2;
    while (index < argc && strcmp(argv[index], "--") != 0) {
        const char *name = argv[index++];
        if (ui && strcmp(name, "--render-once") == 0) {
            once = true;
            continue;
        }
        if (index == argc) {
            return usage(stderr);
        }
        const char *value = argv[index++];
        if (strcmp(name, "--cwd") == 0) {
            options.cwd = value;
        } else if (ui && (!strcmp(name, "--width") || !strcmp(name, "--height"))) {
            bool horizontal = !strcmp(name, "--width");
            unsigned long n = strtoul(value, NULL, 10);
            if (value[strspn(value, "0123456789")] || n < (horizontal ? 60u : 14u)
                || n > (horizontal ? 300u : 120u)) return usage(stderr);
            if (horizontal) width = (int)n; else height = (int)n;
        } else if (relay && strcmp(name, "--task") == 0) {
            task = value;
        } else if (send && strcmp(name, "--message") == 0) {
            if (!value[strspn(value, " \t\r\n")] || strlen(value) > 16384) {
                return usage(stderr);
            }
            message = value;
        } else if ((relay || send) && strcmp(name, "--max-rounds") == 0) {
            unsigned long n = strtoul(value, NULL, 10);
            if (value[strspn(value, "0123456789")] || n < 1 || n > 10) {
                return usage(stderr);
            }
            max_rounds = (unsigned)n;
        } else if ((relay || send) && strcmp(name, "--editor") == 0) {
            override_editor = true;
            if (!agent_kind_parse(value, &editor)) {
                return usage(stderr);
            }
        } else if ((relay || retry || send) && strcmp(name, "--reviewer") == 0) {
            if (!agent_kind_parse(value, &reviewer)) {
                return usage(stderr);
            }
            override_reviewer = true;
        } else if ((status || retry || send || ui) && strcmp(name, "--run") == 0 && *value != '\0') {
            run_id = value;
        } else if (!ui && !status && strcmp(name, "--timeout-ms") == 0) {
            errno = 0;
            unsigned long long ms = strtoull(value, NULL, 10);
            if (!*value || value[strspn(value, "0123456789")] != '\0'
                || errno == ERANGE || ms == 0 || ms > UINT64_MAX) {
                return usage(stderr);
            }
            options.timeout_ms = (uint64_t)ms;
        } else {
            return usage(stderr);
        }
    }
    if ((run || relay) && (index + 1 >= argc || argv[index + 1][0] == '\0')) {
        return usage(stderr);
    }
    if (!run && (options.cwd == NULL || options.cwd[0] == '\0')) {
        return usage(stderr);
    }
    if ((send && !message) || (relay && task == NULL) || ((status || retry || send || ui) && index != argc)) {
        return usage(stderr);
    }

#ifdef _WIN32
    if (!SetConsoleCtrlHandler(interrupt_handler, TRUE)
        || _setmode(_fileno(stdout), _O_BINARY) == -1
        || _setmode(_fileno(stderr), _O_BINARY) == -1) {
        return 125;
    }
#else
    struct sigaction action = {0};
    action.sa_handler = interrupt_handler;
    sigemptyset(&action.sa_mask);
    if (sigaction(SIGINT, &action, NULL) != 0
        || sigaction(SIGTERM, &action, NULL) != 0
        || signal(SIGPIPE, SIG_IGN) == SIG_ERR) {
        return 125;
    }
#endif
    if (ui) return run_ui(&options, run_id, once, width, height, clear_cancel);
    if (status) {
        return run_status(&options, run_id);
    }
    if (retry || send) {
        return run_continue(&options, run_id, message, override_editor ? &editor : NULL,
                            override_reviewer ? &reviewer : NULL, max_rounds);
    }
    options.args = &argv[index + 1];
    return relay ? run_relay(&options, editor, reviewer, task, options.args, max_rounds) : run_process(&options);
}

#ifdef _WIN32
int wmain(int argc, wchar_t **wide_argv)
{
    char **argv = calloc((size_t)argc + 1, sizeof(*argv));
    if (argv == NULL) {
        return 125;
    }

    int result = 125;
    int index = 0;
    for (; index < argc; index++) {
        int length = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide_argv[index],
                                         -1, NULL, 0, NULL, NULL);
        if (length == 0) {
            break;
        }
        argv[index] = malloc((size_t)length);
        if (argv[index] == NULL
            || WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide_argv[index],
                                   -1, argv[index], length, NULL, NULL) == 0) {
            break;
        }
    }
    if (index == argc) {
        result = command_main(argc, argv);
    }
    for (int i = 0; i < argc; i++) {
        free(argv[i]);
    }
    free(argv);
    return result;
}
#else
int main(int argc, char **argv)
{
    return command_main(argc, argv);
}
#endif
