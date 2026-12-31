/* SPDX-License-Identifier: GPL-3.0-only
 * FilmSim HDF plugin core helpers (config persistence + NV16 apply wrapper).
 */
#include "filmhdf_core.h"

static void bytes_zero(void *dst, size_t n)
{
    uint8_t *p = (uint8_t *)dst;
    size_t i;
    for (i = 0u; i < n; ++i) {
        p[i] = 0u;
    }
}

static void bytes_copy(void *dst, const void *src, size_t n)
{
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    size_t i;
    for (i = 0u; i < n; ++i) {
        d[i] = s[i];
    }
}

void filmhdf_default_settings(FilmHdfSettings *s)
{
    if (!s) {
        return;
    }
    bytes_zero(s, sizeof(*s));
    s->enabled = 0u;
    s->hdf_level = Z8_HDF_OFF;
    s->hdf_style = Z8_HDF_STYLE_STANDARD;
    s->grain_intensity = 0u;
    s->grain_size = Z8_ZF_SIZE_DEFAULT;
    s->grain_blur = Z8_ZF_BLUR_DEFAULT;
}

int filmhdf_settings_valid(const FilmHdfSettings *s)
{
    if (!s) {
        return 0;
    }
    if (s->enabled > 1u ||
        s->hdf_level > Z8_HDF_STRONG ||
        s->hdf_style > Z8_HDF_STYLE_MAX ||
        s->grain_intensity > Z8_ZF_INTENSITY_MAX ||
        s->grain_size < Z8_ZF_SIZE_MIN || s->grain_size > Z8_ZF_SIZE_MAX ||
        s->grain_blur > Z8_ZF_BLUR_SHARP) {
        return 0;
    }
    return 1;
}

void filmhdf_file_finalize(FilmHdfFile *f, const FilmHdfSettings *s, uint32_t seq)
{
    if (!f || !s) {
        return;
    }
    bytes_zero(f, sizeof(*f));
    f->magic = FILMHDF_CFG_MAGIC;
    f->version = (uint16_t)FILMHDF_CFG_VERSION;
    f->bytes = (uint16_t)FILMHDF_CFG_FILE_BYTES;
    f->seq = seq;
    f->enabled = s->enabled;
    f->hdf_level = s->hdf_level;
    f->hdf_style = s->hdf_style;
    f->grain_intensity = s->grain_intensity;
    f->grain_size = s->grain_size;
    f->grain_blur = s->grain_blur;
    f->crc32 = z8_filmsim_crc32_ieee(f, sizeof(*f));
}

int filmhdf_file_parse(const FilmHdfFile *f, FilmHdfSettings *out)
{
    uint8_t raw[FILMHDF_CFG_FILE_BYTES];
    uint32_t expected;
    FilmHdfSettings s;
    uint32_t i;

    if (!f || !out) {
        return 0;
    }
    if (f->magic != FILMHDF_CFG_MAGIC ||
        f->version != FILMHDF_CFG_VERSION ||
        f->bytes != FILMHDF_CFG_FILE_BYTES) {
        return 0;
    }
    for (i = 0u; i < (uint32_t)sizeof(f->reserved); ++i) {
        if (f->reserved[i] != 0u) {
            return 0;
        }
    }
    bytes_copy(raw, f, sizeof(raw));
    raw[12] = 0u;
    raw[13] = 0u;
    raw[14] = 0u;
    raw[15] = 0u;
    expected = z8_filmsim_crc32_ieee(raw, sizeof(raw));
    if (f->crc32 != expected) {
        return 0;
    }
    bytes_zero(&s, sizeof(s));
    s.enabled = f->enabled;
    s.hdf_level = f->hdf_level;
    s.hdf_style = f->hdf_style;
    s.grain_intensity = f->grain_intensity;
    s.grain_size = f->grain_size;
    s.grain_blur = f->grain_blur;
    if (!filmhdf_settings_valid(&s)) {
        return 0;
    }
    *out = s;
    return 1;
}

