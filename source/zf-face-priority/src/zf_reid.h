/* SPDX-License-Identifier: GPL-3.0-only
 * zf_reid.h - Zf C3.01 Face Re-ID pure tick adapter (host-tested only).
 *
 * Wraps the vendored z8-extended z8_reid_worker_step() and forwards its result
 * into the zf_bridge seqlock mailbox that zf_bridge_dispatch() consumes in
 * Z8_FP_MODE_REID:
 *
 *   zf_reid_tick() --rc==1 && matched_gid 0..25--> zf_bridge_reid_publish()
 *                  --rc==0 (no match)-----------> keep prior mailbox (age-out hold)
 *                  --error / torn / bad gid-----> zf_bridge_reid_clear()
 *
 * No-match hold: the worker writes matched_gid=-1 when a frame has no matching
 * face, but clearing the mailbox immediately would drop the VIP on a one-frame
 * detection blink and re-promote on the next frame. Leaving the previous result
 * in place lets the dispatch-side frame-age window [-2, +8] keep it for at most
 * 8 frames; after that the consumer reports REID_STALE and passes stock through.
 * There is no confirm/hold hysteresis beyond this age window yet.
 *
 * Semantics proven by source inspection (not yet exercised on device):
 *   - z8_reid_worker_step() sets matched_gid from SubjectGroup.group_id (the
 *     SubjectDb group id, target of zf_bridge_apply_gid_policy), NOT from the
 *     gallery person slot. Gallery person index stays in st->reid_out.matched_person.
 *   - matched_frame_id is SubjectDb.frame_id (+0x844) at the tick that produced
 *     the match. The dispatch side accepts the mailbox only while
 *     (current db->frame_id - matched_frame_id) is in [-2, +8].
 *
 * Cadence contract: the caller must invoke zf_reid_tick() once per CV frame (or
 * at any cadence that keeps the frame-age window above satisfied at the next
 * 0x04150009 dispatch). It is NOT safe to call concurrently with itself or with
 * another writer of st->reid_out. The caller owns SubjectDb/NV12 stability; the
 * tick does not lock or copy either buffer.
 *
 * Status (2027-01-01, v2.5): compiled into faceprio.wlm; called by the resident
 * REID task (fenestra_native.c) with DISP-UNIT1 NV12 snapshots from zf_frame_io.c.
 * Device behavior is still pending on-camera validation.
 */
#ifndef ZF_REID_H
#define ZF_REID_H

#include <stdint.h>

#include "z8_a1a_reid.h"
#include "z8_face_geom_v2.h"
#include "z8_faceprio_abi.h"
#include "z8_land5_int8.h"
#include "z8_reid_types.h"
#include "zf_bridge.h"
#include "zf_face_engine.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Return codes of zf_reid_tick(). ZF_REID_TICK_NO_MATCH keeps the previous
 * mailbox value (age-out hold); every error code clears it so REID mode passes
 * the stock list through. */
enum {
    ZF_REID_TICK_MATCH = 1,      /* registered VIP matched; mailbox published  */
    ZF_REID_TICK_NO_MATCH = 0,   /* worker ran, no match; prior mailbox keeps aging out */
    ZF_REID_TICK_INVALID = -1,   /* NULL/misaligned arg or worker -1          */
    ZF_REID_TICK_BAD_MAGIC = -2, /* model/gallery magic mismatch              */
    ZF_REID_TICK_BAD_FRAME = -3, /* NV12 frame geometry / CV dims invalid     */
    ZF_REID_TICK_BAD_GID = -4,   /* worker matched a group_id outside 0..25   */
    ZF_REID_TICK_STALE_FRAME = -5 /* SubjectDb.frame_id (+0x844) is 0 (stale/unpublished DB) */
};

/* Upper bounds for NV12 frame fields: the worker's int32 geometry math
 * multiplies int16 part coordinates by frame->width/height, so reject
 * implausible dimensions before calling it. Real LiveView is 1024x682 (LCD)
 * or 1280x852 (EVF). */
#define ZF_REID_MAX_FRAME_DIM 8192u

/* Run one complete Re-ID worker cycle: publish on match, keep the previous
 * mailbox value aging out on NO_MATCH, clear on any error.
 *
 * st             : caller-cleared Z8FacePrioState; threshold = sim_thresh_q15
 *                  when > 0 else default 18022; margin = margin_q15 when >= 0
 *                  else default 2621.
 * db             : SubjectDb snapshot (active groups + FaceInd parts).
 * model          : Z8FM model image (excluding the 256 B FACEMDL header).
 * gallery        : v1 gallery downstream of z8_face_gallery_v2_to_v1().
 * frame          : stable NV12 frame view (y/uv planes + strides).
 * cv_frame_w/h   : CV detector frame size (e.g. 384x256) used by bbox mapping.
 * crop_buf_16k   : 16 KiB, 16-byte aligned scratch for the 64x64x4 crop.
 * scratch_32k    : 32 KiB, 16-byte aligned FaceNet ping-pong scratch.
 * use_neon       : forwarded to the worker; host tests must pass 0.
 * elapsed_us     : forwarded to st->reid_out.worker_last_us.
 */
int zf_reid_tick(zf_bridge_ctx_t *ctx,
                 volatile z8_faceprio_state_t *st,
                 const z8_subject_db_t *db,
                 const z8_facenet_model_t *model,
                 const z8_face_gallery_t *gallery,
                 const z8_nv12_frame_t *frame,
                 int32_t cv_frame_w, int32_t cv_frame_h,
                 int8_t *crop_buf_16k, int8_t *scratch_32k,
                 int32_t use_neon, uint32_t elapsed_us);

/* v2.8 A1A + LAND5 variant of zf_reid_tick(): runs one Z8L5-aligned Z8FA
 * (A1A) 64-D embedding cycle against the FACEGAL2 Z8F2 gallery (slots 0..7)
 * and publishes/clears the same zf_bridge seqlock mailbox. workspace must be
 * >= Z8_A1A_PIPELINE_WS_BYTES (66,560 B) and 16-byte aligned. */
int zf_reid_tick_a1a(zf_bridge_ctx_t *ctx,
                     volatile z8_faceprio_state_t *st,
                     const z8_subject_db_t *db,
                     const z8_a1a_model_t *a1a,
                     const z8_land5_model_t *land5,
                     const Z8FaceGalleryV2 *gallery,
                     const z8_nv12_frame_t *frame,
                     int32_t cv_frame_w, int32_t cv_frame_h,
                     int8_t *workspace, size_t workspace_bytes,
                     int32_t use_neon, uint32_t elapsed_us);

/* v2.14: same as zf_reid_tick_a1a() plus optional per-tick worker stats
 * (zeroed / best_sim_q15=-32768 on every early return). The mailbox publish
 * carries the SubjectDb pointer so dispatch can flag a DB slot swap. */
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
                           zf_face_worker_stats_t *stats);

#ifdef __cplusplus
}
#endif

#endif /* ZF_REID_H */
