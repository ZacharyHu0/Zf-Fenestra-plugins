#define _POSIX_C_SOURCE 199309L
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "filmhdf_core.h"

static double now_s(void) {
#ifdef _WIN32
    return (double)clock() / (double)CLOCKS_PER_SEC;
#else
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
#endif
}
int main(void) {
    const uint32_t w = 2048u, h = 1024u, ys = 2048u, cs = 2048u;
    size_t yb = (size_t)ys * h, cb = (size_t)cs * h;
    uint8_t *y = malloc(yb), *c = malloc(cb);
    void *wsraw = malloc(Z8_FILMSIM_WORKSPACE_BYTES + 32u);
    void *ws = (void *)(((uintptr_t)wsraw + 15u) & ~(uintptr_t)15u);
    uint8_t *gbuf = malloc(Z8_ZF_GRAIN_FILE_BYTES + 16u);
    void *graw = (void *)(((uintptr_t)gbuf + 15u) & ~(uintptr_t)15u);
    z8_zf_grain_maps maps; FilmHdfSettings s; uint32_t stages;
    double t0, t1;
    if (!y || !c || !wsraw || !gbuf) return 1;
    for (size_t i = 0; i < yb; ++i) y[i] = (uint8_t)((i * 37u + (i >> 7)) & 255u);
    memset(c, 128, cb);
    if (z8_zf_grain_synth_default_bin(graw, Z8_ZF_GRAIN_FILE_BYTES, &maps) != Z8_ZF_GRAIN_OK) return 2;
    filmhdf_default_settings(&s); s.enabled = 1u; s.hdf_level = 2u; s.hdf_style = 0u;
    t0 = now_s();
    int rc = filmhdf_apply_nv16(y, c, w, h, ys, cs, yb, cb, &s, 1u, &maps, ws, Z8_FILMSIM_WORKSPACE_BYTES, &stages);
    t1 = now_s(); printf("HDF Strong 2048x1024 rc=%d %.3f s -> %.2f ns/px\n", rc, t1-t0, (t1-t0)*1e9/(double)w/h);
    s.hdf_level = 0u; s.grain_intensity = 6u; s.grain_size = 3u; s.grain_blur = 1u;
    t0 = now_s();
    rc = filmhdf_apply_nv16(y, c, w, h, ys, cs, yb, cb, &s, 2u, &maps, ws, Z8_FILMSIM_GRAIN_WS_MIN, &stages);
    t1 = now_s(); printf("Grain 6 Large Sharp 2048x1024 rc=%d %.3f s -> %.2f ns/px\n", rc, t1-t0, (t1-t0)*1e9/(double)w/h);
    return 0;
}
