/* SPDX-License-Identifier: GPL-3.0-only
 * zf_face_engine.c - A1A+L5 Re-ID worker & enrollment capture (see header).
 */
#include "zf_face_engine.h"

static int fe_embed_nonzero(const int8_t embed[64])
{
    int32_t i;
    for (i = 0; i < 64; ++i) {
        if (embed[i] != 0) {
            return 1;
        }
    }
    return 0;
}

static int fe_models_header_ok(const z8_a1a_model_t *a1a, const z8_land5_model_t *land5)
{
    if (!a1a || !land5) {
        return 0;
    }
    if (a1a->magic != Z8_A1A_MODEL_MAGIC || a1a->version != Z8_A1A_MODEL_VERSION ||
        a1a->total_bytes != (uint32_t)sizeof(z8_a1a_model_t)) {
        return 0;
    }
    if (land5->magic != Z8_LAND5_MAGIC || land5->version != Z8_LAND5_VERSION ||
        land5->total_bytes != (uint32_t)sizeof(z8_land5_model_t)) {
        return 0;
    }
    return 1;
}

static int fe_gallery_header_ok(const Z8FaceGalleryV2 *gal)
{
    if (!gal) {
        return 0;
    }
    return gal->magic == Z8_FACE_GALLERY_V2_MAGIC &&
           gal->version == Z8_FACE_GALLERY_V2_VERSION &&
           gal->embed_dim == 64u &&
           gal->max_templates == Z8_FACE_V2_MAX_TEMPLATES &&
           gal->person_count <= Z8_FACE_V2_MAX_PERSONS;
}

static int fe_part_active(const z8_subject_part_t *p)
{
    return p->state == Z8_SUBJ_STATE_ACTIVE && p->expired_flag == 0u;
}

/* Pick the largest active part of one category across all active groups. */
static int fe_pick_cat(const z8_subject_db_t *db, const z8_nv12_frame_t *frame,
                       int32_t cv_w, int32_t cv_h, uint32_t cat, zf_face_cand_t *out)
{
    int64_t best_area = -1;
    int found = 0;
    uint32_t g;

    for (g = 0u; g < Z8_MAX_GROUPS; ++g) {
        const z8_subject_group_t *grp = &db->groups[g];
        int8_t slot;
        const z8_subject_part_t *part;
        zf_face_cand_t c;
        int64_t area;

        if (grp->state != Z8_SUBJ_STATE_ACTIVE || grp->all_parts_expired != 0u) {
            continue;
        }
        if (cat >= (uint32_t)Z8_NUM_CATEGORIES) {
            continue;
        }
        slot = grp->part_slot[cat];
        if (slot < 0 || slot >= (int8_t)Z8_MAX_PARTS_PER_CAT) {
            continue;
        }
        part = &db->banks[cat].parts[(uint32_t)slot];
        if (!fe_part_active(part)) {
            continue;
        }
        c.cat = cat;
        c.group_id = grp->group_id;
        z8_part_to_lv_bbox(part, cv_w, cv_h, (int32_t)frame->width, (int32_t)frame->height,
                           &c.x0, &c.y0, &c.x1, &c.y1);
        c.w = c.x1 - c.x0;
        c.h = c.y1 - c.y0;
        if (c.w <= 0 || c.h <= 0) {
            continue;
        }
        area = (int64_t)c.w * (int64_t)c.h;
        if (!found || area > best_area) {
            *out = c;
            best_area = area;
            found = 1;
        }
    }
    return found;
}

int zf_face_pick_largest(const z8_subject_db_t *db, const z8_nv12_frame_t *frame,
                         int32_t cv_frame_w, int32_t cv_frame_h, zf_face_cand_t *out)
{
    if (!db || !frame || !out || frame->width < 4u || frame->height < 4u ||
        cv_frame_w <= 0 || cv_frame_h <= 0) {
        return 0;
    }
    if (fe_pick_cat(db, frame, cv_frame_w, cv_frame_h, (uint32_t)Z8_CAT_FACE_IND, out)) {
        return 1;
    }
    return fe_pick_cat(db, frame, cv_frame_w, cv_frame_h, (uint32_t)Z8_CAT_HEAD_IND, out);
}

