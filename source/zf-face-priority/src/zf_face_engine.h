/* SPDX-License-Identifier: GPL-3.0-only
 * zf_face_engine.h - Z8L5 + Z8FA(A1A) 64-D face Re-ID worker and one-shot
 * enrollment capture for the Zf native plugin (host-tested, pure).
 *
 * Model inputs are the card files described by QHXWL/zf-mods
 * docs/features/face-priority.md:
 *   A:\NIKON\FACEID\L5NET.BIN   = Z8L5 v1 (29,984 B) LAND5MDL[_V2].BIN
 *   A:\NIKON\FACEID\ARCINT8.BIN  = Z8FA v2 (106,592 B) FACEMDL_A1A[_V2].BIN
 * Both produce a 64-D Q7 embedding (the "128" in MBConv-128 is the backbone
 * width, not the output dimension).
 */
#ifndef ZF_FACE_ENGINE_H
#define ZF_FACE_ENGINE_H

#include <stddef.h>
#include <stdint.h>

#include "z8_a1a_reid.h"
#include "z8_face_geom_v2.h"
#include "z8_faceprio_abi.h"
#include "z8_land5_int8.h"
#include "z8_reid_types.h"
#include "z8_subject_select_abi.h"
#include "zf_face_gallery.h"

#ifdef __cplusplus
extern "C" {
#endif

#define ZF_FACE_ENROLL_MIN_PX 24

/* zf_face_enroll_capture() result codes. */
enum {
    ZF_FACE_CAP_OK = 0,
    ZF_FACE_CAP_BAD_ARG = -1,
    ZF_FACE_CAP_NO_FACE = -2,
    ZF_FACE_CAP_TOO_SMALL = -3,
    ZF_FACE_CAP_INFER = -4,
    ZF_FACE_CAP_BAD_LM = -5,
    ZF_FACE_CAP_BAD_EMBED = -6
};

typedef struct zf_face_cand {
    int32_t  group_id;
    uint32_t cat;           /* Z8_CAT_FACE_IND or Z8_CAT_HEAD_IND */
    int32_t  x0;
    int32_t  y0;
    int32_t  x1;
    int32_t  y1;
    int32_t  w;
    int32_t  h;
} zf_face_cand_t;

/* Per-tick worker diagnostics (v2.14, optional out param). Counts cover one
 * zf_face_worker_step_stats() invocation:
 *   attempts  = active groups with a usable Face/Head bbox that were attempted
 *   align_ok  = strict LAND5 Umeyama alignment succeeded and A1A ran
 *   fallback  = strict alignment failed; box-crop fallback used and A1A ran
 *   fail      = crop / L5 / fallback-crop / A1A failure (face skipped)
 *   best_sim_q15 = max gallery similarity seen this tick (-32768 if none) */
typedef struct zf_face_worker_stats {
    uint32_t attempts;
    uint32_t align_ok;
    uint32_t fallback;
    uint32_t fail;
    int32_t  best_sim_q15;
} zf_face_worker_stats_t;

/* Pick the largest active FaceInd part (category 0) across all active groups;
 * only when no active Face exists, fall back to the largest active HeadInd
 * (category 2). Body boxes are never considered. Returns 1 and fills out when
 * a candidate is found, 0 otherwise. */
int zf_face_pick_largest(const z8_subject_db_t *db, const z8_nv12_frame_t *frame,
                         int32_t cv_frame_w, int32_t cv_frame_h, zf_face_cand_t *out);

/* Reject degenerate/misaligned LAND5 landmarks before enrolling a template:
 * all 10 frame-Q8 coordinates must lie inside the frame and the two eye
 * centres must be separated. */
int zf_face_landmarks_sane(const int32_t lm_q8[10], int32_t frame_w, int32_t frame_h,
                           int32_t box_w, int32_t box_h);

/* One Re-ID worker cycle on the A1A+L5 stack. Walks all active SubjectDb
 * groups (FaceInd preferred, HeadInd fallback), aligns/crops with LAND5,
 * extracts a 64-D A1A embedding, matches against gallery slots 0..7, and
 * publishes the seqlock result into st->reid_out (matched_gid = -1 on miss).
 * Returns 1 when a registered VIP matched, 0 otherwise, <0 on bad input. */
int zf_face_worker_step(volatile z8_faceprio_state_t *st,
                        const z8_subject_db_t *db,
                        const z8_a1a_model_t *a1a,
                        const z8_land5_model_t *land5,
                        const Z8FaceGalleryV2 *gallery,
                        const z8_nv12_frame_t *frame,
                        int32_t cv_frame_w, int32_t cv_frame_h,
                        int8_t *workspace, size_t workspace_bytes,
                        int32_t use_neon, uint32_t elapsed_us);

int zf_face_worker_step_stats(volatile z8_faceprio_state_t *st,
                              const z8_subject_db_t *db,
                              const z8_a1a_model_t *a1a,
                              const z8_land5_model_t *land5,
                              const Z8FaceGalleryV2 *gallery,
                              const z8_nv12_frame_t *frame,
                              int32_t cv_frame_w, int32_t cv_frame_h,
                              int8_t *workspace, size_t workspace_bytes,
                              int32_t use_neon, uint32_t elapsed_us,
                              zf_face_worker_stats_t *stats);

/* Capture one enrollment embedding from the current SubjectDb/frame. Uses the
 * largest active Face (fallback Head) with min side ZF_FACE_ENROLL_MIN_PX,
 * requires sane LAND5 landmarks (no silent box-crop fallback), and returns a
 * non-zero 64-D Q7 embedding. On success returns ZF_FACE_CAP_OK and fills
 * out_embed / optional out_w, out_h, out_gid. */
int zf_face_enroll_capture(const z8_subject_db_t *db, const z8_nv12_frame_t *frame,
                           int32_t cv_frame_w, int32_t cv_frame_h,
                           const z8_a1a_model_t *a1a, const z8_land5_model_t *land5,
                           int8_t *workspace, size_t workspace_bytes,
                           int32_t use_neon, int8_t out_embed[64],
                           int32_t *out_w, int32_t *out_h, int32_t *out_gid);

/* Same as zf_face_enroll_capture(), and also returns the exact candidate box
 * that was cropped for out_embed (out_cand may be NULL). Lets callers build a
 * thumbnail from the same frame + box without re-picking. */
int zf_face_enroll_capture_ex(const z8_subject_db_t *db, const z8_nv12_frame_t *frame,
                              int32_t cv_frame_w, int32_t cv_frame_h,
                              const z8_a1a_model_t *a1a, const z8_land5_model_t *land5,
                              int8_t *workspace, size_t workspace_bytes,
                              int32_t use_neon, int8_t out_embed[64],
                              int32_t *out_w, int32_t *out_h, int32_t *out_gid,
                              zf_face_cand_t *out_cand);

#ifdef __cplusplus
}
#endif

#endif /* ZF_FACE_ENGINE_H */
