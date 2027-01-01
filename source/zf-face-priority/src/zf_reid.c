/* SPDX-License-Identifier: GPL-3.0-only
 * zf_reid.c - Zf C3.01 Face Re-ID pure tick adapter.
 */
#include "zf_reid.h"

#include <stdatomic.h>
#include <stddef.h>

#include "zf_face_engine.h"

/* z8-extended defines z8_reid_worker_step() in z8_reid_engine.c but ships no
 * prototype in z8_reid_types.h; mirror the definition exactly. */
int z8_reid_worker_step(
    volatile z8_faceprio_state_t *st,
    const z8_subject_db_t        *db,
    const z8_facenet_model_t     *model,
    const z8_face_gallery_t      *gallery,
    const z8_nv12_frame_t        *frame,
    int32_t                       cv_frame_w,
    int32_t                       cv_frame_h,
    int8_t                       *crop_buf_16k,
    int8_t                       *scratch_32k,
    int32_t                       use_neon,
    uint32_t                      elapsed_us
);

static int zf_reid_frame_valid(const z8_nv12_frame_t *frame,
                               int32_t cv_frame_w, int32_t cv_frame_h)
{
    if (!frame || !frame->y_plane || !frame->uv_plane) {
        return 0;
    }
    if (cv_frame_w <= 0 || cv_frame_h <= 0) {
        return 0;
    }
    if (frame->width < 4u || frame->height < 4u) {
        return 0;
    }
    if (frame->width > ZF_REID_MAX_FRAME_DIM || frame->height > ZF_REID_MAX_FRAME_DIM) {
        return 0;
    }
    if (frame->y_stride < frame->width || frame->uv_stride < frame->width) {
        return 0;
    }
    if (frame->y_stride > ZF_REID_MAX_FRAME_DIM || frame->uv_stride > ZF_REID_MAX_FRAME_DIM) {
        return 0;
    }
    return 1;
}

int zf_reid_tick(zf_bridge_ctx_t *ctx,
                 volatile z8_faceprio_state_t *st,
                 const z8_subject_db_t *db,
                 const z8_facenet_model_t *model,
                 const z8_face_gallery_t *gallery,
                 const z8_nv12_frame_t *frame,
                 int32_t cv_frame_w, int32_t cv_frame_h,
                 int8_t *crop_buf_16k, int8_t *scratch_32k,
                 int32_t use_neon, uint32_t elapsed_us)
{
    int rc;
    int32_t gid;
    uint32_t fid;
    uint32_t s1;
    uint32_t s2;

    if (!ctx) {
        return ZF_REID_TICK_INVALID;
    }
    /* NULL args and sub-16-byte scratch/crop buffers (NEON vld1q alignment
     * requirement) are rejected before touching the worker. */
    if (!st || !db || !model || !gallery || !frame || !crop_buf_16k || !scratch_32k ||
        (((uintptr_t)crop_buf_16k & 15u) != 0u) ||
        (((uintptr_t)scratch_32k & 15u) != 0u)) {
        zf_bridge_reid_clear(ctx);
        return ZF_REID_TICK_INVALID;
    }
    if (!zf_reid_frame_valid(frame, cv_frame_w, cv_frame_h)) {
        zf_bridge_reid_clear(ctx);
        return ZF_REID_TICK_BAD_FRAME;
    }
    /* A zero SubjectDb.frame_id (+0x844) means the DB frame counter has not
     * been published yet (e.g. slot/refresh mismatch, report 09); never let
     * matched_frame_id=0 enter the age window. */
    if (*(const volatile uint32_t *)((const uint8_t *)db + ZF_BR_DB_FRAME_ID_OFF) == 0u) {
        zf_bridge_reid_clear(ctx);
        return ZF_REID_TICK_STALE_FRAME;
    }

    rc = z8_reid_worker_step(st, db, model, gallery, frame,
                             cv_frame_w, cv_frame_h,
                             crop_buf_16k, scratch_32k, use_neon, elapsed_us);
    if (rc < 0) {
        zf_bridge_reid_clear(ctx);
        return (rc == -2) ? ZF_REID_TICK_BAD_MAGIC : ZF_REID_TICK_INVALID;
    }
    if (rc == 0) {
        /* Keep the previous mailbox result so the consumer's frame-age window
         * holds the VIP across a brief detection blink; it ages out on its own. */
        return ZF_REID_TICK_NO_MATCH;
    }

    /* rc == 1: re-read the worker's seqlock-published result defensively. */
    s1 = st->reid_out.seq;
    gid = st->reid_out.matched_gid;
    fid = st->reid_out.matched_frame_id;
    atomic_thread_fence(memory_order_acquire);
    s2 = st->reid_out.seq;
    if (s1 == 0u || (s1 & 1u) != 0u || s1 != s2) {
        zf_bridge_reid_clear(ctx);
        return ZF_REID_TICK_INVALID;
    }
    if (gid < 0 || gid > 25) {
        zf_bridge_reid_clear(ctx);
        return ZF_REID_TICK_BAD_GID;
    }
    zf_bridge_reid_publish_db(ctx, gid, fid, (uintptr_t)db);
    return ZF_REID_TICK_MATCH;
}

