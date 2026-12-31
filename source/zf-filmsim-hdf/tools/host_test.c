/* SPDX-License-Identifier: GPL-3.0-only
 * Host-side verification of the ported FilmSim HDF core and plugin helpers.
 * Builds with -DHDF_SCALAR -DZF_GRAIN_SCALAR on any C11 host compiler.
 */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "filmhdf_core.h"

static void test_config(void)
{
    FilmHdfSettings s, back;
    FilmHdfFile f, bad;
    Z8FilmSimConfig cfg;
    uint8_t raw[sizeof(f)];

    filmhdf_default_settings(&s);
    assert(s.enabled == 0u && s.hdf_level == 0u && s.hdf_style == 0u);
    assert(s.grain_intensity == 0u && s.grain_size == 2u && s.grain_blur == 1u);
    assert(filmhdf_settings_valid(&s));
    assert(filmhdf_workspace_bytes(&s) == 0u);
    assert(filmhdf_build_z8_config(&s, 1u, &cfg) == 0);

    s.enabled = 1u; /* enabled but both stages Off: still dormant */
    assert(filmhdf_workspace_bytes(&s) == 0u);
    assert(filmhdf_build_z8_config(&s, 1u, &cfg) == 0);

    s.grain_intensity = 3u; s.grain_size = 2u; s.grain_blur = 1u;
    s.hdf_level = 0u;
    assert(filmhdf_workspace_bytes(&s) == Z8_FILMSIM_GRAIN_WS_MIN);
    assert(filmhdf_build_z8_config(&s, 7u, &cfg) == 1);
    assert(cfg.film_style == Z8_STYLE_NIKON_ZF);
    assert(cfg.zf_intensity == 3u && cfg.zf_size == 2u && cfg.zf_blur_mode == 1u);
    assert(cfg.hdf_level == 0u && cfg.hdf_style == 0u && cfg.seq == 7u);
    assert(z8_filmsim_cfg_validate(&cfg));

    s.hdf_level = 2u; s.hdf_style = 2u; s.grain_intensity = 0u;
    assert(filmhdf_workspace_bytes(&s) == Z8_FILMSIM_WORKSPACE_BYTES);
    assert(filmhdf_build_z8_config(&s, 8u, &cfg) == 1);
    assert(cfg.film_style == Z8_STYLE_OFF);
    assert(cfg.hdf_level == 2u && cfg.hdf_style == 2u);
    assert(z8_filmsim_cfg_needs_hdf(&cfg) && !z8_filmsim_cfg_needs_grain(&cfg));

    /* Persisted file roundtrip + corruption / range / reserved rejection. */
    filmhdf_file_finalize(&f, &s, 42u);
    assert(f.magic == FILMHDF_CFG_MAGIC && f.version == 1u && f.bytes == 32u && f.seq == 42u);
    assert(filmhdf_file_parse(&f, &back) == 1);
    assert(back.enabled == s.enabled && back.hdf_level == s.hdf_level &&
           back.hdf_style == s.hdf_style && back.grain_intensity == s.grain_intensity &&
           back.grain_size == s.grain_size && back.grain_blur == s.grain_blur);

    bad = f; bad.crc32 ^= 1u;
    assert(filmhdf_file_parse(&bad, &back) == 0);
    bad = f; bad.reserved[0] = 1u;
    assert(filmhdf_file_parse(&bad, &back) == 0);
    s.hdf_level = 9u;
    assert(!filmhdf_settings_valid(&s));

    /* Verify CRC field is actually zeroed during computation. */
    filmhdf_default_settings(&s);
    s.enabled = 1u; s.hdf_level = 1u;
    filmhdf_file_finalize(&f, &s, 1u);
    memcpy(raw, &f, sizeof(raw));
    raw[12] = raw[13] = raw[14] = raw[15] = 0u;
    assert(f.crc32 == z8_filmsim_crc32_ieee(raw, sizeof(raw)));
    puts("PASS config: defaults/ranges/CRC32 roundtrip/corruption rejection");
}

