#include "log_ring.h"

void log_ring_init(log_ring_t *r, uint8_t *buf, size_t size)
{
    *r = (log_ring_t){.buf = buf, .size = size};
}

bool log_ring_put(log_ring_t *r, const void *data, size_t len)
{
    const uint8_t *p = data;

    if (len > r->size - r->used) {
        r->dropped++;
        return false;
    }
    for (size_t i = 0; i < len; i++) {
        r->buf[r->head] = p[i];
        r->head         = (r->head + 1U) % r->size;
    }
    r->used += len;
    return true;
}

size_t log_ring_peek(const log_ring_t *r, void *out, size_t max)
{
    uint8_t *p    = out;
    size_t   n    = (r->used < max) ? r->used : max;
    size_t   tail = (r->head + r->size - r->used) % r->size;

    for (size_t i = 0; i < n; i++) {
        p[i] = r->buf[(tail + i) % r->size];
    }
    return n;
}

void log_ring_drop(log_ring_t *r, size_t len)
{
    r->used -= (len < r->used) ? len : r->used;
}
