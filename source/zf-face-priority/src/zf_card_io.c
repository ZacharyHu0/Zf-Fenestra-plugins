/* SPDX-License-Identifier: GPL-3.0-only
 * zf_card_io.c - bounded chunked card I/O helpers (host-tested, no device I/O).
 */
#include "zf_card_io.h"

#include <stddef.h>

#define ZF_CARD_IO_BAD UINT32_C(0x80000001)

uint32_t zf_card_io_read_chunked(zf_card_io_read_fn read_fn, int32_t fd, void *dst,
                                 uint32_t bytes, uint32_t *done)
{
    uint8_t *p = (uint8_t *)dst;
    uint32_t total = 0u;

    if (!read_fn || !done || (!dst && bytes != 0u)) {
        return ZF_CARD_IO_BAD;
    }
    *done = 0u;
    while (total < bytes) {
        uint32_t want = bytes - total;
        uint32_t got = 0u;
        uint32_t rc;
        if (want > ZF_CARD_IO_CHUNK) {
            want = ZF_CARD_IO_CHUNK;
        }
        rc = read_fn(fd, p + total, want, &got);
        if (got > want) {
            *done = total;
            return ZF_CARD_IO_BAD;
        }
        if (rc != 0u) {
            *done = total;
            return rc;
        }
        if (got == 0u) {
            break;
        }
        total += got;
    }
    *done = total;
    return 0u;
}

uint32_t zf_card_io_write_chunked(zf_card_io_write_fn write_fn, int32_t fd, const void *src,
                                  uint32_t bytes, uint32_t *done)
{
    const uint8_t *p = (const uint8_t *)src;
    uint32_t total = 0u;

    if (!write_fn || !done || (!src && bytes != 0u)) {
        return ZF_CARD_IO_BAD;
    }
    *done = 0u;
    while (total < bytes) {
        uint32_t want = bytes - total;
        uint32_t wrote = 0u;
        uint32_t rc;
        if (want > ZF_CARD_IO_CHUNK) {
            want = ZF_CARD_IO_CHUNK;
        }
        rc = write_fn(fd, p + total, want, &wrote, NULL);
        if (rc != 0u) {
            *done = total;
            return rc;
        }
        if (wrote == 0u || wrote > want) {
            *done = total;
            return ZF_CARD_IO_BAD;
        }
        total += wrote;
    }
    *done = total;
    return 0u;
}
