/* SPDX-License-Identifier: GPL-3.0-only
 * NEON-path implementation: same validation/contract as filmhdf_apply_nv16,
 * but dispatches into the renamed NEON copy of the Z8 filmsim core.
 * Compiled with FP/Advanced SIMD enabled. Called only when CPACR_EL1 allows
 * EL1 FP/SIMD; otherwise the module calls the scalar copy instead.
 */
#include "filmhdf_neon.h"

extern int neon_z8_filmsim_apply_group(const z8_filmsim_job *job,
                                       void *workspace, size_t workspace_bytes);

static void neon_zero(void *dst, size_t n)
{
    uint8_t *p = (uint8_t *)dst;
    size_t i;
    for (i = 0u; i < n; ++i) {
        p[i] = 0u;
    }
}

int filmhdf_apply_nv16_neon(uint8_t *y, uint8_t *c,
                            uint32_t width, uint32_t height,
                            uint32_t y_stride, uint32_t c_stride,
                            size_t y_bytes, size_t c_bytes,
                            const FilmHdfSettings *s, uint64_t shot_id,
                            const z8_zf_grain_maps *maps,
                            void *workspace, size_t workspace_bytes,
                            uint32_t *stages_applied_out)
{
    Z8FilmSimConfig cfg;
    z8_filmsim_job job;
    size_t min_y, min_c;
    int rc;

    if (stages_applied_out) {
        *stages_applied_out = 0u;
    }
    if (!s || !filmhdf_settings_valid(s)) {
        return Z8_FS_E_ARGUMENT;
    }
    if (!s->enabled) {
        return Z8_FS_BYPASS;
    }
    if (!y || !c || width == 0u || height == 0u ||
        width > Z8_FILMSIM_MAX_WIDTH || height > Z8_FILMSIM_MAX_HEIGHT ||
        (width & 3u) != 0u || y_stride < width || c_stride < width) {
        return Z8_FS_E_FORMAT;
    }
    min_y = (size_t)(height - 1u) * (size_t)y_stride + (size_t)width;
    min_c = (size_t)(height - 1u) * (size_t)c_stride + (size_t)width;
    if (y_bytes < min_y || c_bytes < min_c) {
        return Z8_FS_E_CAPACITY;
    }
    if (shot_id == 0u) {
        return Z8_FS_E_ARGUMENT;
    }
    if (!filmhdf_build_z8_config(s, (uint32_t)(shot_id & UINT32_C(0xffffffff)), &cfg)) {
        return Z8_FS_BYPASS;
    }
    if (cfg.film_style != Z8_STYLE_OFF && cfg.zf_intensity > 0u &&
        (!maps || !maps->map0 || !maps->map1)) {
        return Z8_FS_E_ASSET;
    }
    neon_zero(&job, sizeof(job));
    job.abi = Z8_FILMSIM_PIPELINE_ABI;
    job.count = 1u;
    job.analysis_index = 0u;
    job.shot_id = shot_id;
    job.cfg = cfg;
    job.assets.zf_maps = maps;
    job.assets.xm6_bridge = NULL;
    job.assets.xm6_zf_raw_buf = NULL;
    job.planes[0].y = y;
    job.planes[0].c = c;
    job.planes[0].y_bytes = y_bytes;
    job.planes[0].c_bytes = c_bytes;
    job.planes[0].width = width;
    job.planes[0].height = height;
    job.planes[0].y_stride = y_stride;
    job.planes[0].c_stride = c_stride;
    job.planes[0].format = Z8_FS_FMT_NV16;
    job.planes[0].is_full_res = 1u;
    job.stages_applied_out = stages_applied_out;
    job.cancelled = NULL;
    job.cancel_ctx = NULL;
    rc = neon_z8_filmsim_apply_group(&job, workspace, workspace_bytes);
    return rc;
}
