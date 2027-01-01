/* SPDX-License-Identifier: GPL-3.0-only
 * zf_card_io.h - bounded chunked card I/O helpers for the Zf port.
 *
 * On Zf C3.01 the stock camera.card.read wrapper (0x402e67ec) routes
 * requests smaller than the 512-byte sector through the cached-copy path
 * (0x408cafb8 -> 0x408ceb50, CPU copy + 0x402ec25c cache clean/invalidate)
 * and may use the direct sector DMA path for requests >= 512 B. Fenestra's
 * zf-c301 port caps its own reads at 511 B for this reason. These helpers
 * keep every raw camera.card.read/write request issued by this plugin at or
 * below ZF_CARD_IO_CHUNK bytes.
 */
#ifndef ZF_CARD_IO_H
#define ZF_CARD_IO_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ZF_CARD_IO_CHUNK 511u

typedef uint32_t (*zf_card_io_read_fn)(int32_t fd, void *buf, uint32_t bytes, uint32_t *done);
typedef uint32_t (*zf_card_io_write_fn)(int32_t fd, const void *buf, uint32_t bytes,
                                        uint32_t *done, void *ctx);

/* Read/write exactly 'bytes' using requests no larger than ZF_CARD_IO_CHUNK.
 * Read: returns 0 on a clean stop (including short read/EOF with *done < bytes)
 * or the device's nonzero status on error; *done holds bytes transferred.
 * Write: returns 0 only when *done == bytes; a zero-progress or out-of-range
 * completion returns 0x80000001; device errors are returned unchanged.
 * *done is always written when done != NULL. */
uint32_t zf_card_io_read_chunked(zf_card_io_read_fn read_fn, int32_t fd, void *dst,
                                 uint32_t bytes, uint32_t *done);
uint32_t zf_card_io_write_chunked(zf_card_io_write_fn write_fn, int32_t fd, const void *src,
                                  uint32_t bytes, uint32_t *done);

#ifdef __cplusplus
}
#endif
#endif /* ZF_CARD_IO_H */
