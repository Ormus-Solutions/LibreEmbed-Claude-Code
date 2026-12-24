/* Byte ring for log text. No HAL and no RTOS, so it is tested on the PC. The caller provides the locking. */
#ifndef LOG_RING_H
#define LOG_RING_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint8_t *buf;
    size_t   size;
    size_t   head;     /* Next byte to write */
    size_t   used;
    uint32_t dropped;  /* Messages that did not fit */
} log_ring_t;

void   log_ring_init(log_ring_t *r, uint8_t *buf, size_t size);
bool   log_ring_put(log_ring_t *r, const void *data, size_t len); /* The whole message or nothing. Never waits */
size_t log_ring_peek(const log_ring_t *r, void *out, size_t max); /* Copies the oldest bytes, leaves them in */
void   log_ring_drop(log_ring_t *r, size_t len);

#endif