int zf_face_landmarks_sane(const int32_t lm_q8[10], int32_t frame_w, int32_t frame_h,
                           int32_t box_w, int32_t box_h)
{
    int32_t i;
    int32_t max_x;
    int32_t max_y;
    int32_t dx;
    int32_t dy;
    int32_t eye_sep;
    int32_t min_sep;

    if (!lm_q8 || frame_w <= 0 || frame_h <= 0 || box_w <= 0 || box_h <= 0) {
        return 0;
    }
    max_x = frame_w * 256;
    max_y = frame_h * 256;
    for (i = 0; i < 5; ++i) {
        int32_t x = lm_q8[i * 2];
        int32_t y = lm_q8[i * 2 + 1];
        if (x < 0 || x > max_x || y < 0 || y > max_y) {
            return 0;
        }
    }
    dx = lm_q8[2] - lm_q8[0];
    dy = lm_q8[3] - lm_q8[1];
    if (dx < 0) {
        dx = -dx;
    }
    if (dy < 0) {
        dy = -dy;
    }
    eye_sep = dx + dy;
    min_sep = ((box_w < box_h ? box_w : box_h) * 256) / 8;
    if (min_sep < 256) {
        min_sep = 256;
    }
    return eye_sep >= min_sep ? 1 : 0;
}

/* v2.14 counted copy of z8_a1a_align_and_infer_nv12(): same stages, same
 * 307 expand, same strict sim-align + box-crop fallback semantics; only adds
 * diagnostic counters so behaviour is bit-identical to the vendored helper. */
static int fe_align_and_infer_counted(const z8_land5_model_t *land5,
                                      const z8_a1a_model_t *a1a,
                                      const z8_nv12_frame_t *frame,
                                      int32_t box_x0, int32_t box_y0,
                                      int32_t box_x1, int32_t box_y1,
                                      int32_t use_neon, int8_t *workspace,
                                      size_t workspace_bytes, int8_t out_embed[64],
                                      int32_t out_lm_q8[10],
                                      zf_face_worker_stats_t *stats)
{
    int8_t *roi_buf = workspace;
    int8_t *crop_buf = workspace + Z8_LAND5_INPUT_BYTES;
    int8_t *scratch = crop_buf + 16384u;
    z8_land5_roi_t roi;
    int32_t lm_roi_q12[10];
    int32_t lm_frame_q8[10];
    int32_t i;
    int rc;
    int align_kind = 0; /* 1 = strict sim align, 2 = box-crop fallback */

    if (!land5 || !a1a || !frame || !workspace || !out_embed ||
        workspace_bytes < Z8_A1A_PIPELINE_WS_BYTES) {
        if (stats) {
            stats->fail++;
        }
        return -1;
    }
    rc = z8_nv12_crop_land5_roi_48x48_rgb0(frame, box_x0, box_y0, box_x1, box_y1,
                                            307, &roi, roi_buf);
    if (rc != 0) {
        if (stats) {
            stats->fail++;
        }
        return rc;
    }
    rc = use_neon
        ? z8_land5_infer_neon(land5, roi_buf, scratch, Z8_A1A_SCRATCH_BYTES, lm_roi_q12)
        : z8_land5_infer_scalar(land5, roi_buf, scratch, Z8_A1A_SCRATCH_BYTES, lm_roi_q12);
    if (rc != 0) {
        if (stats) {
            stats->fail++;
        }
        return rc;
    }
    z8_land5_roi_q12_to_frame_q8(&roi, lm_roi_q12, lm_frame_q8);
    if (out_lm_q8) {
        for (i = 0; i < 10; ++i) {
            out_lm_q8[i] = lm_frame_q8[i];
        }
    }
    rc = z8_nv12_sim_align_64x64_rgb0(frame, lm_frame_q8, crop_buf, NULL);
    if (rc != 0) {
        z8_face_crop_req_t fb;
        fb.x0 = box_x0;
        fb.y0 = box_y0;
        fb.x1 = box_x1;
        fb.y1 = box_y1;
        fb.has_eyes = 0;
        fb.leye_x = fb.leye_y = fb.reye_x = fb.reye_y = 0;
        rc = z8_nv12_crop_face_64x64_rgb0(frame, &fb, crop_buf);
        if (rc != 0) {
            if (stats) {
                stats->fail++;
            }
            return rc;
        }
        align_kind = 2;
    } else {
        align_kind = 1;
    }
    rc = use_neon
        ? z8_a1a_infer_neon(a1a, crop_buf, scratch, Z8_A1A_SCRATCH_BYTES, out_embed)
        : z8_a1a_infer_scalar(a1a, crop_buf, scratch, Z8_A1A_SCRATCH_BYTES, out_embed);
    if (rc != 0) {
        if (stats) {
            stats->fail++;
        }
        return rc;
    }
    if (stats) {
        if (align_kind == 2) {
            stats->fallback++;
        } else {
            stats->align_ok++;
        }
    }
    return 0;
}

