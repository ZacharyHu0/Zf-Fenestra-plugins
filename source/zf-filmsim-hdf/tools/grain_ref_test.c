/* SPDX-License-Identifier: GPL-3.0-only
 * Cross-check the copied Zf grain kernel (z8_zf_grain.c) against the upstream
 * independent CEVA-XM6 reference kernel (zf_grain_xm6_ref.c) bit-exactly.
 */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "z8_zf_grain.h"
#include "zf_grain_xm6_ref.h"

int main(void)
{
    enum { W = 128, H = 128 };
    uint8_t grain_raw[Z8_ZF_GRAIN_FILE_BYTES] __attribute__((aligned(16)));
    uint8_t src_y[W * H], arm_y[W * H], ref_y[W * H];
    uint8_t *ws = malloc(Z8_ZF_GRAIN_WORKSPACE_BYTES);
    uint8_t *idm = malloc(XM6_ZF_IDM_WORKSPACE_BYTES);
    z8_zf_grain_maps maps;
    int rc;

    assert(ws && idm);
    assert(z8_zf_grain_synth_default_bin(grain_raw, sizeof(grain_raw), &maps) == Z8_ZF_GRAIN_OK);
    for (int i = 0; i < W * H; ++i) src_y[i] = (uint8_t)((i * 37 + (i >> 5) * 11) & 255);

    for (uint32_t blur = 0u; blur <= 1u; ++blur) {
        const uint32_t intensities[2] = {3u, 6u};
        for (uint32_t k = 0u; k < 2u; ++k) {
            uint32_t inten = intensities[k];
            z8_zf_grain_preset pr = { (uint8_t)inten, 2u, (uint8_t)blur, 0u };
            z8_zf_grain_dsp_params dsp;
            z8_zf_grain_plane_job pj;
            TFilmGrainInputParam fin;
            TFilmGrainOutputParam fout;

            assert(z8_zf_grain_resolve_preset(&pr, &dsp) == Z8_ZF_GRAIN_OK);
            memset(&pj, 0, sizeof(pj));
            pj.abi = Z8_ZF_GRAIN_ABI;
            pj.maps = &maps;
            pj.params = dsp;
            pj.src_y = src_y; pj.src_y_bytes = sizeof(src_y); pj.src_y_stride = W;
            pj.dst_y = arm_y; pj.dst_y_bytes = sizeof(arm_y); pj.dst_y_stride = W;
            pj.width = W; pj.height = H;
            pj.prng_seed = 0x5A380001u;
            rc = z8_zf_grain_process_plane(&pj, ws, Z8_ZF_GRAIN_WORKSPACE_BYTES);
            assert(rc == Z8_ZF_GRAIN_OK);

            memset(&fin, 0, sizeof(fin));
            memset(&fout, 0, sizeof(fout));
            fin.src.plane_addr[0] = (uint64_t)(uintptr_t)src_y;
            fin.src.width = W; fin.src.height = H;
            fin.src.stride[0] = W;
            fin.src.format = XM6_ZF_FMT_Y_ONLY;
            fout = fin.src;
            fout.plane_addr[0] = (uint64_t)(uintptr_t)ref_y;
            zf_grain_xm6_fill_preset(&fin, (uint8_t)inten, 2u, 0u, (uint8_t)blur,
                                     0x5A380001u,
                                     (uint64_t)(uintptr_t)maps.map0,
                                     (uint64_t)(uintptr_t)maps.map1);
            assert(zf_grain_xm6_run(&fin, &fout, idm, XM6_ZF_IDM_WORKSPACE_BYTES, NULL) == 0);
            assert(memcmp(arm_y, ref_y, sizeof(arm_y)) == 0);
            printf("PASS grain 0-diff: intensity=%u size=2 blur=%s (%u/4 cases)\n",
                   inten, blur ? "Sharp" : "ZfExact", blur * 2u + k + 1u);
        }
    }
    free(ws); free(idm);
    puts("ALL GRAIN REFERENCE CHECKS PASSED");
    return 0;
}