static void test_maps(void)
{
    static uint8_t a[Z8_ZF_GRAIN_FILE_BYTES] __attribute__((aligned(16)));
    static uint8_t b[Z8_ZF_GRAIN_FILE_BYTES] __attribute__((aligned(16)));
    z8_zf_grain_maps ma, mb;
    assert(z8_zf_grain_synth_default_bin(a, sizeof(a), &ma) == Z8_ZF_GRAIN_OK);
    assert(z8_zf_grain_synth_default_bin(b, sizeof(b), &mb) == Z8_ZF_GRAIN_OK);
    assert(memcmp(a, b, sizeof(a)) == 0);
    assert(memcmp(a, "ZFG1", 4) == 0);
    assert(ma.map0 != NULL && ma.map1 == ma.map0 + 83u * 83u);
    assert(z8_zf_grain_validate_bin(a, sizeof(a), &mb) == Z8_ZF_GRAIN_OK);
    assert(mb.map0 != NULL && mb.map1 != NULL);
    a[40] ^= 0xffu;
    assert(z8_zf_grain_validate_bin(a, sizeof(a), &mb) != Z8_ZF_GRAIN_OK);
    puts("PASS maps: deterministic 27,588 B ZFG1 synthesis + validation");
}

static void fill_frame(uint8_t *y, uint8_t *c, uint32_t w, uint32_t h,
                       uint32_t ys, uint32_t cs)
{
    uint32_t x, row;
    for (row = 0u; row < h; ++row) {
        for (x = 0u; x < w; ++x) {
            uint32_t v = (x * 3u + row * 5u + ((x ^ row) & 15u)) & 255u;
            if (x > w / 3u && x < w / 2u && row > h / 4u && row < h / 2u) v = 250u;
            y[(size_t)row * ys + x] = (uint8_t)v;
        }
        for (x = 0u; x < w; ++x) {
            uint32_t v = 128u + ((x + row * 2u) & 31u) - 16u;
            c[(size_t)row * cs + x] = (uint8_t)v;
        }
    }
}

static int frames_equal(const uint8_t *a, const uint8_t *b, size_t n)
{
    return memcmp(a, b, n) == 0;
}