int zf_face_worker_step_stats(volatile z8_faceprio_state_t *st,
                              const z8_subject_db_t *db,
                              const z8_a1a_model_t *a1a,
                              const z8_land5_model_t *land5,
                              const Z8FaceGalleryV2 *gallery,
                              const z8_nv12_frame_t *frame,
                              int32_t cv_frame_w, int32_t cv_frame_h,
                              int8_t *workspace, size_t workspace_bytes,
                              int32_t use_neon, uint32_t elapsed_us,
                              zf_face_worker_stats_t *stats)
{
    int32_t best_gid = -1;
    int32_t best_person = -1;
    uint8_t best_prio = 255u;
    int32_t best_sim = -32768;
    int32_t best_second = -32768;
    uint32_t crops_done = 0u;
    int32_t thresh;
    int32_t margin;
    uint32_t g;
    uint32_t seq;

    if (stats) {
        stats->attempts = 0u;
        stats->align_ok = 0u;
        stats->fallback = 0u;
        stats->fail = 0u;
        stats->best_sim_q15 = -32768;
    }
    if (!st || !db || !gallery || !frame || !workspace || workspace_bytes < Z8_A1A_PIPELINE_WS_BYTES) {
        return -1;
    }
    if (((uintptr_t)workspace & 15u) != 0u) {
        return -1;
    }
    if (!fe_models_header_ok(a1a, land5)) {
        return -2;
    }
    if (!fe_gallery_header_ok(gallery)) {
        return -2;
    }

    thresh = (st->sim_thresh_q15 > 0) ? st->sim_thresh_q15 : Z8_FP_DEFAULT_SIM_THRESH_Q15;
    margin = (st->margin_q15 >= 0) ? st->margin_q15 : Z8_FP_DEFAULT_MARGIN_Q15;

    for (g = 0u; g < Z8_MAX_GROUPS; ++g) {
        const z8_subject_group_t *grp = &db->groups[g];
        const z8_subject_part_t *part;
        int8_t slot;
        uint32_t cat;
        int32_t x0, y0, x1, y1;
        int8_t embed[64];
        int32_t lm_q8[10];
        zf_fg_match_t m;
        int rc;
        int matched;

        if (grp->state != Z8_SUBJ_STATE_ACTIVE || grp->all_parts_expired != 0u) {
            continue;
        }
        /* FaceInd first; tight HeadInd only when this group has no active Face. */
        cat = (uint32_t)Z8_CAT_FACE_IND;
        slot = grp->part_slot[cat];
        if (slot < 0 || slot >= (int8_t)Z8_MAX_PARTS_PER_CAT ||
            !fe_part_active(&db->banks[cat].parts[(uint32_t)slot])) {
            cat = (uint32_t)Z8_CAT_HEAD_IND;
            slot = grp->part_slot[cat];
            if (slot < 0 || slot >= (int8_t)Z8_MAX_PARTS_PER_CAT ||
                !fe_part_active(&db->banks[cat].parts[(uint32_t)slot])) {
                continue;
            }
        }
        part = &db->banks[cat].parts[(uint32_t)slot];
        z8_part_to_lv_bbox(part, cv_frame_w, cv_frame_h,
                           (int32_t)frame->width, (int32_t)frame->height,
                           &x0, &y0, &x1, &y1);
        if (x1 <= x0 || y1 <= y0) {
            continue;
        }
        if (stats) {
            stats->attempts++;
        }
        rc = fe_align_and_infer_counted(land5, a1a, frame, x0, y0, x1, y1,
                                        use_neon, workspace, workspace_bytes,
                                        embed, lm_q8, stats);
        if (rc != 0) {
            continue;
        }
        crops_done++;
        if (!fe_embed_nonzero(embed)) {
            continue;
        }
        matched = zf_fg_match(gallery, embed, thresh, margin, &m);
        if (stats && m.best_q15 > stats->best_sim_q15) {
            stats->best_sim_q15 = m.best_q15;
        }
        if (!matched || m.person < 0) {
            continue;
        }
        if (best_gid < 0 || m.priority_rank < best_prio ||
            (m.priority_rank == best_prio && m.best_q15 > best_sim)) {
            best_gid = grp->group_id;
            best_person = m.person;
            best_prio = m.priority_rank;
            best_sim = m.best_q15;
            best_second = m.second_q15;
        }
    }

    /* Seqlock publish into Z8FacePrioState.reid_out (identical layout to the
     * legacy Z8FM worker so the dispatch mailbox consumer is unchanged). */
    seq = st->reid_out.seq;
    st->reid_out.seq = (seq + 1u) | 1u;
#if defined(__aarch64__) && !defined(Z8_FACEPRIO_HOST_TEST)
    __asm__ volatile("dmb ishst" ::: "memory");
#else
    __atomic_thread_fence(__ATOMIC_RELEASE);
#endif
    st->reid_out.matched_frame_id = db->frame_id;
    st->reid_out.matched_gid = best_gid;
    st->reid_out.matched_person = best_person;
    st->reid_out.matched_sim_q15 = best_sim;
    st->reid_out.second_sim_q15 = best_second;
    st->reid_out.worker_runs++;
    st->reid_out.worker_last_us = elapsed_us;
#if defined(__aarch64__) && !defined(Z8_FACEPRIO_HOST_TEST)
    __asm__ volatile("dmb ishst" ::: "memory");
#else
    __atomic_thread_fence(__ATOMIC_RELEASE);
#endif
    st->reid_out.seq = (seq + 2u) & ~1u;

    st->crops_extracted += crops_done;
    st->active_backend = use_neon ? Z8_FP_BACKEND_ARM_NEON : Z8_FP_BACKEND_ARM_SCALAR;
    st->gallery_persons = zf_fg_count(gallery);
    return (best_gid >= 0) ? 1 : 0;
}

