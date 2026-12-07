#include "run_files.h"
#include "win_utf.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool missing(DWORD error)
{
    return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND;
}

bool run_files_mkdir(const char *path)
{
    wchar_t *wide = win_to_wide(path);
    if (wide == NULL) {
        return false;
    }
    bool result = CreateDirectoryW(wide, NULL) != 0;
    if (!result && GetLastError() == ERROR_ALREADY_EXISTS) {
        DWORD attrs = GetFileAttributesW(wide);
        result = attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0;
    }
    free(wide);
    return result;
}

int run_files_lock(const char *path, RunLock *lock)
{
    wchar_t *wide = win_to_wide(path);
    if (wide == NULL) {
        return -1;
    }
    HANDLE file = CreateFileW(wide, GENERIC_WRITE, 0, NULL, OPEN_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, NULL);
    DWORD error = file == INVALID_HANDLE_VALUE ? GetLastError() : ERROR_SUCCESS;
    free(wide);
    if (file == INVALID_HANDLE_VALUE) {
        return error == ERROR_SHARING_VIOLATION ? 1 : -1;
    }
    *lock = file;
    return 0;
}

void run_files_unlock(RunLock lock)
{
    CloseHandle(lock);
}

int run_file_read(const char *path, Buffer *buffer, size_t limit)
{
    wchar_t *wide = win_to_wide(path);
    if (wide == NULL) {
        return -1;
    }
    HANDLE file = CreateFileW(wide, GENERIC_READ,
                              FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                              NULL, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    DWORD error = file == INVALID_HANDLE_VALUE ? GetLastError() : ERROR_SUCCESS;
    free(wide);
    if (file == INVALID_HANDLE_VALUE) {
        return missing(error) ? 1 : -1;
    }
    BY_HANDLE_FILE_INFORMATION info;
    int result = -1;
    if (GetFileType(file) == FILE_TYPE_DISK && GetFileInformationByHandle(file, &info)
        && (info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) == 0) {
        char bytes[4096];
        DWORD count;
        while (ReadFile(file, bytes, sizeof(bytes), &count, NULL)) {
            if (count == 0) {
                result = 0;
                break;
            }
            if (!buffer_append(buffer, bytes, count, limit)) {
                break;
            }
        }
    }
    CloseHandle(file);
    return result;
}

int run_files_list(const char *directory, void (*visit)(void *, const char *), void *context)
{
    Buffer pattern = {0};
    if (!buffer_append_text(&pattern, directory, 1 << 20)
        || !buffer_append_text(&pattern, "/*.json", 1 << 20)) {
        free(pattern.data);
        return -1;
    }
    wchar_t *wide = win_to_wide(pattern.data);
    free(pattern.data);
    if (wide == NULL) {
        return -1;
    }
    WIN32_FIND_DATAW entry;
    HANDLE search = FindFirstFileW(wide, &entry);
    DWORD error = search == INVALID_HANDLE_VALUE ? GetLastError() : ERROR_SUCCESS;
    free(wide);
    if (search == INVALID_HANDLE_VALUE) {
        return missing(error) ? 1 : -1;
    }
    do {
        if ((entry.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) == 0) {
            char *name = win_to_utf8(entry.cFileName);
            if (name != NULL) {
                visit(context, name);
                free(name);
            }
        }
    } while (FindNextFileW(search, &entry));
    error = GetLastError();
    FindClose(search);
    return error == ERROR_NO_MORE_FILES ? 0 : -1;
}

bool run_file_replace(const char *path, const char *temporary, const Buffer *buffer)
{
    wchar_t *target = win_to_wide(path);
    wchar_t *temp = win_to_wide(temporary);
    bool result = false;
    if (target != NULL && temp != NULL && (DeleteFileW(temp) || missing(GetLastError()))) {
        HANDLE file = CreateFileW(temp, GENERIC_WRITE, 0, NULL, CREATE_NEW,
                                  FILE_ATTRIBUTE_NORMAL, NULL);
        if (file != INVALID_HANDLE_VALUE) {
            DWORD written;
            bool complete = buffer->size <= MAXDWORD
                && WriteFile(file, buffer->data, (DWORD)buffer->size, &written, NULL)
                && written == buffer->size && FlushFileBuffers(file);
            if (CloseHandle(file) && complete) {
                for (int attempt = 0; attempt < 10; attempt++) {
                    result = MoveFileExW(temp, target, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
                    if (result || (GetLastError() != ERROR_SHARING_VIOLATION
                                   && GetLastError() != ERROR_ACCESS_DENIED)) {
                        break;
                    }
                    Sleep(10);
                }
            }
            if (!result) {
                DeleteFileW(temp);
            }
        }
    }
    free(target);
    free(temp);
    return result;
}

bool run_files_utc_now(char iso[21], char stamp[16], long *nanos)
{
    FILETIME ft;
    SYSTEMTIME st;
    GetSystemTimeAsFileTime(&ft);
    if (!FileTimeToSystemTime(&ft, &st)) {
        return false;
    }
    ULARGE_INTEGER ticks;
    ticks.LowPart = ft.dwLowDateTime;
    ticks.HighPart = ft.dwHighDateTime;
    *nanos = (long)((ticks.QuadPart % 10000000ULL) * 100ULL);
    unsigned year = st.wYear % 10000u;
    unsigned month = st.wMonth % 100u;
    unsigned day = st.wDay % 100u;
    unsigned hour = st.wHour % 100u;
    unsigned minute = st.wMinute % 100u;
    unsigned second = st.wSecond % 100u;
    snprintf(iso, 21, "%04u-%02u-%02uT%02u:%02u:%02uZ",
             year, month, day, hour, minute, second);
    if (stamp != NULL) {
        snprintf(stamp, 16, "%04u%02u%02uT%02u%02u%02u",
                 year, month, day, hour, minute, second);
    }
    return true;
}
