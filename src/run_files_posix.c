#include "run_files.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

bool run_files_mkdir(const char *path)
{
    if (mkdir(path, 0700) == 0) {
        return true;
    }
    struct stat info;
    return errno == EEXIST && stat(path, &info) == 0 && S_ISDIR(info.st_mode);
}

int run_files_lock(const char *path, RunLock *lock)
{
    int fd = open(path, O_WRONLY | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd < 0) {
        return -1;
    }
    struct flock request = {.l_type = F_WRLCK, .l_whence = SEEK_SET};
    if (fcntl(fd, F_SETLK, &request) == -1) {
        int error = errno;
        close(fd);
        return error == EACCES || error == EAGAIN ? 1 : -1;
    }
    *lock = fd;
    return 0;
}

void run_files_unlock(RunLock lock)
{
    close(lock);
}

int run_file_read(const char *path, Buffer *buffer, size_t limit)
{
    int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0) {
        return errno == ENOENT ? 1 : -1;
    }
    struct stat info;
    int result = -1;
    if (fstat(fd, &info) == 0 && S_ISREG(info.st_mode)) {
        char bytes[4096];
        for (;;) {
            ssize_t count = read(fd, bytes, sizeof(bytes));
            if (count == 0) {
                result = 0;
                break;
            }
            if (count < 0 && errno == EINTR) {
                continue;
            }
            if (count < 0 || !buffer_append(buffer, bytes, (size_t)count, limit)) {
                break;
            }
        }
    }
    close(fd);
    return result;
}

int run_files_list(const char *directory, void (*visit)(void *, const char *), void *context)
{
    DIR *entries = opendir(directory);
    if (entries == NULL) {
        return errno == ENOENT ? 1 : -1;
    }
    int result = 0;
    for (;;) {
        errno = 0;
        struct dirent *entry = readdir(entries);
        if (entry == NULL) {
            result = errno == 0 ? 0 : -1;
            break;
        }
        visit(context, entry->d_name);
    }
    closedir(entries);
    return result;
}

bool run_file_replace(const char *path, const char *temporary, const Buffer *buffer)
{
    if (unlink(temporary) != 0 && errno != ENOENT) {
        return false;
    }
    int fd = open(temporary, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (fd < 0) {
        return false;
    }
    size_t offset = 0;
    while (offset < buffer->size) {
        ssize_t count = write(fd, buffer->data + offset, buffer->size - offset);
        if (count < 0 && errno == EINTR) {
            continue;
        }
        if (count <= 0) {
            break;
        }
        offset += (size_t)count;
    }
    bool written = offset == buffer->size && fsync(fd) == 0;
    if (close(fd) == 0 && written && rename(temporary, path) == 0) {
        return true;
    }
    unlink(temporary);
    return false;
}

bool run_files_utc_now(char iso[21], char stamp[16], long *nanos)
{
    struct timespec clock;
    struct tm utc;
    if (clock_gettime(CLOCK_REALTIME, &clock) != 0 || gmtime_r(&clock.tv_sec, &utc) == NULL) {
        return false;
    }
    *nanos = clock.tv_nsec;
    if (strftime(iso, 21, "%Y-%m-%dT%H:%M:%SZ", &utc) != 20) {
        return false;
    }
    if (stamp != NULL && strftime(stamp, 16, "%Y%m%dT%H%M%S", &utc) != 15) {
        return false;
    }
    return true;
}
