#ifndef TEAM_BUFFER_H
#define TEAM_BUFFER_H

#include <stdbool.h>
#include <stddef.h>

typedef struct {
    char *data;
    size_t size;
    size_t capacity;
} Buffer;

bool buffer_append(Buffer *buf, const char *data, size_t length, size_t limit);
bool buffer_append_text(Buffer *buf, const char *text, size_t limit);
char *copy_text(const char *text);

#endif
