#ifndef CAST_BUF_H
#define CAST_BUF_H

#include <stddef.h>

typedef struct {
    unsigned char *data;
    size_t len;
    size_t cap;
} Buffer;

Buffer buffer_create(size_t initial_cap);
void buffer_free(Buffer *buf);
void buffer_append(Buffer *buf, const void *data, size_t size);
void buffer_clear(Buffer *buf);
char *buffer_to_cstring(Buffer *buf);

#endif