int filmhdf_build_z8_config(const FilmHdfSettings *s, uint32_t seq, Z8FilmSimConfig *cfg)
{
    if (!s || !cfg || !filmhdf_settings_valid(s) || !s->enabled) {
        return 0;
    }
    z8_filmsim_cfg_default(cfg);
    cfg->film_style = (s->grain_intensity > 0u) ? (uint8_t)Z8_STYLE_NIKON_ZF : (uint8_t)Z8_STYLE_OFF;
    cfg->zf_intensity = s->grain_intensity;
    cfg->zf_size = s->grain_size;
    cfg->zf_blur_mode = s->grain_blur;
    cfg->hdf_level = s->hdf_level;
    cfg->hdf_style = s->hdf_style;
    z8_filmsim_cfg_finalize(cfg, seq);
    if (!z8_filmsim_cfg_validate(cfg)) {
        return 0;
    }
    if (z8_filmsim_cfg_is_dormant(cfg)) {
        return 0;
    }
    return 1;
}

uint32_t filmhdf_workspace_bytes(const FilmHdfSettings *s)
{
    if (!s || !filmhdf_settings_valid(s) || !s->enabled) {
        return 0u;
    }
    if (s->hdf_level >= Z8_HDF_WEAK && s->hdf_level <= Z8_HDF_STRONG) {
        return Z8_FILMSIM_WORKSPACE_BYTES;
    }
    if (s->grain_intensity > 0u) {
        return Z8_FILMSIM_GRAIN_WS_MIN;
    }
    return 0u;
}

int filmhdf_apply_nv16(uint8_t *y, uint8_t *c,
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
    if (z8_filmsim_cfg_needs_grain(&cfg) &&
        (!maps || !maps->map0 || !maps->map1)) {
        return Z8_FS_E_ASSET;
    }
    bytes_zero(&job, sizeof(job));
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
    rc = z8_filmsim_apply_group(&job, workspace, workspace_bytes);
    return rc;
}


