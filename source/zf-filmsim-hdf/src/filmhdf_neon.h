/* SPDX-License-Identifier: GPL-3.0-only
 * NEON-path entry point for the ported FilmSim HDF core.
 * Only invoked after the caller verified CPACR_EL1 permits EL1 FP/SIMD.
 */
#ifndef FILMHDF_NEON_H
#define FILMHDF_NEON_H

#include <stddef.h>
#include <stdint.h>
#include "filmhdf_core.h"

int filmhdf_apply_nv16_neon(uint8_t *y, uint8_t *c,
                            uint32_t width, uint32_t height,
                            uint32_t y_stride, uint32_t c_stride,
                            size_t y_bytes, size_t c_bytes,
                            const FilmHdfSettings *s, uint64_t shot_id,
                            const z8_zf_grain_maps *maps,
                            void *workspace, size_t workspace_bytes,
                            uint32_t *stages_applied_out);

#endif