static void test_pipeline(void)
{
    const uint32_t w = 512u, h = 256u, ys = 576u, cs = 576u;
    const size_t ybytes = (size_t)ys * h, cbytes = (size_t)cs * h;
    uint8_t *y0 = malloc(ybytes), *c0 = malloc(cbytes);
    uint8_t *y = malloc(ybytes), *c = malloc(cbytes);
    uint8_t *yref = malloc(ybytes), *cref = malloc(cbytes);
    void *wsraw = malloc(Z8_FILMSIM_WORKSPACE_BYTES + 32u);
    void *ws = (void *)(((uintptr_t)wsraw + 15u) & ~(uintptr_t)15u);
    static uint8_t grain_raw[Z8_ZF_GRAIN_FILE_BYTES] __attribute__((aligned(16)));
    z8_zf_grain_maps maps, badmaps;
    FilmHdfSettings s;
    uint32_t stages = 0u;
    size_t changed_y = 0u, changed_c = 0u, i;
    int rc;
    clock_t t0, t1;

    assert(y0 && c0 && y && c && yref && cref && wsraw);
    fill_frame(y0, c0, w, h, ys, cs);
    assert(z8_zf_grain_synth_default_bin(grain_raw, sizeof(grain_raw), &maps) == Z8_ZF_GRAIN_OK);
    badmaps.map0 = NULL; badmaps.map1 = NULL;

    /* 0) dormant / disabled: strict untouched bypass. */
    memcpy(y, y0, ybytes); memcpy(c, c0, cbytes);
    filmhdf_default_settings(&s);
    rc = filmhdf_apply_nv16(y, c, w, h, ys, cs, ybytes, cbytes, &s, 1u, &maps, ws, Z8_FILMSIM_WORKSPACE_BYTES, &stages);
    assert(rc == Z8_FS_BYPASS && stages == 0u);
    assert(frames_equal(y, y0, ybytes) && frames_equal(c, c0, cbytes));
    s.enabled = 1u;
    rc = filmhdf_apply_nv16(y, c, w, h, ys, cs, ybytes, cbytes, &s, 1u, &maps, ws, Z8_FILMSIM_WORKSPACE_BYTES, &stages);
    assert(rc == Z8_FS_BYPASS && frames_equal(y, y0, ybytes));

    /* 1) Grain only: Y changes, CbCr stays byte-exact; deterministic by shot id. */
    s.enabled = 1u; s.hdf_level = 0u; s.grain_intensity = 3u; s.grain_size = 2u; s.grain_blur = 1u;
    memcpy(y, y0, ybytes); memcpy(c, c0, cbytes);
    rc = filmhdf_apply_nv16(y, c, w, h, ys, cs, ybytes, cbytes, &s, 111u, &maps, ws, Z8_FILMSIM_WORKSPACE_BYTES, &stages);
    assert(rc == Z8_FS_OK && (stages & Z8_FS_STAGE_GRAIN) && !(stages & Z8_FS_STAGE_HDF));
    assert(frames_equal(c, c0, cbytes));
    for (i = 0u; i < ybytes; ++i) if (y[i] != y0[i]) ++changed_y;
    assert(changed_y > 0u);
    memcpy(yref, y, ybytes);
    memcpy(y, y0, ybytes);
    rc = filmhdf_apply_nv16(y, c, w, h, ys, cs, ybytes, cbytes, &s, 111u, &maps, ws, Z8_FILMSIM_WORKSPACE_BYTES, &stages);
    assert(rc == Z8_FS_OK && frames_equal(y, yref, ybytes));
    memcpy(y, y0, ybytes);
    rc = filmhdf_apply_nv16(y, c, w, h, ys, cs, ybytes, cbytes, &s, 112u, &maps, ws, Z8_FILMSIM_WORKSPACE_BYTES, &stages);
    assert(rc == Z8_FS_OK && !frames_equal(y, yref, ybytes));

    /* 2) HDF only: both Y and CbCr change; 3 styles all succeed and differ. */
    s.grain_intensity = 0u; s.hdf_level = 2u; s.hdf_style = 0u;
    memcpy(y, y0, ybytes); memcpy(c, c0, cbytes);
    t0 = clock();
    rc = filmhdf_apply_nv16(y, c, w, h, ys, cs, ybytes, cbytes, &s, 222u, &maps, ws, Z8_FILMSIM_WORKSPACE_BYTES, &stages);
    t1 = clock();
    assert(rc == Z8_FS_OK && (stages & Z8_FS_STAGE_HDF) && !(stages & Z8_FS_STAGE_GRAIN));
    changed_y = changed_c = 0u;
    for (i = 0u; i < ybytes; ++i) if (y[i] != y0[i]) ++changed_y;
    for (i = 0u; i < cbytes; ++i) if (c[i] != c0[i]) ++changed_c;
    assert(changed_y > 0u && changed_c > 0u);
    memcpy(yref, y, ybytes); memcpy(cref, c, cbytes);
    for (uint32_t style = 1u; style <= 2u; ++style) {
        s.hdf_style = (uint8_t)style;
        memcpy(y, y0, ybytes); memcpy(c, c0, cbytes);
        rc = filmhdf_apply_nv16(y, c, w, h, ys, cs, ybytes, cbytes, &s, 222u, &maps, ws, Z8_FILMSIM_WORKSPACE_BYTES, &stages);
        assert(rc == Z8_FS_OK && (stages & Z8_FS_STAGE_HDF));
        assert(!frames_equal(y, yref, ybytes) || !frames_equal(c, cref, cbytes));
    }
    printf("PASS HDF: 512x256 Strong Standard changed Y=%zu C=%zu bytes, %.3f s host\n",
           changed_y, changed_c, (double)(t1 - t0) / (double)CLOCKS_PER_SEC);

    /* 3) Both stages. */
    s.hdf_level = 1u; s.hdf_style = 1u; s.grain_intensity = 6u; s.grain_size = 3u; s.grain_blur = 0u;
    memcpy(y, y0, ybytes); memcpy(c, c0, cbytes);
    rc = filmhdf_apply_nv16(y, c, w, h, ys, cs, ybytes, cbytes, &s, 333u, &maps, ws, Z8_FILMSIM_WORKSPACE_BYTES, &stages);
    assert(rc == Z8_FS_OK && (stages & Z8_FS_STAGE_HDF) && (stages & Z8_FS_STAGE_GRAIN));
    puts("PASS pipeline: HDF+Zf Grain stages applied on NV16");

    /* 4) Error paths leave image untouched. */
    s.hdf_level = 0u; s.grain_intensity = 3u; s.grain_size = 2u; s.grain_blur = 1u;
    memcpy(y, y0, ybytes); memcpy(c, c0, cbytes);
    rc = filmhdf_apply_nv16(y, c, w, h, ys, cs, ybytes, cbytes, &s, 1u, &badmaps, ws, Z8_FILMSIM_WORKSPACE_BYTES, &stages);
    assert(rc == Z8_FS_E_ASSET && frames_equal(y, y0, ybytes) && frames_equal(c, c0, cbytes));
    rc = filmhdf_apply_nv16(y, c, w, h, ys, cs, ybytes, cbytes, &s, 1u, &maps, ws, 1024u, &stages);
    assert(rc == Z8_FS_E_WORKSPACE && frames_equal(y, y0, ybytes) && frames_equal(c, c0, cbytes));
    rc = filmhdf_apply_nv16(y, c, w - 1u, h, ys, cs, ybytes, cbytes, &s, 1u, &maps, ws, Z8_FILMSIM_WORKSPACE_BYTES, &stages);
    assert(rc == Z8_FS_E_FORMAT && frames_equal(y, y0, ybytes) && frames_equal(c, c0, cbytes));
    puts("PASS error paths: missing maps / small workspace / bad width leave frame untouched");

    free(y0); free(c0); free(y); free(c); free(yref); free(cref); free(wsraw);
}

