#include "log_ring.h"
#include <stdio.h>
#include <string.h>

/* Not assert(): it disappears in a release build */
#define CHECK(x) do { if (!(x)) { printf("%s:%d failed: %s\n", __FILE__, __LINE__, #x); return 1; } } while (0)

int main(void)
{
    uint8_t    mem[8];
    char       out[9] = {0};
    log_ring_t r;

    log_ring_init(&r, mem, sizeof(mem));
    CHECK(log_ring_peek(&r, out, 8) == 0);
    CHECK(log_ring_put(&r, "abcde", 5));
    CHECK(!log_ring_put(&r, "1234", 4)); /* Does not fit: nothing is stored, and it is counted */
    CHECK(r.dropped == 1 && r.used == 5);
    CHECK(log_ring_peek(&r, out, 3) == 3 && memcmp(out, "abc", 3) == 0);
    log_ring_drop(&r, 3);
    CHECK(log_ring_put(&r, "fghijk", 6)); /* Wraps, and is full now */
    CHECK(log_ring_peek(&r, out, 8) == 8 && memcmp(out, "defghijk", 8) == 0);
    CHECK(!log_ring_put(&r, "x", 1));
    log_ring_drop(&r, 100);
    CHECK(r.used == 0 && log_ring_put(&r, "12345678", 8));
    CHECK(log_ring_peek(&r, out, 8) == 8 && memcmp(out, "12345678", 8) == 0);
    puts("log_ring ok");
    return 0;
}
