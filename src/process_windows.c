#include "process.h"
#include "win_utf.h"

#include <stdlib.h>
#include <string.h>
#include <wchar.h>

static void close_handle(HANDLE handle)
{
    if (handle != NULL && handle != INVALID_HANDLE_VALUE) {
        CloseHandle(handle);
    }
}

wchar_t *win_to_wide(const char *text)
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

char *win_to_utf8(const wchar_t *text)
{
    int length = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text, -1,
                                     NULL, 0, NULL, NULL);
    if (length == 0) {
        return NULL;
    }
    char *value = malloc((size_t)length);
    if (value != NULL && WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text, -1,
                                            value, length, NULL, NULL) == 0) {
        free(value);
        return NULL;
    }
    return value;
}

bool process_getenv_utf8(const char *name, char **value)
{
    *value = NULL;
    wchar_t *wide_name = win_to_wide(name);
    if (wide_name == NULL) {
        return false;
    }
    DWORD capacity = GetEnvironmentVariableW(wide_name, NULL, 0);
    if (capacity == 0) {
        DWORD error = GetLastError();
        free(wide_name);
        return error == ERROR_ENVVAR_NOT_FOUND;
    }
    wchar_t *buffer = malloc((size_t)capacity * sizeof(*buffer));
    if (buffer == NULL) {
        free(wide_name);
        return false;
    }
    SetLastError(ERROR_SUCCESS);
    DWORD length = GetEnvironmentVariableW(wide_name, buffer, capacity);
    DWORD error = length == 0 ? GetLastError() : ERROR_SUCCESS;
    if (error == ERROR_SUCCESS && length < capacity) {
        buffer[length] = L'\0';
        *value = win_to_utf8(buffer);
    }
    free(buffer);
    free(wide_name);
    return error == ERROR_ENVVAR_NOT_FOUND || *value != NULL;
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
        wchar_t *arg = win_to_wide(args[i]);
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

static bool temp_name(wchar_t path[MAX_PATH])
{
    static unsigned long sequence;
    DWORD length = GetTempPathW(MAX_PATH, path);
    if (length == 0 || length >= MAX_PATH) {
        return false;
    }
    int written = swprintf(path + length, MAX_PATH - length, L"team-%lu-%llu-%lu",
                           (unsigned long)GetCurrentProcessId(),
                           (unsigned long long)GetTickCount64(), ++sequence);
    return written > 0 && (DWORD)written < MAX_PATH - length;
}

static HANDLE open_input(SECURITY_ATTRIBUTES *inherit, const char *input, size_t size)
{
    if (input == NULL) {
        return CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           inherit, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    }
    wchar_t path[MAX_PATH];
    for (int attempt = 0; attempt < 8 && temp_name(path); attempt++) {
        HANDLE file = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, 0, inherit,
                                  CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY
                                  | FILE_FLAG_DELETE_ON_CLOSE, NULL);
        if (file == INVALID_HANDLE_VALUE) {
            if (GetLastError() == ERROR_FILE_EXISTS) {
                continue;
            }
            break;
        }
        DWORD written;
        HANDLE read_only = INVALID_HANDLE_VALUE;
        if (size <= MAXDWORD && WriteFile(file, input, (DWORD)size, &written, NULL)
            && written == size && SetFilePointer(file, 0, NULL, FILE_BEGIN) == 0) {
            if (!DuplicateHandle(GetCurrentProcess(), file, GetCurrentProcess(),
                                 &read_only, GENERIC_READ, TRUE, 0)) {
                read_only = INVALID_HANDLE_VALUE;
            }
        }
        CloseHandle(file);
        return read_only;
    }
    return INVALID_HANDLE_VALUE;
}

static wchar_t *resolve_opencode_application(const char *program)
{
    if (program == NULL) {
        return NULL;
    }
    wchar_t *wide = win_to_wide(program);
    if (wide == NULL) {
        return NULL;
    }
    wchar_t cmd_path[MAX_PATH];
    bool have_cmd = false;
    if (_wcsicmp(wide, L"opencode") == 0) {
        wchar_t exe_probe[MAX_PATH];
        if (SearchPathW(NULL, L"opencode", L".exe", MAX_PATH, exe_probe, NULL) == 0
            && SearchPathW(NULL, L"opencode", L".cmd", MAX_PATH, cmd_path, NULL) != 0) {
            have_cmd = true;
        }
    } else {
        size_t len = wcslen(wide);
        if (len > 4 && _wcsicmp(wide + len - 4, L".cmd") == 0 && len < MAX_PATH) {
            memcpy(cmd_path, wide, (len + 1) * sizeof(wchar_t));
            have_cmd = true;
        }
    }
    free(wide);
    if (!have_cmd) {
        return NULL;
    }
    wchar_t *slash = wcsrchr(cmd_path, L'\\');
    wchar_t *fslash = wcsrchr(cmd_path, L'/');
    if (fslash != NULL && (slash == NULL || fslash > slash)) {
        slash = fslash;
    }
    if (slash == NULL) {
        return NULL;
    }
    static const wchar_t suffix[] = L"\\node_modules\\@opencode\\cli\\bin\\opencode.exe";
    size_t dir_len = (size_t)(slash - cmd_path);
    size_t suffix_len = sizeof(suffix) / sizeof(suffix[0]);
    wchar_t *candidate = malloc((dir_len + suffix_len) * sizeof(wchar_t));
    if (candidate == NULL) {
        return NULL;
    }
    memcpy(candidate, cmd_path, dir_len * sizeof(wchar_t));
    memcpy(candidate + dir_len, suffix, suffix_len * sizeof(wchar_t));
    DWORD attrs = GetFileAttributesW(candidate);
    if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0) {
        return candidate;
    }
    free(candidate);
    return NULL;
}

int process_start(Process *process, const char *cwd, char *const args[],
                  const char *input, size_t input_size)
{
    *process = (Process){0};
    wchar_t *application = resolve_opencode_application(args[0]);
    wchar_t *command = make_command_line(args);
    wchar_t *directory = cwd == NULL ? NULL : win_to_wide(cwd);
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
    handles[2] = open_input(&inherit, input, input_size);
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
        || !CreateProcessW(application, command, NULL, NULL, TRUE,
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
    free(application);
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

char *process_temp_dir(void)
{
    wchar_t path[MAX_PATH];
    for (int attempt = 0; attempt < 8 && temp_name(path); attempt++) {
        if (!CreateDirectoryW(path, NULL)) {
            if (GetLastError() == ERROR_ALREADY_EXISTS) {
                continue;
            }
            break;
        }
        char *utf8 = win_to_utf8(path);
        if (utf8 != NULL) {
            return utf8;
        }
        RemoveDirectoryW(path);
        break;
    }
    return NULL;
}

void process_remove_temp_dir(const char *path)
{
    wchar_t *wide = win_to_wide(path);
    if (wide != NULL) {
        RemoveDirectoryW(wide);
    }
    free(wide);
}
