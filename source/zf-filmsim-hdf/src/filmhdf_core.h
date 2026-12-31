/* SPDX-License-Identifier: GPL-3.0-only
 * FilmSim HDF plugin core helpers for the Fenestra v1.0 native module.
 * Pure C11: no Fenestra API dependency, shared by the camera module and host tests.
 */
#ifndef FILMHDF_CORE_H
#define FILMHDF_CORE_H

#include <stddef.h>
#include <stdint.h>
#include "z8_filmsim_abi.h"
#include "z8_filmsim_pipeline.h"
#include "z8_zf_grain.h"

#define FILMHDF_CFG_FILE_BYTES 32u
#define FILMHDF_CFG_MAGIC UINT32_C(0x31444846) /* "FHD1" little-endian */
#define FILMHDF_CFG_VERSION 1u

/* On-card settings file (32 bytes little-endian). crc32 covers all 32 bytes
 * with the crc32 field itself zeroed. */
typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t bytes;
    uint32_t seq;
    uint32_t crc32;
    uint8_t enabled;
    uint8_t hdf_level;
    uint8_t hdf_style;
    uint8_t grain_intensity;
    uint8_t grain_size;
    uint8_t grain_blur;
    uint8_t reserved[10];
} FilmHdfFile;

_Static_assert(sizeof(FilmHdfFile) == FILMHDF_CFG_FILE_BYTES, "FilmHdfFile must be 32 bytes");

typedef struct {
    uint8_t enabled;
    uint8_t hdf_level;       /* Z8_HDF_OFF..Z8_HDF_STRONG */
    uint8_t hdf_style;       /* Z8_HDF_STYLE_STANDARD..Z8_HDF_STYLE_WHITE_MIST */
    uint8_t grain_intensity; /* 0..Z8_ZF_INTENSITY_MAX */
    uint8_t grain_size;      /* 1..3 */
    uint8_t grain_blur;      /* 0=Zf Exact, 1=Sharp */
} FilmHdfSettings;

void filmhdf_default_settings(FilmHdfSettings *s);
int filmhdf_settings_valid(const FilmHdfSettings *s);
void filmhdf_file_finalize(FilmHdfFile *f, const FilmHdfSettings *s, uint32_t seq);
int filmhdf_file_parse(const FilmHdfFile *f, FilmHdfSettings *out);

/* Builds a valid Z8FilmSimConfig. Returns 1 when at least one stage is active,
 * 0 when the settings are dormant (or invalid/disabled). */
int filmhdf_build_z8_config(const FilmHdfSettings *s, uint32_t seq, Z8FilmSimConfig *cfg);

/* Required shared workspace bytes for the active settings (0 when dormant). */
uint32_t filmhdf_workspace_bytes(const FilmHdfSettings *s);

/* Applies the HDF -> Zf Grain pipeline to a single NV16 (4:2:2) still plane.
 * The frame must be writable CPU memory; validation failures return negative
 * values before any pixel is written. Returns 0 on success, 1 on dormant
 * bypass, negative on error (see z8_filmsim_result). */
int filmhdf_apply_nv16(uint8_t *y, uint8_t *c,
                       uint32_t width, uint32_t height,
                       uint32_t y_stride, uint32_t c_stride,
                       size_t y_bytes, size_t c_bytes,
                       const FilmHdfSettings *s, uint64_t shot_id,
                       const z8_zf_grain_maps *maps,
                       void *workspace, size_t workspace_bytes,
                       uint32_t *stages_applied_out);

/* NV16 (4:2:2) area-average downscale: fills the whole dst_full_w x dst_full_h
 * active area (Y=0, C=128 neutral) then resamples src into the content region
 * at row dst_y_off. Content dimensions content_w x content_h are independent
 * of dst_full_w/h so 160x120 IFD1 can use the stock 160x106 content at y=7.
 * All arithmetic is integer (no FP/SIMD). Returns 0 on success, -1 on invalid
 * arguments/sizes. */
int filmhdf_resample_nv16(uint8_t *dst_y, uint8_t *dst_c,
                          uint32_t dst_full_w, uint32_t dst_full_h,
                          uint32_t dst_y_off,
                          uint32_t content_w, uint32_t content_h,
                          uint32_t dst_y_stride, uint32_t dst_c_stride,
                          size_t dst_y_bytes, size_t dst_c_bytes,
                          const uint8_t *src_y, const uint8_t *src_c,
                          uint32_t src_w, uint32_t src_h,
                          uint32_t src_y_stride, uint32_t src_c_stride,
                          size_t src_y_bytes, size_t src_c_bytes);

#endif