int filmhdf_resample_nv16(uint8_t *dst_y, uint8_t *dst_c,
                          uint32_t dst_full_w, uint32_t dst_full_h,
                          uint32_t dst_y_off,
                          uint32_t content_w, uint32_t content_h,
                          uint32_t dst_y_stride, uint32_t dst_c_stride,
                          size_t dst_y_bytes, size_t dst_c_bytes,
                          const uint8_t *src_y, const uint8_t *src_c,
                          uint32_t src_w, uint32_t src_h,
                          uint32_t src_y_stride, uint32_t src_c_stride,
                          size_t src_y_bytes, size_t src_c_bytes)
{
    size_t dmin, dminc, smin, sminc;
    uint32_t cw_pairs, sw_pairs, xd, yd, xp;
    uint64_t sy0, sy1;

    if (!dst_y || !dst_c || !src_y || !src_c) {
        return -1;
    }
    if (dst_full_w == 0u || dst_full_h == 0u || content_w == 0u || content_h == 0u ||
        src_w == 0u || src_h == 0u) {
        return -1;
    }
    if ((dst_full_w & 1u) != 0u || (content_w & 1u) != 0u || (src_w & 1u) != 0u) {
        return -1;
    }
    if (content_w > dst_full_w || dst_y_off > dst_full_h ||
        content_h > dst_full_h - dst_y_off) {
        return -1;
    }
    if (dst_y_stride < dst_full_w || dst_c_stride < dst_full_w ||
        src_y_stride < src_w || src_c_stride < src_w) {
        return -1;
    }
    dmin = (size_t)(dst_full_h - 1u) * (size_t)dst_y_stride + (size_t)dst_full_w;
    dminc = (size_t)(dst_full_h - 1u) * (size_t)dst_c_stride + (size_t)dst_full_w;
    smin = (size_t)(src_h - 1u) * (size_t)src_y_stride + (size_t)src_w;
    sminc = (size_t)(src_h - 1u) * (size_t)src_c_stride + (size_t)src_w;
    if (dst_y_bytes < dmin || dst_c_bytes < dminc ||
        src_y_bytes < smin || src_c_bytes < sminc) {
        return -1;
    }

    /* Neutral letterbox fill (Y black, CbCr 128) across the full active area. */
    for (yd = 0u; yd < dst_full_h; ++yd) {
        uint8_t *dy = dst_y + (size_t)yd * (size_t)dst_y_stride;
        uint8_t *dc = dst_c + (size_t)yd * (size_t)dst_c_stride;
        for (xd = 0u; xd < dst_full_w; ++xd) {
            dy[xd] = 0u;
        }
        for (xd = 0u; xd < dst_full_w; ++xd) {
            dc[xd] = 128u;
        }
    }

    cw_pairs = content_w >> 1;
    sw_pairs = src_w >> 1;

    for (yd = 0u; yd < content_h; ++yd) {
        uint8_t *dy = dst_y + (size_t)(dst_y_off + yd) * (size_t)dst_y_stride;
        uint8_t *dc = dst_c + (size_t)(dst_y_off + yd) * (size_t)dst_c_stride;
        uint32_t sy;
        sy0 = (uint64_t)yd * (uint64_t)src_h / (uint64_t)content_h;
        sy1 = (uint64_t)(yd + 1u) * (uint64_t)src_h / (uint64_t)content_h;
        if (sy1 <= sy0) {
            sy1 = sy0 + 1u;
        }
        if (sy1 > (uint64_t)src_h) {
            sy1 = (uint64_t)src_h;
        }
        for (xd = 0u; xd < content_w; ++xd) {
            uint64_t sx0 = (uint64_t)xd * (uint64_t)src_w / (uint64_t)content_w;
            uint64_t sx1 = (uint64_t)(xd + 1u) * (uint64_t)src_w / (uint64_t)content_w;
            uint64_t sum = 0u;
            uint32_t cnt = 0u;
            uint32_t sx;
            if (sx1 <= sx0) {
                sx1 = sx0 + 1u;
            }
            if (sx1 > (uint64_t)src_w) {
                sx1 = (uint64_t)src_w;
            }
            for (sy = (uint32_t)sy0; sy < (uint32_t)sy1; ++sy) {
                const uint8_t *row = src_y + (size_t)sy * (size_t)src_y_stride;
                for (sx = (uint32_t)sx0; sx < (uint32_t)sx1; ++sx) {
                    sum += (uint64_t)row[sx];
                }
                cnt += (uint32_t)(sx1 - sx0);
            }
            if (cnt == 0u) {
                return -1;
            }
            dy[xd] = (uint8_t)((sum + (uint64_t)(cnt >> 1)) / (uint64_t)cnt);
        }
        for (xp = 0u; xp < cw_pairs; ++xp) {
            uint64_t p0 = (uint64_t)xp * (uint64_t)sw_pairs / (uint64_t)cw_pairs;
            uint64_t p1 = (uint64_t)(xp + 1u) * (uint64_t)sw_pairs / (uint64_t)cw_pairs;
            uint64_t cb = 0u, cr = 0u;
            uint32_t cnt = 0u;
            uint32_t sp;
            if (p1 <= p0) {
                p1 = p0 + 1u;
            }
            if (p1 > (uint64_t)sw_pairs) {
                p1 = (uint64_t)sw_pairs;
            }
            for (sy = (uint32_t)sy0; sy < (uint32_t)sy1; ++sy) {
                const uint8_t *row = src_c + (size_t)sy * (size_t)src_c_stride;
                for (sp = (uint32_t)p0; sp < (uint32_t)p1; ++sp) {
                    cb += (uint64_t)row[(size_t)sp * 2u];
                    cr += (uint64_t)row[(size_t)sp * 2u + 1u];
                }
                cnt += (uint32_t)(p1 - p0);
            }
            if (cnt == 0u) {
                return -1;
            }
            dc[(size_t)xp * 2u] = (uint8_t)((cb + (uint64_t)(cnt >> 1)) / (uint64_t)cnt);
            dc[(size_t)xp * 2u + 1u] = (uint8_t)((cr + (uint64_t)(cnt >> 1)) / (uint64_t)cnt);
        }
    }
    return 0;
}
