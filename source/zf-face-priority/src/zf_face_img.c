/* SPDX-License-Identifier: GPL-3.0-only
 * zf_face_img.c - per-slot 64x64 RGB565 thumbnail container and NV12 packer.
 */
#include "zf_face_img.h"

#include <string.h>

static int32_t zfi_clamp(int32_t v, int32_t lo, int32_t hi)
{
    if (v < lo) {
        return lo;
    }
    if (v > hi) {
        return hi;
    }
    return v;
}

static uint16_t zfi_pack_rgb565(int32_t r, int32_t g, int32_t b)
{
    uint32_t ur = (uint32_t)zfi_clamp(r, 0, 255);
    uint32_t ug = (uint32_t)zfi_clamp(g, 0, 255);
    uint32_t ub = (uint32_t)zfi_clamp(b, 0, 255);
    return (uint16_t)(((ur >> 3u) << 11u) | ((ug >> 2u) << 5u) | (ub >> 3u));
}

uint32_t zf_face_img_crc32(const void *data, uint32_t bytes)
{
    const uint8_t *p = (const uint8_t *)data;
    uint32_t crc = UINT32_C(0xFFFFFFFF);
    uint32_t i;
    uint32_t b;

    if (!p) {
        return 0u;
    }
    for (i = 0u; i < bytes; ++i) {
        crc ^= (uint32_t)p[i];
        for (b = 0u; b < 8u; ++b) {
            uint32_t mask = (uint32_t)(-(int32_t)(crc & 1u));
            crc = (crc >> 1u) ^ (UINT32_C(0xEDB88320) & mask);
        }
    }
    return ~crc;
}

void zf_face_img_seal(zf_face_img_file_t *f, uint32_t slot, uint32_t valid)
{
    if (!f) {
        return;
    }
    f->hdr.magic = ZF_FACE_IMG_MAGIC;
    f->hdr.version = (uint16_t)ZF_FACE_IMG_VERSION;
    f->hdr.header_bytes = (uint16_t)ZF_FACE_IMG_HEADER_BYTES;
    f->hdr.total_bytes = (uint32_t)ZF_FACE_IMG_TOTAL_BYTES;
    f->hdr.slot = (uint8_t)(slot & 7u);
    f->hdr.valid = valid ? 1u : 0u;
    f->hdr.width = (uint8_t)ZF_FACE_IMG_DIM;
    f->hdr.height = (uint8_t)ZF_FACE_IMG_DIM;
    f->hdr.format = (uint8_t)ZF_FACE_IMG_FORMAT_RGB565;
    memset(f->hdr.reserved0, 0, sizeof(f->hdr.reserved0));
    memset(f->hdr.reserved1, 0, sizeof(f->hdr.reserved1));
    memset(f->hdr.reserved2, 0, sizeof(f->hdr.reserved2));
    f->hdr.crc32 = zf_face_img_crc32((const uint8_t *)f + 16u,
                                     (uint32_t)ZF_FACE_IMG_TOTAL_BYTES - 16u);
}

void zf_face_img_build(zf_face_img_file_t *f, uint32_t slot,
                       const uint16_t rgb565[ZF_FACE_IMG_PIXELS])
{
    if (!f) {
        return;
    }
    memset(f, 0, sizeof(*f));
    if (rgb565) {
        memcpy(f->pixels, rgb565, sizeof(f->pixels));
    }
    zf_face_img_seal(f, slot, 1u);
}

void zf_face_img_clear(zf_face_img_file_t *f, uint32_t slot)
{
    if (!f) {
        return;
    }
    memset(f, 0, sizeof(*f));
    zf_face_img_seal(f, slot, 0u);
}

