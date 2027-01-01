/* SPDX-License-Identifier: GPL-3.0-only
 * faceprio_core_link.c - link anchor for the ported z8-extended face-priority
 * core (Re-ID runtimes, P0 FSM, gallery/vault/migration).
 *
 * The v1 Fenestra module only executes the config/status path: no verified Zf
 * C3.01 firmware slot exists yet for the subject-selection bridge. This anchor
 * keeps the ported core linked in the .wlm so the bridge layer and offline
 * tooling can call it directly (and so the shipped package really contains the
 * ported feature code rather than a GC'd stub).
 */
#include <stddef.h>
#include <stdint.h>

#include "faceprio_core.h"
#include "p0_reid_body_fsm.h"
#include "z8_reid_types.h"
#include "z8_facenp_runtime.h"
#include "z8_a1a_reid.h"
#include "z8_land5_int8.h"
#include "z8_bodynp_runtime.h"
#include "z8_facenp_v3_stem_neon.h"
#include "p0_vault_auto_migrate.h"

/* Defined by reid_engine/z8_reid_engine.c (prototypes live only in upstream
 * integration/z8_faceprio_worker.c; address-only declarations suffice here). */
extern void z8_reid_match_gallery(void);
extern void z8_reid_worker_step(void);

static volatile uintptr_t g_anchor_sink;

void faceprio_core_link_anchor(void)
{
    volatile uintptr_t links[] = {
        (uintptr_t)&p0_reid_cfg_default,
        (uintptr_t)&p0_reid_body_fsm_init,
        (uintptr_t)&p0_reid_body_fsm_reset,
        (uintptr_t)&p0_reid_body_fsm_step,
        (uintptr_t)&p0_body_cfg_compact89k_prod,
        (uintptr_t)&z8_reid_match_gallery,
        (uintptr_t)&z8_reid_worker_step,
        (uintptr_t)&z8_nv12_crop_face_64x64_rgb0,
        (uintptr_t)&z8_land5_align_face_64x64_rgb0,
        (uintptr_t)&z8_nv12_sim_align_96x64_rgb,
        (uintptr_t)&z8_facenp_validate_header_fast,
        (uintptr_t)&z8_facenp_validate_container,
        (uintptr_t)&z8_facenp_run_stem,
        (uintptr_t)&z8_facenp_run_stem_neon,
        (uintptr_t)&z8_facenp_run_bridge,
        (uintptr_t)&z8_facenp_run_head,
        (uintptr_t)&z8_facenp_run_head_v2,
        (uintptr_t)&z8_facenp_infer_e2e,
        (uintptr_t)&z8_facenp_infer_e2e_v2,
        (uintptr_t)&z8_facenp_v3_stem_neon,
        (uintptr_t)&z8_a1a_validate_model,
        (uintptr_t)&z8_a1a_infer_scalar,
        (uintptr_t)&z8_a1a_infer_neon,
        (uintptr_t)&z8_a1a_align_and_infer_nv12,
        (uintptr_t)&z8_land5_validate_model,
        (uintptr_t)&z8_land5_infer_scalar,
        (uintptr_t)&z8_land5_infer_neon,
        (uintptr_t)&z8_bodynp_validate_and_bind,
        (uintptr_t)&z8_bodynp_infer_scalar,
        (uintptr_t)&z8_bodynp_infer_neon,
        (uintptr_t)&z8_bodynp_tpl_update_ema,
        (uintptr_t)&z8_bodynp_cosine_q7_to_q15_scalar,
        (uintptr_t)&z8_face_gallery_v2_init,
        (uintptr_t)&z8_face_gallery_v2_seal_crc,
        (uintptr_t)&z8_face_gallery_v2_verify_crc,
        (uintptr_t)&z8_face_gallery_v2_add_template,
        (uintptr_t)&z8_face_gallery_v2_match_scalar,
        (uintptr_t)&z8_face_gallery_v2_match_backend,
        (uintptr_t)&z8_face_coord_init,
        (uintptr_t)&z8_face_geom_resolve_group,
        (uintptr_t)&z8_face_geom_collect_all,
        (uintptr_t)&z8_face_vault_init,
        (uintptr_t)&z8_face_vault_seal_crc,
        (uintptr_t)&z8_face_vault_verify_crc,
        (uintptr_t)&z8_face_vault_record_sample,
        (uintptr_t)&z8_face_vault_eval_grade,
        (uintptr_t)&z8_face_vault_apply_op,
        (uintptr_t)&z8_face_vault_encode_bmp24,
        (uintptr_t)&z8_face_vault_pack_rgb565_from_nv12,
        (uintptr_t)&p0_vault156_init,
        (uintptr_t)&p0_vault156_record_sample,
        (uintptr_t)&p0_vault_auto_migrate_needed,
        (uintptr_t)&p0_vault_auto_migrate_run
    };
    uintptr_t sum = 0u;
    size_t i;
    for (i = 0u; i < sizeof(links) / sizeof(links[0]); ++i) {
        sum |= links[i];
    }
    g_anchor_sink = sum;
}
