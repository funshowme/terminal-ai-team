#include "buffer.h"

#include <stdlib.h>
#include <string.h>

bool buffer_append(Buffer *buf, const char *data, size_t length, size_t limit)
{
    if (buf->size > limit || length > limit - buf->size) {
        return false;
    }
    size_t needed = buf->size + length + 1;
    if (needed > buf->capacity) {
        size_t capacity = buf->capacity == 0 ? 1024 : buf->capacity * 2;
        if (capacity < needed) {
            capacity = needed;
        }
        char *next = realloc(buf->data, capacity);
        if (next == NULL) {
            return false;
        }
        buf->data = next;
        buf->capacity = capacity;
    }
    memcpy(buf->data + buf->size, data, length);
    buf->size += length;
    buf->data[buf->size] = '\0';
    return true;
}

bool buffer_append_text(Buffer *buf, const char *text, size_t limit)
{
    return buffer_append(buf, text, strlen(text), limit);
}

char *copy_text(const char *text)
{
    size_t length = strlen(text) + 1;
    char *copy = malloc(length);
    if (copy != NULL) {
        memcpy(copy, text, length);
    }
    return copy;
}
