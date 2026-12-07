#ifndef TEAM_RUN_FILES_H
#define TEAM_RUN_FILES_H

#include "buffer.h"

#ifdef _WIN32
#include <windows.h>
typedef HANDLE RunLock;
#else
typedef int RunLock;
#endif

/* Return 0 for success, 1 for not found (or lock busy), -1 for an I/O error. */
int run_file_read(const char *path, Buffer *buffer, size_t limit);
int run_files_list(const char *directory, void (*visit)(void *, const char *), void *context);
int run_files_lock(const char *path, RunLock *lock);
void run_files_unlock(RunLock lock);

bool run_files_mkdir(const char *path);
bool run_file_replace(const char *path, const char *temporary, const Buffer *buffer);
bool run_files_utc_now(char iso[21], char stamp[16], long *nanos);

#endif
