#include "buf.h"
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdio.h>

Buffer buffer_create(size_t initial_cap) {
    size_t cap = initial_cap > 0 ? initial_cap : 16;
    Buffer buf = {
        .data = malloc(cap),
        .len = 0,
        .cap = cap
    };
    if (!buf.data) {
        fprintf(stderr, "error: out of memory\n");
        exit(1);
    }
    return buf;
}

void buffer_free(Buffer *buf) {
    if (buf->data) {
        free(buf->data);
        buf->data = NULL;
    }
    buf->len = 0;
    buf->cap = 0;
}

void buffer_append(Buffer *buf, const void *data, size_t size) {
    if (size == 0 || !data) return;
    if (size > SIZE_MAX - buf->len) return;

    if (buf->len + size > buf->cap) {
        size_t new_cap = (buf->cap > 0) ? buf->cap * 2 : 16;
        while (new_cap < buf->len + size) {
            if (new_cap > SIZE_MAX / 2) {
                new_cap = buf->len + size;
                break;
            }
            new_cap *= 2;
        }
        void *new_data = realloc(buf->data, new_cap);
        if (!new_data) {
            fprintf(stderr, "error: out of memory\n");
            exit(1);
        }
        buf->data = new_data;
        buf->cap = new_cap;
    }
    memcpy(buf->data + buf->len, data, size);
    buf->len += size;
}

void buffer_clear(Buffer *buf) {
    buf->len = 0;
}

char *buffer_to_cstring(Buffer *buf) {
    char zero = '\0';
    buffer_append(buf, &zero, 1);
    buf->len--; // Don't include trailing zero in len count
    return (char *)buf->data;
}