static void reid_zero_stats(zf_face_worker_stats_t *stats)
{
    if (stats) {
        stats->attempts = 0u;
        stats->align_ok = 0u;
        stats->fallback = 0u;
        stats->fail = 0u;
        stats->best_sim_q15 = -32768;
    }
}

int zf_reid_tick_a1a_stats(zf_bridge_ctx_t *ctx,
                           volatile z8_faceprio_state_t *st,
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
    int rc;
    int32_t gid;
    uint32_t fid;
    uint32_t s1;
    uint32_t s2;

    reid_zero_stats(stats);
    if (!ctx) {
        return ZF_REID_TICK_INVALID;
    }
    if (!st || !db || !a1a || !land5 || !gallery || !frame || !workspace ||
        workspace_bytes < Z8_A1A_PIPELINE_WS_BYTES ||
        (((uintptr_t)workspace & 15u) != 0u)) {
        zf_bridge_reid_clear(ctx);
        return ZF_REID_TICK_INVALID;
    }
    if (!zf_reid_frame_valid(frame, cv_frame_w, cv_frame_h)) {
        zf_bridge_reid_clear(ctx);
        return ZF_REID_TICK_BAD_FRAME;
    }
    if (*(const volatile uint32_t *)((const uint8_t *)db + ZF_BR_DB_FRAME_ID_OFF) == 0u) {
        zf_bridge_reid_clear(ctx);
        return ZF_REID_TICK_STALE_FRAME;
    }

    rc = zf_face_worker_step_stats(st, db, a1a, land5, gallery, frame,
                                   cv_frame_w, cv_frame_h, workspace, workspace_bytes,
                                   use_neon, elapsed_us, stats);
    if (rc < 0) {
        zf_bridge_reid_clear(ctx);
        return (rc == -2) ? ZF_REID_TICK_BAD_MAGIC : ZF_REID_TICK_INVALID;
    }
    if (rc == 0) {
        return ZF_REID_TICK_NO_MATCH;
    }

    s1 = st->reid_out.seq;
    gid = st->reid_out.matched_gid;
    fid = st->reid_out.matched_frame_id;
    atomic_thread_fence(memory_order_acquire);
    s2 = st->reid_out.seq;
    if (s1 == 0u || (s1 & 1u) != 0u || s1 != s2) {
        zf_bridge_reid_clear(ctx);
        return ZF_REID_TICK_INVALID;
    }
    if (gid < 0 || gid > 25) {
        zf_bridge_reid_clear(ctx);
        return ZF_REID_TICK_BAD_GID;
    }
    zf_bridge_reid_publish_db(ctx, gid, fid, (uintptr_t)db);
    return ZF_REID_TICK_MATCH;
}

int zf_reid_tick_a1a(zf_bridge_ctx_t *ctx,
                     volatile z8_faceprio_state_t *st,
                     const z8_subject_db_t *db,
                     const z8_a1a_model_t *a1a,
                     const z8_land5_model_t *land5,
                     const Z8FaceGalleryV2 *gallery,
                     const z8_nv12_frame_t *frame,
                     int32_t cv_frame_w, int32_t cv_frame_h,
                     int8_t *workspace, size_t workspace_bytes,
                     int32_t use_neon, uint32_t elapsed_us)
{
    return zf_reid_tick_a1a_stats(ctx, st, db, a1a, land5, gallery, frame,
                                  cv_frame_w, cv_frame_h, workspace, workspace_bytes,
                                  use_neon, elapsed_us, NULL);
}