int zf_face_img_check(const zf_face_img_file_t *f, uint32_t slot)
{
    if (!f) {
        return 1;
    }
    if (f->hdr.magic != ZF_FACE_IMG_MAGIC ||
        f->hdr.version != (uint16_t)ZF_FACE_IMG_VERSION ||
        f->hdr.header_bytes != (uint16_t)ZF_FACE_IMG_HEADER_BYTES ||
        f->hdr.total_bytes != (uint32_t)ZF_FACE_IMG_TOTAL_BYTES) {
        return 2;
    }
    if (f->hdr.width != (uint8_t)ZF_FACE_IMG_DIM ||
        f->hdr.height != (uint8_t)ZF_FACE_IMG_DIM ||
        f->hdr.format != (uint8_t)ZF_FACE_IMG_FORMAT_RGB565) {
        return 3;
    }
    if (f->hdr.slot != (uint8_t)(slot & 7u)) {
        return 4;
    }
    if (f->hdr.valid != 1u) {
        return 5;
    }
    if (zf_face_img_crc32((const uint8_t *)f + 16u,
                          (uint32_t)ZF_FACE_IMG_TOTAL_BYTES - 16u) != f->hdr.crc32) {
        return 6;
    }
    return 0;
}

int zf_face_img_valid(const zf_face_img_file_t *f, uint32_t slot)
{
    return zf_face_img_check(f, slot) == 0 ? 1 : 0;
}

int zf_face_img_pack_rgb565_from_nv12(const z8_nv12_frame_t *frame,
                                      int32_t x0, int32_t y0, int32_t x1, int32_t y1,
                                      uint16_t out[ZF_FACE_IMG_PIXELS])
{
    int32_t roi_w;
    int32_t roi_h;
    int32_t bw;
    int32_t bh;
    int32_t side;
    int32_t min_dim;
    int32_t cx;
    int32_t cy;
    int32_t sx0;
    int32_t sy0;
    int32_t step_q16;
    int32_t y_stride;
    int32_t uv_stride;
    int32_t max_y;
    int32_t max_x;
    int32_t max_uv_row;
    int32_t max_uv_x;
    uint32_t dy;
    uint32_t dx;

    if (!frame || !frame->y_plane || !frame->uv_plane || !out) {
        return 0;
    }
    roi_w = (int32_t)frame->width;
    roi_h = (int32_t)frame->height;
    if (roi_w < 8 || roi_h < 8) {
        return 0;
    }
    y_stride = (int32_t)frame->y_stride;
    uv_stride = (int32_t)frame->uv_stride;
    if (y_stride < roi_w || uv_stride < roi_w) {
        return 0;
    }

    /* Clamp the face box to the frame; degenerate boxes fall back to the
     * entire frame (same convention as the Z8 FaceVault packer). */
    if (x0 < 0) {
        x0 = 0;
    }
    if (y0 < 0) {
        y0 = 0;
    }
    if (x1 > roi_w) {
        x1 = roi_w;
    }
    if (y1 > roi_h) {
        y1 = roi_h;
    }
    bw = x1 - x0;
    bh = y1 - y0;
    if (bw < 4 || bh < 4) {
        x0 = 0;
        y0 = 0;
        x1 = roi_w;
        y1 = roi_h;
        bw = roi_w;
        bh = roi_h;
    }

    side = (bw > bh) ? bw : bh;
    side = (side * 13 + 5) / 10; /* +30% portrait headroom */
    min_dim = (roi_w < roi_h) ? roi_w : roi_h;
    if (side > min_dim) {
        side = min_dim;
    }
    if (side < 4) {
        side = 4;
    }

    cx = (x0 + x1) >> 1;
    cy = (y0 + y1) >> 1;
    cy -= (side / 25); /* slight upward shift (-4%) so hair is not clipped */

    sx0 = cx - (side >> 1);
    sy0 = cy - (side >> 1);
    if (sx0 < 0) {
        sx0 = 0;
    }
    if (sy0 < 0) {
        sy0 = 0;
    }
    if (sx0 + side > roi_w) {
        sx0 = roi_w - side;
    }
    if (sy0 + side > roi_h) {
        sy0 = roi_h - side;
    }
    if (sx0 < 0) {
        sx0 = 0;
    }
    if (sy0 < 0) {
        sy0 = 0;
    }

    step_q16 = (side << 16) / (int32_t)ZF_FACE_IMG_DIM;
    max_y = roi_h - 1;
    max_x = roi_w - 1;
    max_uv_row = (roi_h >> 1) - 1;
    if (max_uv_row < 0) {
        max_uv_row = 0;
    }
    max_uv_x = (roi_w >> 1) - 1;
    if (max_uv_x < 0) {
        max_uv_x = 0;
    }

    for (dy = 0u; dy < ZF_FACE_IMG_DIM; ++dy) {
        int32_t fy_q16 = (sy0 << 16) + (int32_t)dy * step_q16 + (step_q16 >> 1);
        int32_t iy0 = zfi_clamp(fy_q16 >> 16, 0, max_y);
        int32_t iy1 = (iy0 < max_y) ? (iy0 + 1) : iy0;
        int32_t wy = (fy_q16 >> 8) & 255;
        int32_t uvy = zfi_clamp(iy0 >> 1, 0, max_uv_row);
        const uint8_t *y_row0 = frame->y_plane + (size_t)iy0 * (size_t)y_stride;
        const uint8_t *y_row1 = frame->y_plane + (size_t)iy1 * (size_t)y_stride;
        const uint8_t *uv_row = frame->uv_plane + (size_t)uvy * (size_t)uv_stride;

        for (dx = 0u; dx < ZF_FACE_IMG_DIM; ++dx) {
            int32_t fx_q16 = (sx0 << 16) + (int32_t)dx * step_q16 + (step_q16 >> 1);
            int32_t ix0 = zfi_clamp(fx_q16 >> 16, 0, max_x);
            int32_t ix1 = (ix0 < max_x) ? (ix0 + 1) : ix0;
            int32_t wx = (fx_q16 >> 8) & 255;
            int32_t y00 = (int32_t)y_row0[ix0];
            int32_t y01 = (int32_t)y_row0[ix1];
            int32_t y10 = (int32_t)y_row1[ix0];
            int32_t y11 = (int32_t)y_row1[ix1];
            int32_t yt = y00 + (((y01 - y00) * wx) >> 8);
            int32_t yb = y10 + (((y11 - y10) * wx) >> 8);
            int32_t yv = yt + (((yb - yt) * wy) >> 8);
            int32_t uvx = zfi_clamp(ix0 >> 1, 0, max_uv_x) * 2;
            int32_t u = (int32_t)uv_row[uvx] - 128;
            int32_t v = (int32_t)uv_row[uvx + 1] - 128;
            int32_t r = yv + ((359 * v + 128) >> 8);
            int32_t g = yv - ((88 * u + 183 * v + 128) >> 8);
            int32_t b = yv + ((454 * u + 128) >> 8);

            out[dy * ZF_FACE_IMG_DIM + dx] = zfi_pack_rgb565(r, g, b);
        }
    }
    return 1;
}