int zf_face_worker_step(volatile z8_faceprio_state_t *st,
                        const z8_subject_db_t *db,
                        const z8_a1a_model_t *a1a,
                        const z8_land5_model_t *land5,
                        const Z8FaceGalleryV2 *gallery,
                        const z8_nv12_frame_t *frame,
                        int32_t cv_frame_w, int32_t cv_frame_h,
                        int8_t *workspace, size_t workspace_bytes,
                        int32_t use_neon, uint32_t elapsed_us)
{
    return zf_face_worker_step_stats(st, db, a1a, land5, gallery, frame,
                                     cv_frame_w, cv_frame_h, workspace, workspace_bytes,
                                     use_neon, elapsed_us, NULL);
}
int zf_face_enroll_capture_ex(const z8_subject_db_t *db, const z8_nv12_frame_t *frame,
                              int32_t cv_frame_w, int32_t cv_frame_h,
                              const z8_a1a_model_t *a1a, const z8_land5_model_t *land5,
                              int8_t *workspace, size_t workspace_bytes,
                              int32_t use_neon, int8_t out_embed[64],
                              int32_t *out_w, int32_t *out_h, int32_t *out_gid,
                              zf_face_cand_t *out_cand)
{
    zf_face_cand_t c;
    int8_t embed[64];
    int32_t lm_q8[10];
    int rc;

    if (!db || !frame || !a1a || !land5 || !workspace || !out_embed ||
        workspace_bytes < Z8_A1A_PIPELINE_WS_BYTES ||
        ((uintptr_t)workspace & 15u) != 0u) {
        return ZF_FACE_CAP_BAD_ARG;
    }
    if (!fe_models_header_ok(a1a, land5)) {
        return ZF_FACE_CAP_BAD_ARG;
    }
    if (!zf_face_pick_largest(db, frame, cv_frame_w, cv_frame_h, &c)) {
        return ZF_FACE_CAP_NO_FACE;
    }
    if (c.w < ZF_FACE_ENROLL_MIN_PX || c.h < ZF_FACE_ENROLL_MIN_PX) {
        return ZF_FACE_CAP_TOO_SMALL;
    }
    {
        int8_t *roi_buf = workspace;
        int8_t *crop_buf = workspace + Z8_LAND5_INPUT_BYTES;
        int8_t *scratch = crop_buf + 16384u;
        z8_land5_roi_t roi;
        int32_t lm_roi_q12[10];

        rc = z8_nv12_crop_land5_roi_48x48_rgb0(frame, c.x0, c.y0, c.x1, c.y1, 307, &roi, roi_buf);
        if (rc != 0) {
            return ZF_FACE_CAP_INFER;
        }
        rc = use_neon
            ? z8_land5_infer_neon(land5, roi_buf, scratch, Z8_A1A_SCRATCH_BYTES, lm_roi_q12)
            : z8_land5_infer_scalar(land5, roi_buf, scratch, Z8_A1A_SCRATCH_BYTES, lm_roi_q12);
        if (rc != 0) {
            return ZF_FACE_CAP_INFER;
        }
        z8_land5_roi_q12_to_frame_q8(&roi, lm_roi_q12, lm_q8);
        if (!zf_face_landmarks_sane(lm_q8, (int32_t)frame->width, (int32_t)frame->height,
                                    c.w, c.h)) {
            return ZF_FACE_CAP_BAD_LM;
        }
        /* Enrollment must be truly similarity-aligned: do NOT use the
         * z8_land5_align_face_64x64_rgb0 box-crop fallback for degenerate or
         * rejected Umeyama geometry (flipped / collapsed / bad scale). */
        rc = z8_nv12_sim_align_64x64_rgb0(frame, lm_q8, crop_buf, NULL);
        if (rc != 0) {
            return ZF_FACE_CAP_BAD_LM;
        }
        rc = use_neon
            ? z8_a1a_infer_neon(a1a, crop_buf, scratch, Z8_A1A_SCRATCH_BYTES, embed)
            : z8_a1a_infer_scalar(a1a, crop_buf, scratch, Z8_A1A_SCRATCH_BYTES, embed);
        if (rc != 0) {
            return ZF_FACE_CAP_INFER;
        }
    }
    if (!fe_embed_nonzero(embed)) {
        return ZF_FACE_CAP_BAD_EMBED;
    }
    for (rc = 0; rc < 64; ++rc) {
        out_embed[rc] = embed[rc];
    }
    if (out_w) {
        *out_w = c.w;
    }
    if (out_h) {
        *out_h = c.h;
    }
    if (out_gid) {
        *out_gid = c.group_id;
    }
    if (out_cand) {
        *out_cand = c;
    }
    return ZF_FACE_CAP_OK;
}

int zf_face_enroll_capture(const z8_subject_db_t *db, const z8_nv12_frame_t *frame,
                           int32_t cv_frame_w, int32_t cv_frame_h,
                           const z8_a1a_model_t *a1a, const z8_land5_model_t *land5,
                           int8_t *workspace, size_t workspace_bytes,
                           int32_t use_neon, int8_t out_embed[64],
                           int32_t *out_w, int32_t *out_h, int32_t *out_gid)
{
    return zf_face_enroll_capture_ex(db, frame, cv_frame_w, cv_frame_h, a1a, land5,
                                     workspace, workspace_bytes, use_neon, out_embed,
                                     out_w, out_h, out_gid, NULL);
}
