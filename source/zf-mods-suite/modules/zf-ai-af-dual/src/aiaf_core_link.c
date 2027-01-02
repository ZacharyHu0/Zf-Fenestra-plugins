/* SPDX-License-Identifier: GPL-3.0-only
 * aiaf_core_link.c - link anchor for the retained z8-extended modules/ai-af
 * portable core (SubjectPolicy v2, Hook B1/L4 AF-ROI, CVT1 thresholds,
 * face geometry/gallery, and the IPU one-shot snapshot probe).
 *
 * v12 removes the Wave 2 AI Eye producer/endpoint and Core 2 HD Sub-NPU
 * feature stack (Core 2 HD, M1/Auto HD, HD crop + NEON, FaceNP Core 2 runtime
 * + NEON, AI model hot-loader, Route B loader, all-in-one probe). The
 * vendored upstream files remain untouched for provenance, but their wrappers
 * are no longer compiled.
 */
#include <stddef.h>
#include <stdint.h>

/* SubjectPolicy v2 (z8_subject_policy_v2.c) */
extern void z8_subject_policy_init_defaults(void);
extern void z8_subject_policy_on_commit(void);
extern void z8_subject_policy_cat_to_family(void);
extern void z8_subject_policy_check_invariants(void);
/* Hook B1 AF-ROI / 37x25 depth shrink / L4 sync (z8_hook_b1_af_roi.c) */
extern void z8_af_b1_init_defaults(void);
extern void z8_af_b1_analyze_depth_box(void);
extern void z8_af_b1_read_user_af_center_q12(void);
extern void z8_hook_b1_on_af_packet(void);
extern void z8_l4_post_copy_sync(void);
/* CVT1 thresholds (z8_cv_thresh.c) */
extern void z8_cv_thresh_ensure_init(void);
extern void z8_cv_thresh_eval_s1(void);
extern void z8_cv_thresh_eval_s2(void);
extern void z8_cv_thresh_state(void);
extern void z8_cv_thresh_ptp_handle(void);
/* Face geometry / gallery (z8_face_geom_v2.c) */
extern void z8_face_geom_collect_all(void);
extern void z8_face_geom_resolve_group(void);
extern void z8_face_gallery_v2_init(void);
extern void z8_face_gallery_v2_match_backend(void);
extern void z8_face_gallery_v2_verify_crc(void);
extern void z8_face_gallery_v2_seal_crc(void);
/* IPU one-shot snapshot probe (z8_ipu_oneshot_snap.c) */
extern void z8_ipu_oneshot_arm(void);
extern void z8_ipu_oneshot_disarm(void);
extern void z8_ipu_oneshot_on_complete(void);
extern void z8_ipu_oneshot_verify_buffer(void);
/* CRC helper owned by aiaf_compat.c after removing the AI hot-loader unit. */
extern void z8_ai_crc32_buf(void);

static volatile uintptr_t g_anchor_sink;

void aiaf_core_link_anchor(void)
{
    volatile uintptr_t links[] = {
        (uintptr_t)&z8_subject_policy_init_defaults,
        (uintptr_t)&z8_subject_policy_on_commit,
        (uintptr_t)&z8_subject_policy_cat_to_family,
        (uintptr_t)&z8_subject_policy_check_invariants,
        (uintptr_t)&z8_af_b1_init_defaults,
        (uintptr_t)&z8_af_b1_analyze_depth_box,
        (uintptr_t)&z8_af_b1_read_user_af_center_q12,
        (uintptr_t)&z8_hook_b1_on_af_packet,
        (uintptr_t)&z8_l4_post_copy_sync,
        (uintptr_t)&z8_cv_thresh_ensure_init,
        (uintptr_t)&z8_cv_thresh_eval_s1,
        (uintptr_t)&z8_cv_thresh_eval_s2,
        (uintptr_t)&z8_cv_thresh_state,
        (uintptr_t)&z8_cv_thresh_ptp_handle,
        (uintptr_t)&z8_face_geom_collect_all,
        (uintptr_t)&z8_face_geom_resolve_group,
        (uintptr_t)&z8_face_gallery_v2_init,
        (uintptr_t)&z8_face_gallery_v2_match_backend,
        (uintptr_t)&z8_face_gallery_v2_verify_crc,
        (uintptr_t)&z8_face_gallery_v2_seal_crc,
        (uintptr_t)&z8_ipu_oneshot_arm,
        (uintptr_t)&z8_ipu_oneshot_disarm,
        (uintptr_t)&z8_ipu_oneshot_on_complete,
        (uintptr_t)&z8_ipu_oneshot_verify_buffer,
        (uintptr_t)&z8_ai_crc32_buf,
    };
    uintptr_t acc = 0u;
    for (size_t i = 0u; i < sizeof(links) / sizeof(links[0]); ++i) {
        acc ^= links[i];
    }
    g_anchor_sink = acc;
}