static void test_resample(void)
{
    uint8_t sy[32], sc[32], dy[16], dc[16];
    uint32_t r, c, x;
    for (r = 0u; r < 4u; ++r) {
        for (c = 0u; c < 8u; ++c) sy[r * 8u + c] = (uint8_t)(r * 10u + c);
        for (c = 0u; c < 4u; ++c) {
            sc[r * 8u + c * 2u] = (uint8_t)(10u + r * 20u + c * 2u);
            sc[r * 8u + c * 2u + 1u] = (uint8_t)(100u + r * 20u + c * 2u);
        }
    }
    memset(dy, 0xAA, sizeof(dy)); memset(dc, 0xAA, sizeof(dc));
    assert(filmhdf_resample_nv16(dy, dc, 4u, 4u, 1u, 4u, 2u, 4u, 4u, sizeof(dy), sizeof(dc),
                                 sy, sc, 8u, 4u, 8u, 8u, sizeof(sy), sizeof(sc)) == 0);
    /* Letterbox rows 0 and 3: Y=0, C=128 neutral. */
    for (x = 0u; x < 4u; ++x) {
        assert(dy[x] == 0u && dc[x] == 128u);
        assert(dy[12u + x] == 0u && dc[12u + x] == 128u);
    }
    /* Content rows 1-2: 2x2 source area average with rounding. */
    assert(dy[4] == 6u && dy[5] == 8u && dy[6] == 10u && dy[7] == 12u);
    assert(dy[8] == 26u && dy[9] == 28u && dy[10] == 30u && dy[11] == 32u);
    assert(dc[4] == 21u && dc[5] == 111u && dc[6] == 25u && dc[7] == 115u);
    assert(dc[8] == 61u && dc[9] == 151u && dc[10] == 65u && dc[11] == 155u);
    /* Out-of-range content window rejected. */
    assert(filmhdf_resample_nv16(dy, dc, 4u, 4u, 3u, 4u, 2u, 4u, 4u, sizeof(dy), sizeof(dc),
                                 sy, sc, 8u, 4u, 8u, 8u, sizeof(sy), sizeof(sc)) != 0);
    puts("PASS resample: NV16 area average + 160x106/letterbox neutral fill");
}

int main(void)
{
    test_config();
    test_maps();
    test_pipeline();
    test_resample();
    puts("ALL HOST TESTS PASSED");
    return 0;
}

