#include "process.h"

#include <stdlib.h>
#include <string.h>
#include <wchar.h>

static void close_handle(HANDLE handle)
{
    if (handle != NULL && handle != INVALID_HANDLE_VALUE) {
        CloseHandle(handle);
    }
}

static wchar_t *to_wide(const char *text)
{
    int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, NULL, 0);
    if (length == 0) {
        return NULL;
    }
    wchar_t *value = malloc((size_t)length * sizeof(*value));
    if (value != NULL
        && MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, value, length) == 0) {
        free(value);
        return NULL;
    }
    return value;
}

/* Match Windows C runtime argument parsing, including trailing backslashes. */
static wchar_t *quote_argument(wchar_t *out, const wchar_t *arg)
{
    *out++ = L'"';
    for (;;) {
        size_t slashes = 0;
        while (*arg == L'\\') {
            slashes++;
            arg++;
        }
        if (*arg == L'"' || *arg == L'\0') {
            slashes *= 2;
        }
        if (*arg == L'"') {
            slashes++;
        }
        while (slashes > 0) {
            *out++ = L'\\';
            slashes--;
        }
        if (*arg == L'\0') {
            break;
        }
        *out++ = *arg++;
    }
    *out++ = L'"';
    return out;
}

static wchar_t *make_command_line(char *const args[])
{
    enum { max_command = 32767 };
    wchar_t *command = malloc(max_command * sizeof(*command));
    wchar_t *quoted = malloc(max_command * sizeof(*quoted));
    if (command == NULL || quoted == NULL) {
        free(command);
        free(quoted);
        return NULL;
    }
    wchar_t *out = command;
    for (size_t i = 0; args[i] != NULL; i++) {
        wchar_t *arg = to_wide(args[i]);
        if (arg == NULL || wcslen(arg) > (max_command - 3) / 2) {
            free(arg);
            free(command);
            free(quoted);
            return NULL;
        }
        size_t length = (size_t)(quote_argument(quoted, arg) - quoted);
        free(arg);
        if ((size_t)(out - command) + length + (i != 0) >= max_command) {
            free(command);
            free(quoted);
            return NULL;
        }
        if (i != 0) {
            *out++ = L' ';
        }
        wmemcpy(out, quoted, length);
        out += length;
    }
    *out = L'\0';
    free(quoted);
    return command;
}

int process_start(Process *process, const char *cwd, char *const args[])
{
    *process = (Process){0};
    wchar_t *command = make_command_line(args);
    wchar_t *directory = cwd == NULL ? NULL : to_wide(cwd);
    SECURITY_ATTRIBUTES inherit = {sizeof(inherit), NULL, TRUE};
    HANDLE handles[3] = {NULL, NULL, NULL};
    PROCESS_INFORMATION child = {0};
    STARTUPINFOEXW startup = {0};
    startup.StartupInfo.cb = sizeof(startup);
    LPPROC_THREAD_ATTRIBUTE_LIST attributes = NULL;
    int result = -1;

    if (command == NULL || (cwd != NULL && directory == NULL)) {
        goto done;
    }
    for (int stream = 0; stream < 2; stream++) {
        if (!CreatePipe(&process->output[stream], &handles[stream], &inherit, 0)
            || !SetHandleInformation(process->output[stream], HANDLE_FLAG_INHERIT, 0)) {
            goto done;
        }
    }
    handles[2] = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                             &inherit, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (handles[2] == INVALID_HANDLE_VALUE) {
        goto done;
    }
    SIZE_T attribute_size = 0;
    InitializeProcThreadAttributeList(NULL, 1, 0, &attribute_size);
    attributes = malloc(attribute_size);
    if (attributes == NULL
        || !InitializeProcThreadAttributeList(attributes, 1, 0, &attribute_size)) {
        goto done;
    }
    startup.lpAttributeList = attributes;
    if (!UpdateProcThreadAttribute(attributes, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                  handles, sizeof(handles), NULL, NULL)) {
        goto done;
    }
    startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    startup.StartupInfo.hStdOutput = handles[0];
    startup.StartupInfo.hStdError = handles[1];
    startup.StartupInfo.hStdInput = handles[2];

    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits = {0};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    process->job = CreateJobObjectW(NULL, NULL);
    if (process->job == NULL
        || !SetInformationJobObject(process->job, JobObjectExtendedLimitInformation,
                                    &limits, sizeof(limits))
        || !CreateProcessW(NULL, command, NULL, NULL, TRUE,
                           EXTENDED_STARTUPINFO_PRESENT | CREATE_SUSPENDED | CREATE_NEW_PROCESS_GROUP,
                           NULL, directory, &startup.StartupInfo, &child)) {
        goto done;
    }
    /* Attach before resume so no descendant can start outside the job. */
    if (!AssignProcessToJobObject(process->job, child.hProcess)
        || ResumeThread(child.hThread) == (DWORD)-1) {
        TerminateProcess(child.hProcess, 125);
        WaitForSingleObject(child.hProcess, INFINITE);
        goto done;
    }
    process->child = child.hProcess;
    child.hProcess = NULL;
    result = 0;

done:
    close_handle(child.hThread);
    close_handle(child.hProcess);
    for (int i = 0; i < 3; i++) {
        close_handle(handles[i]);
    }
    if (startup.lpAttributeList != NULL) {
        DeleteProcThreadAttributeList(attributes);
    }
    free(attributes);
    free(directory);
    free(command);
    if (result != 0) {
        close_handle(process->job);
        close_handle(process->output[0]);
        close_handle(process->output[1]);
    }
    return result;
}

int process_read(Process *process, int stream, char *buffer, size_t capacity)
{
    HANDLE pipe = process->output[stream];
    DWORD available;
    if (!PeekNamedPipe(pipe, NULL, 0, NULL, &available, NULL)) {
        return GetLastError() == ERROR_BROKEN_PIPE ? PROCESS_READ_EOF : PROCESS_READ_ERROR;
    }
    if (available == 0) {
        return PROCESS_READ_IDLE;
    }
    DWORD count;
    DWORD length = available > capacity ? (DWORD)capacity : available;
    if (!ReadFile(pipe, buffer, length, &count, NULL)) {
        return GetLastError() == ERROR_BROKEN_PIPE ? PROCESS_READ_EOF : PROCESS_READ_ERROR;
    }
    return (int)count;
}

int process_status(Process *process, int *exit_code)
{
    DWORD wait = WaitForSingleObject(process->child, 0);
    if (wait == WAIT_TIMEOUT) {
        return 0;
    }
    DWORD code;
    if (wait != WAIT_OBJECT_0 || !GetExitCodeProcess(process->child, &code)) {
        return -1;
    }
    *exit_code = (int)code;
    return 1;
}

int process_cancel(Process *process)
{
    return TerminateJobObject(process->job, 130) ? 0 : -1;
}

void process_close(Process *process)
{
    close_handle(process->job);
    WaitForSingleObject(process->child, INFINITE);
    close_handle(process->child);
    close_handle(process->output[0]);
    close_handle(process->output[1]);
}

uint64_t process_now_ms(void)
{
    return GetTickCount64();
}

void process_pause(void)
{
    Sleep(10);
}
