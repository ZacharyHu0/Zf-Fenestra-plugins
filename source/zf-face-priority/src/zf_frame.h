/* SPDX-License-Identifier: GPL-3.0-only
 * zf_frame.h - Zf C3.01 DISP-UNIT1 direct-input NV12 frame snapshot validation.
 *
 * Pure (host-testable) half of the REID frame source:
 *   - decode the 9 read-only DISP-UNIT1 offsets proven by the preflight
 *     (reports/07, reports/13): +0x200 format, +0x204 ctrl, +0x208 size,
 *     +0x210/+0x214 Y 36-bit address, +0x230/+0x234 C 36-bit address,
 *     +0x250/+0x254 Y/C stride;
 *   - reject anything that is not a fully-bounded, 32-byte-aligned NV12
 *     buffer inside the Zf DRAM windows (0x0A identity / 0x0E VA alias);
 *   - require two consecutive register-block reads to agree on every geometry
 *     field and on each 36-bit address pair. A change means the display
 *     flipped to another buffer between reads: the tick is skipped
 *     (ZF_DISP_UNSTABLE), never retried in a loop.
 *
 * Device I/O (core.machine READ/INVALIDATE) lives in zf_frame_io.c and is not
 * compiled into the host test.
 */
#ifndef ZF_FRAME_H
#define ZF_FRAME_H

#include <stdint.h>

#include "z8_reid_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define ZF_DISP_BASE        UINT64_C(0x15484000) /* DISP-UNIT1 direct-input */
#define ZF_DISP_OFF_FORMAT  0x200u
#define ZF_DISP_OFF_CTRL    0x204u
#define ZF_DISP_OFF_SIZE    0x208u
#define ZF_DISP_OFF_Y_LO    0x210u
#define ZF_DISP_OFF_Y_HI    0x214u
#define ZF_DISP_OFF_C_LO    0x230u
#define ZF_DISP_OFF_C_HI    0x234u
#define ZF_DISP_OFF_Y_STRIDE 0x250u
#define ZF_DISP_OFF_C_STRIDE 0x254u

#define ZF_DISP_FORMAT_NV12 4u /* raw & 7 */
#define ZF_DISP_MIN_DIM     4u
#define ZF_DISP_MAX_DIM     8192u /* matches ZF_REID_MAX_FRAME_DIM */
#define ZF_DISP_MIN_ALIGN   32u   /* required Y/C base alignment */

/* One block of 4-byte register reads (raw little-endian values). */
typedef struct zf_disp_frame_snapshot {
    uint32_t format_raw; /* +0x200 */
    uint32_t ctrl_raw;   /* +0x204 (packing not decoded; compared for stability) */
    uint32_t size_raw;   /* +0x208: width[15:0], height[28:16] */
    uint32_t y_lo;       /* +0x210 */
    uint32_t y_hi;       /* +0x214: bits [3:0] = address [35:32] */
    uint32_t c_lo;       /* +0x230 */
    uint32_t c_hi;       /* +0x234 */
    uint32_t y_stride;   /* +0x250 */
    uint32_t c_stride;   /* +0x254 */
} zf_disp_frame_snapshot_t;

/* Validated NV12 frame view handed to zf_reid_tick(). */
typedef struct zf_disp_frame_view {
    z8_nv12_frame_t frame; /* y_plane/uv_plane = (uint8_t *)(uintptr_t)y_bus/c_bus */
    uint32_t format_raw;
    uint32_t ctrl_raw;
    uint32_t size_raw;
    uint32_t width;
    uint32_t height;
    uint32_t y_stride;
    uint32_t c_stride;
    uint64_t y_bus;
    uint64_t c_bus;
    uint32_t y_bytes; /* y_stride * height */
    uint32_t c_bytes; /* c_stride * (height / 2) */
} zf_disp_frame_view_t;

enum {
    ZF_DISP_OK = 0,
    ZF_DISP_UNSTABLE = -1,     /* two reads differ: frame flip/tearing; skip tick */
    ZF_DISP_BAD_FORMAT = -2,   /* not NV12 */
    ZF_DISP_BAD_GEOMETRY = -3, /* width/height/stride invalid for NV12 or worker */
    ZF_DISP_BAD_ADDRESS = -4,  /* 36-bit address malformed/unaligned/out of range */
    ZF_DISP_IO_ERROR = -5,     /* core.machine READ/INVALIDATE failed (device) */
    ZF_DISP_INVALID = -6       /* NULL argument */
};

/* True only when every compared field (geometry + address pairs) is identical.
 * +0x204 is included: it packs format-adjacent fields from the same writer
 * (FUN_402b3a00) and is stable within one stream. */
int zf_disp_snapshots_same(const zf_disp_frame_snapshot_t *a,
                           const zf_disp_frame_snapshot_t *b);

/* Pure validation/decoding of one snapshot into a z8_nv12_frame_t view. */
int zf_disp_decode(const zf_disp_frame_snapshot_t *snap, zf_disp_frame_view_t *out);

/* Require two snapshots to be identical, then decode the second one. */
int zf_disp_combine(const zf_disp_frame_snapshot_t *first,
                    const zf_disp_frame_snapshot_t *second,
                    zf_disp_frame_view_t *out);

#ifdef __cplusplus
}
#endif

#endif /* ZF_FRAME_H */
