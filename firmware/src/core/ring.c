#include "core/ring.h"

#include <string.h>

bool vci_ring_init(vci_ring_t *r, uint8_t *storage, uint32_t capacity)
{
    if (r == NULL || storage == NULL || capacity == 0u) {
        return false;
    }
    if ((capacity & (capacity - 1u)) != 0u) {
        return false; /* не степень двойки */
    }
    r->buf = storage;
    r->capacity = capacity;
    r->mask = capacity - 1u;
    r->head = 0u;
    r->tail = 0u;
    r->drops = 0u;
    return true;
}

void vci_ring_reset(vci_ring_t *r)
{
    r->head = 0u;
    r->tail = 0u;
    r->drops = 0u;
}

bool vci_ring_write(vci_ring_t *r, const void *data, uint32_t len)
{
    if (len == 0u) {
        return true;
    }
    if (len > vci_ring_free(r)) {
        r->drops++;
        return false;
    }

    const uint8_t *src = (const uint8_t *)data;
    const uint32_t head = r->head;
    const uint32_t off = head & r->mask;
    const uint32_t first = (len < (r->capacity - off)) ? len : (r->capacity - off);

    memcpy(&r->buf[off], src, first);
    if (len > first) {
        memcpy(&r->buf[0], src + first, len - first);
    }

    /* Данные должны быть видны раньше нового head. */
    vci_ring_barrier();
    r->head = head + len;
    return true;
}

uint32_t vci_ring_read(vci_ring_t *r, void *dst, uint32_t len)
{
    const uint32_t got = vci_ring_peek(r, dst, len);
    if (got != 0u) {
        vci_ring_barrier();
        r->tail += got;
    }
    return got;
}

uint32_t vci_ring_peek(const vci_ring_t *r, void *dst, uint32_t len)
{
    const uint32_t used = vci_ring_used(r);
    const uint32_t n = (len < used) ? len : used;
    if (n == 0u) {
        return 0u;
    }

    uint8_t *out = (uint8_t *)dst;
    const uint32_t off = r->tail & r->mask;
    const uint32_t first = (n < (r->capacity - off)) ? n : (r->capacity - off);

    memcpy(out, &r->buf[off], first);
    if (n > first) {
        memcpy(out + first, &r->buf[0], n - first);
    }
    return n;
}

uint32_t vci_ring_skip(vci_ring_t *r, uint32_t len)
{
    const uint32_t used = vci_ring_used(r);
    const uint32_t n = (len < used) ? len : used;
    if (n != 0u) {
        vci_ring_barrier();
        r->tail += n;
    }
    return n;
}
