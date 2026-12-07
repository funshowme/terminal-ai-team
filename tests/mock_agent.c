#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <time.h>
#include <unistd.h>
#endif

static void pause_ms(unsigned milliseconds)
{
#ifdef _WIN32
    Sleep(milliseconds);
#else
    struct timespec delay = {
        .tv_sec = (time_t)(milliseconds / 1000),
        .tv_nsec = (long)(milliseconds % 1000) * 1000000
    };
    nanosleep(&delay, NULL);
#endif
}

static int touch(const char *path)
{
    FILE *file = fopen(path, "w");
    return file == NULL || fclose(file) != 0;
}

static int exists(const char *path)
{
    FILE *file = fopen(path, "r");
    if (file == NULL) {
        return 0;
    }
    fclose(file);
    return 1;
}

static int stream(int argc, char **argv)
{
    if (argc != 4 || strcmp(argv[2], "arg \"quoted\"\\") != 0
        || argv[3][0] != '\0' || !exists("working-directory.txt")
        || getchar() != EOF) {
        return 10;
    }
    puts("{\"event\":\"started\"}");
    fflush(stdout);
    for (int attempt = 0; attempt < 300; attempt++) {
        if (exists("output-seen.txt")) {
            fputs("mock diagnostic\n", stderr);
            puts("{\"event\":\"finished\"}");
            return 0;
        }
        pause_ms(10);
    }
    return 11;
}

static int observe(void)
{
    char line[128];
    if (fgets(line, sizeof(line), stdin) == NULL
        || strcmp(line, "{\"event\":\"started\"}\n") != 0
        || touch("output-seen.txt") != 0
        || fgets(line, sizeof(line), stdin) == NULL
        || strcmp(line, "{\"event\":\"finished\"}\n") != 0) {
        return 12;
    }
    return 0;
}

static int run_descendant(void)
{
    if (touch("descendant-started.txt") != 0) {
        return 13;
    }
    pause_ms(2200);
    return touch("descendant-survived.txt");
}

static int spawn_descendant(void)
{
#ifdef _WIN32
    wchar_t executable[32768];
    DWORD length = GetModuleFileNameW(NULL, executable, 32768);
    wchar_t command[] = L"mock_agent descendant";
    STARTUPINFOW startup = {0};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION child = {0};
    if (length == 0 || length >= 32768
        || !CreateProcessW(executable, command, NULL, NULL, TRUE, 0, NULL, NULL,
                           &startup, &child)) {
        return 14;
    }
    CloseHandle(child.hThread);
    CloseHandle(child.hProcess);
#else
    pid_t child = fork();
    if (child == -1) {
        return 14;
    }
    if (child == 0) {
        _exit(run_descendant());
    }
#endif
    pause_ms(8000);
    return 15;
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        return 2;
    }
    if (strcmp(argv[1], "stream") == 0) {
        return stream(argc, argv);
    }
    if (strcmp(argv[1], "observe") == 0) {
        return observe();
    }
    if (strcmp(argv[1], "tree") == 0) {
        return spawn_descendant();
    }
    if (strcmp(argv[1], "descendant") == 0) {
        return run_descendant();
    }
    if (strcmp(argv[1], "wait") == 0) {
        pause_ms(8000);
        return 15;
    }
    return 7;
}