int zf_face_img_build_from_nv12(zf_face_img_file_t *f, uint32_t slot,
                                const z8_nv12_frame_t *frame,
                                int32_t x0, int32_t y0, int32_t x1, int32_t y1)
{
    if (!f) {
        return 0;
    }
    memset(f, 0, sizeof(*f));
    if (!zf_face_img_pack_rgb565_from_nv12(frame, x0, y0, x1, y1, f->pixels)) {
        return 0;
    }
    zf_face_img_seal(f, slot, 1u);
    return 1;
}

void zf_face_img_to_rgba8(const uint16_t rgb565[ZF_FACE_IMG_PIXELS],
                          uint8_t rgba[ZF_FACE_IMG_PIXELS * 4u])
{
    uint32_t i;

    if (!rgb565 || !rgba) {
        return;
    }
    for (i = 0u; i < ZF_FACE_IMG_PIXELS; ++i) {
        uint32_t p = (uint32_t)rgb565[i];
        uint32_t r5 = (p >> 11) & 31u;
        uint32_t g6 = (p >> 5) & 63u;
        uint32_t b5 = p & 31u;
        rgba[i * 4u + 0u] = (uint8_t)((r5 << 3) | (r5 >> 2));
        rgba[i * 4u + 1u] = (uint8_t)((g6 << 2) | (g6 >> 4));
        rgba[i * 4u + 2u] = (uint8_t)((b5 << 3) | (b5 >> 2));
        rgba[i * 4u + 3u] = 0xFFu;
    }
}
