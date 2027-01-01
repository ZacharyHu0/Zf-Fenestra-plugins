/* SPDX-License-Identifier: GPL-3.0-only
 * zf_frame.c - pure DISP-UNIT1 NV12 snapshot validation (host-testable).
 */
#include "zf_frame.h"

#include <stddef.h>

#include "zf_bridge.h"
#include "zf_reid.h"

static uint64_t zf_disp_addr36(uint32_t lo, uint32_t hi)
{
    return ((uint64_t)(hi & 0xFu) << 32) | (uint64_t)lo;
}

int zf_disp_snapshots_same(const zf_disp_frame_snapshot_t *a,
                           const zf_disp_frame_snapshot_t *b)
{
    if (!a || !b) {
        return 0;
    }
    return a->format_raw == b->format_raw &&
           a->ctrl_raw == b->ctrl_raw &&
           a->size_raw == b->size_raw &&
           a->y_lo == b->y_lo &&
           a->y_hi == b->y_hi &&
           a->c_lo == b->c_lo &&
           a->c_hi == b->c_hi &&
           a->y_stride == b->y_stride &&
           a->c_stride == b->c_stride;
}

int zf_disp_decode(const zf_disp_frame_snapshot_t *snap, zf_disp_frame_view_t *out)
{
    uint32_t w, h, ys, cs;
    uint64_t y_bus, c_bus, y_bytes, c_bytes;

    if (!snap || !out) {
        return ZF_DISP_INVALID;
    }
    out->format_raw = snap->format_raw;
    out->ctrl_raw = snap->ctrl_raw;
    out->size_raw = snap->size_raw;
    if ((snap->format_raw & 7u) != ZF_DISP_FORMAT_NV12) {
        return ZF_DISP_BAD_FORMAT;
    }
    /* FUN_402b3a00: width = src[0x12] (low 16), height = src[0x14]&0x3fff
     * inserted at bits [28:16] (13-bit field); bits [31:29] stay zero. */
    if ((snap->size_raw >> 29) != 0u) {
        return ZF_DISP_BAD_GEOMETRY;
    }
    w = snap->size_raw & 0xFFFFu;
    h = (snap->size_raw >> 16) & 0x1FFFu;
    if (w < ZF_DISP_MIN_DIM || h < ZF_DISP_MIN_DIM ||
        w > ZF_DISP_MAX_DIM || h > ZF_DISP_MAX_DIM) {
        return ZF_DISP_BAD_GEOMETRY;
    }
    /* NV12: 4:2:0 requires even width/height; worker clamps to (dim>>1)-1. */
    if ((w & 1u) != 0u || (h & 1u) != 0u) {
        return ZF_DISP_BAD_GEOMETRY;
    }
    ys = snap->y_stride;
    cs = snap->c_stride;
    if (ys < w || cs < w || ys > ZF_DISP_MAX_DIM || cs > ZF_DISP_MAX_DIM ||
        (ys & 1u) != 0u || (cs & 1u) != 0u) {
        return ZF_DISP_BAD_GEOMETRY;
    }
    /* High nibble registers are written with ubfx #0x20,#0x4; anything above
     * bit 3 is unexpected and must not be masked away silently. */
    if ((snap->y_hi & ~0xFu) != 0u || (snap->c_hi & ~0xFu) != 0u) {
        return ZF_DISP_BAD_ADDRESS;
    }
    y_bus = zf_disp_addr36(snap->y_lo, snap->y_hi);
    c_bus = zf_disp_addr36(snap->c_lo, snap->c_hi);
    if ((y_bus & (ZF_DISP_MIN_ALIGN - 1u)) != 0u ||
        (c_bus & (ZF_DISP_MIN_ALIGN - 1u)) != 0u) {
        return ZF_DISP_BAD_ADDRESS;
    }
    y_bytes = (uint64_t)ys * (uint64_t)h;
    c_bytes = (uint64_t)cs * (uint64_t)(h / 2u);
    if (y_bytes > 0xFFFFFFFFu || c_bytes > 0xFFFFFFFFu) {
        return ZF_DISP_BAD_GEOMETRY;
    }
    if (!zf_bridge_dram_window_ok(y_bus, y_bytes) ||
        !zf_bridge_dram_window_ok(c_bus, c_bytes)) {
        return ZF_DISP_BAD_ADDRESS;
    }
    out->width = w;
    out->height = h;
    out->y_stride = ys;
    out->c_stride = cs;
    out->y_bus = y_bus;
    out->c_bus = c_bus;
    out->y_bytes = (uint32_t)y_bytes;
    out->c_bytes = (uint32_t)c_bytes;
    out->frame.y_plane = (const uint8_t *)(uintptr_t)y_bus;
    out->frame.uv_plane = (const uint8_t *)(uintptr_t)c_bus;
    out->frame.width = (uint16_t)w;
    out->frame.height = (uint16_t)h;
    out->frame.y_stride = (uint16_t)ys;
    out->frame.uv_stride = (uint16_t)cs;
    return ZF_DISP_OK;
}

int zf_disp_combine(const zf_disp_frame_snapshot_t *first,
                    const zf_disp_frame_snapshot_t *second,
                    zf_disp_frame_view_t *out)
{
    if (!first || !second || !out) {
        return ZF_DISP_INVALID;
    }
    if (!zf_disp_snapshots_same(first, second)) {
        return ZF_DISP_UNSTABLE;
    }
    return zf_disp_decode(second, out);
}
