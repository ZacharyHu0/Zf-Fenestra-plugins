/* SPDX-License-Identifier: GPL-3.0-only
 * zf_face_img.h - per-slot 64x64 RGB565 face thumbnail sidecar (FACEIMGn.BIN)
 * and NV12 -> RGB565 -> RGBA8 packing helpers (pure, host-tested).
 *
 * Container (8,256 B little-endian):
 *   offset 0x00  zf_face_img_header_t (64 B)
 *     0x00 u32 magic       = 0x4D49465A ("ZFIM")
 *     0x04 u16 version     = 1
 *     0x06 u16 header_bytes= 64
 *     0x08 u32 total_bytes = 8256
 *     0x0C u32 crc32       = IEEE CRC32 over bytes[16..8256)
 *     0x10 u8  slot        = 0..7
 *     0x11 u8  valid       = 1 when pixels present, 0 for a cleared slot
 *     0x12 u8  width       = 64
 *     0x13 u8  height      = 64
 *     0x14 u8  format      = 1 (RGB565 little-endian, top-down)
 *     0x15..0x3F reserved (zero)
 *   offset 0x40  uint16_t pixels[4096] (64*64 RGB565 LE)
 *
 * Separate from the FACEGAL2.BIN (Z8F2) gallery: the gallery keeps 64-D
 * embeddings only; this sidecar stores one small preview per slot, written at
 * enrollment and cleared with the slot. Existing enrollments made before
 * v2.11 have no sidecar (no image) until re-registered.
 */
#ifndef ZF_FACE_IMG_H
#define ZF_FACE_IMG_H

#include <stddef.h>
#include <stdint.h>

#include "z8_reid_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define ZF_FACE_IMG_MAGIC UINT32_C(0x4D49465A)
#define ZF_FACE_IMG_VERSION 1u
#define ZF_FACE_IMG_HEADER_BYTES 64u
#define ZF_FACE_IMG_DIM 64u
#define ZF_FACE_IMG_PIXELS (ZF_FACE_IMG_DIM * ZF_FACE_IMG_DIM)
#define ZF_FACE_IMG_TOTAL_BYTES (ZF_FACE_IMG_HEADER_BYTES + ZF_FACE_IMG_PIXELS * 2u)
#define ZF_FACE_IMG_FORMAT_RGB565 1u

typedef struct zf_face_img_header {
    uint32_t magic;
    uint16_t version;
    uint16_t header_bytes;
    uint32_t total_bytes;
    uint32_t crc32;
    uint8_t  slot;
    uint8_t  valid;
    uint8_t  width;
    uint8_t  height;
    uint8_t  format;
    uint8_t  reserved0[3];
    uint8_t  reserved1[8];
    uint8_t  reserved2[32];
} zf_face_img_header_t;

typedef struct zf_face_img_file {
    zf_face_img_header_t hdr;
    uint16_t pixels[ZF_FACE_IMG_PIXELS];
} zf_face_img_file_t;

_Static_assert(sizeof(zf_face_img_header_t) == ZF_FACE_IMG_HEADER_BYTES,
               "zf_face_img_header_t must be 64 bytes");
_Static_assert(offsetof(zf_face_img_file_t, pixels) == ZF_FACE_IMG_HEADER_BYTES,
               "pixels must start at offset 64");
_Static_assert(sizeof(zf_face_img_file_t) == ZF_FACE_IMG_TOTAL_BYTES,
               "zf_face_img_file_t must be 8,256 bytes");

/* Tableless IEEE 802.3 CRC32 (poly 0xEDB88320, init 0xFFFFFFFF, final xor). */
uint32_t zf_face_img_crc32(const void *data, uint32_t bytes);

/* Fill header fields for slot (0..7) and seal the CRC over bytes[16..8256).
 * Reserved header bytes are zeroed. Caller owns pixels. */
void zf_face_img_seal(zf_face_img_file_t *f, uint32_t slot, uint32_t valid);

/* Zero the whole container, copy rgb565 pixels (if non-NULL), seal valid=1. */
void zf_face_img_build(zf_face_img_file_t *f, uint32_t slot,
                       const uint16_t rgb565[ZF_FACE_IMG_PIXELS]);

/* Zero the whole container and seal valid=0 (cleared slot marker). */
void zf_face_img_clear(zf_face_img_file_t *f, uint32_t slot);

/* Full container check for slot: magic/version/header_bytes/total_bytes/pixels
 * geometry/format/slot/valid==1 and CRC over bytes[16..8256). */
int zf_face_img_valid(const zf_face_img_file_t *f, uint32_t slot);

/* Detailed container check: 0 = valid, 1 = NULL, 2 = identity header mismatch
 * (magic/version/header_bytes/total_bytes), 3 = geometry/format mismatch,
 * 4 = slot mismatch, 5 = valid != 1 (cleared marker), 6 = CRC mismatch. */
int zf_face_img_check(const zf_face_img_file_t *f, uint32_t slot);

/* Pure-integer BT.601 NV12 -> 64x64 RGB565 portrait thumbnail. Expands the
 * tight face box by +30% margin (square-clamped inside the frame) and samples
 * 2x2 bilinear Y + nearest UV using the frame's y_stride/uv_stride. Requires
 * an even frame width (1024/1280/640 on device). Returns 1 on success, 0 on
 * bad arguments/degenerate frame; a face box with w or h < 4 falls back to the
 * whole frame (same as z8_face_vault_pack_rgb565_from_nv12). */
int zf_face_img_pack_rgb565_from_nv12(const z8_nv12_frame_t *frame,
                                      int32_t x0, int32_t y0, int32_t x1, int32_t y1,
                                      uint16_t out[ZF_FACE_IMG_PIXELS]);

/* Build a sealed valid container directly from an NV12 frame + face box.
 * Returns 1 when packing succeeded (container sealed), 0 otherwise (container
 * left zeroed). */
int zf_face_img_build_from_nv12(zf_face_img_file_t *f, uint32_t slot,
                                const z8_nv12_frame_t *frame,
                                int32_t x0, int32_t y0, int32_t x1, int32_t y1);

/* Expand RGB565 (5/6/5) to top-down non-premultiplied RGBA8 (alpha 255),
 * 16,384 bytes: r = (r5<<3)|(r5>>2), g = (g6<<2)|(g6>>4), b = (b5<<3)|(b5>>2). */
void zf_face_img_to_rgba8(const uint16_t rgb565[ZF_FACE_IMG_PIXELS],
                          uint8_t rgba[ZF_FACE_IMG_PIXELS * 4u]);

#ifdef __cplusplus
}
#endif

#endif /* ZF_FACE_IMG_H */
