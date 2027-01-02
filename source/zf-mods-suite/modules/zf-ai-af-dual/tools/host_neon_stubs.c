/* SPDX-License-Identifier: GPL-3.0-only
 * x86-64 host-test stubs for the AArch64 NEON symbols. The scalar host build
 * cannot execute them; any accidental call traps immediately. The real NEON
 * kernels are compiled and linked into the AArch64 module
 * (simd_facenp_neon.c / simd_hd_crop_neon.c).
 */
#include <stdint.h>
#include "z8_facenp_runtime.h"
#include "z8_hd_crop.h"

uint64_t z8_nv12_strip_to_bgr_planar_luma_neon(
    const uint8_t *y_strip, const uint8_t *uv_strip, uint32_t w, uint32_t h,
    uint8_t *dst_b, uint8_t *dst_g, uint8_t *dst_r)
{
    (void)y_strip; (void)uv_strip; (void)w; (void)h; (void)dst_b; (void)dst_g; (void)dst_r;
    __builtin_trap();
}

void z8_nv12_strip_to_bgr_planar_neon(
    const uint8_t *y_strip, const uint8_t *uv_strip, uint32_t w, uint32_t h,
    uint8_t *dst_b, uint8_t *dst_g, uint8_t *dst_r)
{
    (void)y_strip; (void)uv_strip; (void)w; (void)h; (void)dst_b; (void)dst_g; (void)dst_r;
    __builtin_trap();
}

void z8_memcpy64_nc_neon(void *dst, const void *src, uint32_t bytes)
{
    (void)dst; (void)src; (void)bytes;
    __builtin_trap();
}

int z8_facenp_run_stem_neon(
    const Z8FaceNpHeader *hdr, const Z8FaceNpStemBlob *stem, const int8_t *in_96x64x3,
    int8_t *scratch, uint32_t scratch_bytes, int16_t *out_reg1_in)
{
    (void)hdr; (void)stem; (void)in_96x64x3; (void)scratch; (void)scratch_bytes;
    (void)out_reg1_in;
    __builtin_trap();
}
