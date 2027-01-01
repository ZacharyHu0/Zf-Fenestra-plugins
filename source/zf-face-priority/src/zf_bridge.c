/* SPDX-License-Identifier: GPL-3.0-only
 * zf_bridge.c - Zf C3.01 subject-selection bridge (pointer-slot hook + rank swap).
 */
#include "zf_bridge.h"
#include "z8_faceprio_abi.h"

#include <stdatomic.h>
#include <stddef.h>

#ifndef ZF_BRIDGE_HOST_TEST
#define ZF_BRIDGE_HOST_TEST 0
#endif

/* The Z8 layouts used here must match the Zf C3.01 offsets proven in report 03. */
_Static_assert(sizeof(z8_selection_entry_t) == 0x5Cu, "selection entry stride");
_Static_assert(sizeof(z8_selection_list_t) == 0xB84u, "selection list size");
_Static_assert(offsetof(z8_selection_entry_t, action_mode) == 0x00u, "entry action_mode");
_Static_assert(offsetof(z8_selection_entry_t, group_id) == 0x04u, "entry group_id");
_Static_assert(offsetof(z8_selection_entry_t, rect_x) == 0x08u, "entry rect_x");
_Static_assert(offsetof(z8_selection_entry_t, input_cat) == 0x30u, "entry input_cat");
_Static_assert(offsetof(z8_selection_entry_t, selection_rank) == 0x38u, "entry rank");
_Static_assert(offsetof(z8_selection_entry_t, selected_part_cat) == 0x3Cu, "entry selected_part_cat");
_Static_assert(offsetof(z8_selection_entry_t, priority_flag) == 0x50u, "entry priority_flag");
_Static_assert(offsetof(z8_subject_db_t, groups) == 0x20u, "db groups base");
_Static_assert(sizeof(z8_subject_group_t) == 0x50u, "group stride");
_Static_assert(offsetof(z8_subject_group_t, group_id) == 0x10u, "group_id");
_Static_assert(offsetof(z8_subject_group_t, selection_rank) == 0x14u, "group rank");
_Static_assert(offsetof(z8_subject_group_t, priority_flag) == 0x18u, "group priority");
_Static_assert(offsetof(z8_subject_group_t, selected_part_cat) == 0x1Cu, "group part cat");
_Static_assert(offsetof(z8_subject_group_t, state) == 0x34u, "group state");
_Static_assert(sizeof(z8_subject_part_t) == 0x2E0u, "part stride");
_Static_assert(offsetof(z8_subject_part_t, pos_src_mode) == 0x2A0u, "part pos mode");
_Static_assert(offsetof(z8_subject_part_t, size_src_mode) == 0x298u, "part size mode");
_Static_assert(offsetof(z8_subject_db_t, banks) == 0x848u, "db banks base");
_Static_assert(sizeof(z8_subject_cat_bank_t) == 0x4AC8u, "bank stride");

static zf_bridge_ctx_t g_bridge;

static inline void zf_dmb_ish(void)
{
#if defined(__aarch64__)
    __asm__ volatile("dmb ish" ::: "memory");
#else
    atomic_thread_fence(memory_order_seq_cst);
#endif
}

static inline void zf_dmb_ishst(void)
{
#if defined(__aarch64__)
    __asm__ volatile("dmb ishst" ::: "memory");
#else
    atomic_thread_fence(memory_order_seq_cst);
#endif
}

/* Store a why code. For REQ_SELECT calls also keep last_select_why so later
 * non-select messages (0x04150007 etc.) cannot overwrite the select outcome. */
static void br_set_why(zf_bridge_ctx_t *ctx, int is_select, uint32_t why)
{
    atomic_store_explicit(&ctx->last_why, why, memory_order_relaxed);
    if (is_select) {
        atomic_store_explicit(&ctx->last_select_why, why, memory_order_relaxed);
    }
}

void zf_bridge_reset(zf_bridge_ctx_t *ctx)
{
    if (!ctx) {
        return;
    }
    atomic_store_explicit(&ctx->mode, 0u, memory_order_relaxed);
    atomic_store_explicit(&ctx->stopping, 0u, memory_order_relaxed);
    atomic_store_explicit(&ctx->installed, 0u, memory_order_relaxed);
    atomic_store_explicit(&ctx->hook_calls, 0u, memory_order_relaxed);
    atomic_store_explicit(&ctx->applied, 0u, memory_order_relaxed);
    atomic_store_explicit(&ctx->passes, 0u, memory_order_relaxed);
    atomic_store_explicit(&ctx->skips, 0u, memory_order_relaxed);
    atomic_store_explicit(&ctx->last_why, 0u, memory_order_relaxed);
    atomic_store_explicit(&ctx->poll_state, ZF_BR_POLL_WAIT_SELF, memory_order_relaxed);
    atomic_store_explicit(&ctx->db_ptr, 0u, memory_order_relaxed);
    atomic_store_explicit(&ctx->manual_override, 0u, memory_order_relaxed);
    atomic_store_explicit(&ctx->manual_reason, 0u, memory_order_relaxed);
    atomic_store_explicit(&ctx->switch_cmd, 0u, memory_order_relaxed);
    atomic_store_explicit(&ctx->reid_seq, 0u, memory_order_relaxed);
    atomic_store_explicit(&ctx->reid_gid, -1, memory_order_relaxed);
    atomic_store_explicit(&ctx->reid_frame_id, 0u, memory_order_relaxed);
    atomic_store_explicit(&ctx->reid_db, 0u, memory_order_relaxed);
    atomic_store_explicit(&ctx->cv_self, 0u, memory_order_relaxed);
    atomic_store_explicit(&ctx->slot_addr, 0u, memory_order_relaxed);
    atomic_store_explicit(&ctx->select_calls, 0u, memory_order_relaxed);
    atomic_store_explicit(&ctx->last_select_why, 0u, memory_order_relaxed);
    atomic_store_explicit(&ctx->sel_gid, -1, memory_order_relaxed);
    atomic_store_explicit(&ctx->sel_target_state, 0u, memory_order_relaxed);
    atomic_store_explicit(&ctx->sel_sl_count, 0u, memory_order_relaxed);
    atomic_store_explicit(&ctx->sel_age, 0, memory_order_relaxed);
    atomic_store_explicit(&ctx->sel_manual_flags, 0u, memory_order_relaxed);
    atomic_store_explicit(&ctx->sel_caller_tag, 0u, memory_order_relaxed);
    atomic_store_explicit(&ctx->sel_c0, 0u, memory_order_relaxed);
    atomic_store_explicit(&ctx->inj_attempts, 0u, memory_order_relaxed);
    atomic_store_explicit(&ctx->inj_last_cmd, ZF_BR_INJ_UNSET, memory_order_relaxed);
    atomic_store_explicit(&ctx->inj_last_reason, ZF_BR_INJ_UNSET, memory_order_relaxed);
    atomic_store_explicit(&ctx->inj_rej_head, 0u, memory_order_relaxed);
    atomic_store_explicit(&ctx->inj_rej_src_cmd, 0u, memory_order_relaxed);
    atomic_store_explicit(&ctx->inj_cmd_mask, 0u, memory_order_relaxed);
}

int zf_bridge_list_valid(const z8_selection_list_t *sl)
{
    int32_t n;
    int32_t i;
    int32_t primaries = 0;
    int32_t secondaries = 0;

    if (!sl) {
        return 0;
    }
    n = sl->count;
    if (n < 1 || n > (int32_t)Z8_MAX_SELECTION_ENTRIES) {
        return 0;
    }
    for (i = 0; i < n; ++i) {
        const z8_selection_entry_t *e = &sl->entries[i];
        uint32_t am = e->action_mode;
        uint32_t rank = e->selection_rank;
        if (am > 2u) {
            return 0;
        }
        /* Commit checks (report 03): action 0 (0x40fbe870..7c) and action 2
         * (0x40fbe818..20) require unsigned group_id <= 25; action 1
         * (0x40fbe894..a4) additionally accepts group_id == -1 (create new). */
        if (am == 1u) {
            if (!(e->group_id == -1 || (uint32_t)e->group_id <= 25u)) {
                return 0;
            }
        } else if ((uint32_t)e->group_id > 25u) {
            return 0;
        }
        if (am != 0u && (uint32_t)e->input_cat >= (uint32_t)Z8_NUM_CATEGORIES) {
            return 0;
        }
        if (rank == (uint32_t)Z8_RANK_PRIMARY) {
            if (++primaries > 1) {
                return 0;
            }
        } else if (rank == (uint32_t)Z8_RANK_SECONDARY) {
            if (++secondaries > 2) {
                return 0;
            }
        } else if (rank != (uint32_t)Z8_RANK_CANDIDATE) {
            return 0;
        }
    }
    return 1;
}

int zf_bridge_resolve_face_cx(const z8_subject_db_t *db,
                              const z8_selection_entry_t *entry, int32_t *out_cx)
{
    uint32_t g;
    int32_t gid;

    if (!entry || !out_cx) {
        return 0;
    }
    gid = entry->group_id;
    if (db && gid >= 0) {
        for (g = 0u; g < Z8_MAX_GROUPS; ++g) {
            const z8_subject_group_t *grp = &db->groups[g];
            uint32_t k;
            static const uint32_t pref_cats[2] = {
                (uint32_t)Z8_CAT_FACE_IND, (uint32_t)Z8_CAT_HEAD_IND
            };
            if (grp->state != (uint32_t)Z8_SUBJ_STATE_ACTIVE || grp->group_id != gid) {
                continue;
            }
            if (grp->all_parts_expired != 0u) {
                return 0;
            }
            for (k = 0u; k < 2u; ++k) {
                uint32_t cat = pref_cats[k];
                int8_t slot = grp->part_slot[cat];
                const z8_subject_part_t *part;
                z8_rect16_t r;
                if (slot < 0 || slot >= (int8_t)Z8_MAX_PARTS_PER_CAT) {
                    continue;
                }
                part = &db->banks[cat].parts[(uint32_t)slot];
                if (part->state != (uint32_t)Z8_SUBJ_STATE_ACTIVE || part->expired_flag != 0u) {
                    continue;
                }
                r = z8_part_get_rect(part);
                if (r.w > 0 && r.h > 0) {
                    *out_cx = (int32_t)r.x;
                    return 1;
                }
            }
            break;
        }
    }
    if (entry->input_cat == (int32_t)Z8_CAT_FACE_IND ||
        entry->input_cat == (int32_t)Z8_CAT_HEAD_IND ||
        entry->input_cat == (int32_t)Z8_CAT_LEYE_IND ||
        entry->input_cat == (int32_t)Z8_CAT_REYE_IND) {
        if (entry->rect_w > 0 && entry->rect_h > 0) {
            *out_cx = (int32_t)entry->rect_x + ((int32_t)entry->rect_w / 2);
            return 1;
        }
    }
    return 0;
}

static int zf_bridge_select_extreme(const z8_selection_list_t *sl,
                                    const z8_subject_db_t *db,
                                    int pick_rightmost, int32_t *out_cx)
{
    int32_t n = sl->count;
    int32_t i;
    int32_t best_idx = -1;
    int32_t best_cx = 0;
    int32_t best_gid = 0;

    if (n > (int32_t)Z8_MAX_SELECTION_ENTRIES) {
        n = (int32_t)Z8_MAX_SELECTION_ENTRIES;
    }
    for (i = 0; i < n; ++i) {
        const z8_selection_entry_t *e = &sl->entries[i];
        int32_t cx = 0;
        int better;
        if (e->action_mode == 0u || e->group_id < 0) {
            continue;
        }
        if (!zf_bridge_resolve_face_cx(db, e, &cx)) {
            continue;
        }
        if (best_idx < 0) {
            best_idx = (int32_t)i;
            best_cx = cx;
            best_gid = e->group_id;
            continue;
        }
        if (pick_rightmost) {
            better = (cx > best_cx) || (cx == best_cx && e->group_id < best_gid);
        } else {
            better = (cx < best_cx) || (cx == best_cx && e->group_id < best_gid);
        }
        if (better) {
            best_idx = (int32_t)i;
            best_cx = cx;
            best_gid = e->group_id;
        }
    }
    if (best_idx >= 0 && out_cx) {
        *out_cx = best_cx;
    }
    return (int)best_idx;
}

static void zf_bridge_scan_pri(const z8_selection_list_t *sl,
                                int32_t *out_old_pri, int32_t *out_sec_cnt)
{
    int32_t i;
    int32_t old_pri = -1;
    int32_t sec_cnt = 0;
    for (i = 0; i < sl->count; ++i) {
        uint32_t r = sl->entries[i].selection_rank;
        if (r == (uint32_t)Z8_RANK_PRIMARY) {
            old_pri = i;
        } else if (r == (uint32_t)Z8_RANK_SECONDARY) {
            ++sec_cnt;
        }
    }
    *out_old_pri = old_pri;
    *out_sec_cnt = sec_cnt;
}

/* Shared safe rank swap preserving count 1..32, rank2<=1, rank1<=2.
 * Caller guarantees valid sl, valid target index, target not already primary. */
static int zf_bridge_swap_to_primary(z8_selection_list_t *sl, int32_t target,
                                     int32_t old_pri, int32_t sec_cnt)
{
    uint32_t prev_rank = sl->entries[target].selection_rank;
    int old_becomes_secondary =
        (prev_rank == (uint32_t)Z8_RANK_SECONDARY || sec_cnt < 2);
    int32_t new_sec = sec_cnt - ((prev_rank == (uint32_t)Z8_RANK_SECONDARY) ? 1 : 0) +
                      ((old_pri >= 0 && old_becomes_secondary) ? 1 : 0);
    if (new_sec > 2) {
        return ZF_BR_POLICY_INVALID;
    }
    if (old_pri >= 0) {
        sl->entries[old_pri].selection_rank =
            old_becomes_secondary ? (uint32_t)Z8_RANK_SECONDARY : (uint32_t)Z8_RANK_CANDIDATE;
        sl->entries[old_pri].priority_flag = 0u;
    }
    sl->entries[target].selection_rank = (uint32_t)Z8_RANK_PRIMARY;
    sl->entries[target].priority_flag = 1u;
    sl->entries[target].selected_part_cat = (int32_t)Z8_CAT_NONE;
    zf_dmb_ish();
    return ZF_BR_POLICY_APPLIED;
}

int zf_bridge_apply_extreme_policy(z8_selection_list_t *sl,
                                   const z8_subject_db_t *db, int pick_rightmost)
{
    int32_t n;
    int32_t old_pri = -1;
    int32_t sec_cnt = 0;
    int32_t target;
    int32_t target_gid;
    int32_t cx = 0;

    if (!sl || !zf_bridge_list_valid(sl)) {
        return ZF_BR_POLICY_INVALID;
    }
    n = sl->count;
    zf_bridge_scan_pri(sl, &old_pri, &sec_cnt);
    target = zf_bridge_select_extreme(sl, db, pick_rightmost, &cx);
    if (target < 0) {
        return ZF_BR_POLICY_NO_TARGET;
    }
    target_gid = sl->entries[target].group_id;
    if (sl->entries[target].selection_rank == (uint32_t)Z8_RANK_PRIMARY ||
        (old_pri >= 0 && sl->entries[old_pri].group_id == target_gid)) {
        return ZF_BR_POLICY_ALREADY_PRIMARY;
    }
    if (n <= 1) {
        return ZF_BR_POLICY_ALREADY_PRIMARY;
    }
    return zf_bridge_swap_to_primary(sl, target, old_pri, sec_cnt);
}

int zf_bridge_apply_gid_policy(z8_selection_list_t *sl, int32_t target_gid)
{
    int32_t n;
    int32_t i;
    int32_t old_pri = -1;
    int32_t sec_cnt = 0;
    int32_t best = -1;
    uint32_t best_rank = 0u;

    if (!sl || !zf_bridge_list_valid(sl)) {
        return ZF_BR_POLICY_INVALID;
    }
    if (target_gid < 0 || target_gid > 25) {
        return ZF_BR_POLICY_NO_TARGET;
    }
    n = sl->count;
    zf_bridge_scan_pri(sl, &old_pri, &sec_cnt);
    /* Prefer the highest-rank entry for a duplicated group_id (Z8 pattern). */
    for (i = 0; i < n; ++i) {
        const z8_selection_entry_t *e = &sl->entries[i];
        uint32_t r;
        if (e->action_mode == 0u || e->group_id != target_gid) {
            continue;
        }
        r = e->selection_rank;
        if (best < 0 || r > best_rank) {
            best = i;
            best_rank = r;
            if (r == (uint32_t)Z8_RANK_PRIMARY) {
                break;
            }
        }
    }
    if (best < 0) {
        return ZF_BR_POLICY_NO_TARGET;
    }
    if (sl->entries[best].selection_rank == (uint32_t)Z8_RANK_PRIMARY ||
        (old_pri >= 0 && sl->entries[old_pri].group_id == target_gid)) {
        return ZF_BR_POLICY_ALREADY_PRIMARY;
    }
    return zf_bridge_swap_to_primary(sl, best, old_pri, sec_cnt);
}

void zf_bridge_reid_publish_db(zf_bridge_ctx_t *ctx, int32_t gid, uint32_t frame_id,
                               uintptr_t db_ptr)
{
    uint32_t s;
    if (!ctx) {
        return;
    }
    s = atomic_load_explicit(&ctx->reid_seq, memory_order_relaxed) & ~1u;
    atomic_store_explicit(&ctx->reid_seq, s + 1u, memory_order_relaxed);
    atomic_thread_fence(memory_order_release);
    atomic_store_explicit(&ctx->reid_gid, gid, memory_order_relaxed);
    atomic_store_explicit(&ctx->reid_frame_id, frame_id, memory_order_relaxed);
    atomic_store_explicit(&ctx->reid_db, db_ptr, memory_order_relaxed);
    atomic_thread_fence(memory_order_release);
    atomic_store_explicit(&ctx->reid_seq, s + 2u, memory_order_release);
}

void zf_bridge_reid_publish(zf_bridge_ctx_t *ctx, int32_t gid, uint32_t frame_id)
{
    zf_bridge_reid_publish_db(ctx, gid, frame_id, 0u);
}

void zf_bridge_reid_clear(zf_bridge_ctx_t *ctx)
{
    if (ctx) {
        atomic_store_explicit(&ctx->reid_seq, 0u, memory_order_release);
        atomic_store_explicit(&ctx->reid_db, 0u, memory_order_relaxed);
    }
}

int zf_bridge_manual_yield(uint32_t override_state, uint32_t reason, uint32_t switch_cmd)
{
    if (override_state == 2u && reason == 2u) {
        return 1;
    }
    if (switch_cmd == 2u || switch_cmd == 3u || switch_cmd == 6u || switch_cmd == 9u) {
        return 1;
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* v2.15 cmd6 direct-gid injection (device path calls this just before */
/* orig(0x04150009); host tests drive it through zf_bridge_inj_view_t). */
/* ------------------------------------------------------------------ */

static int br_part_is_active(const z8_subject_db_t *db, const z8_subject_group_t *grp,
                             uint32_t cat)
{
    int8_t slot;
    const z8_subject_part_t *part;

    if (!db || !grp || cat >= (uint32_t)Z8_NUM_CATEGORIES) {
        return 0;
    }
    slot = grp->part_slot[cat];
    if (slot < 0 || slot >= (int8_t)Z8_MAX_PARTS_PER_CAT) {
        return 0;
    }
    part = &db->banks[cat].parts[(uint32_t)slot];
    return (part->state == (uint32_t)Z8_SUBJ_STATE_ACTIVE && part->expired_flag == 0u) ? 1 : 0;
}

static int br_group_has_face_or_head(const z8_subject_db_t *db,
                                     const z8_subject_group_t *grp)
{
    if (br_part_is_active(db, grp, (uint32_t)Z8_CAT_FACE_IND)) {
        return 1;
    }
    return br_part_is_active(db, grp, (uint32_t)Z8_CAT_HEAD_IND);
}

static int br_inj_mailbox_fresh(zf_bridge_ctx_t *ctx, const z8_subject_db_t *db,
                                int32_t *out_gid)
{
    uint32_t s1;
    uint32_t s2;
    uint32_t fid;
    uint32_t cur_fid;
    int32_t gid;
    int32_t age;
    uintptr_t db_pub;

    if (!db) {
        return 0;
    }
    s1 = atomic_load_explicit(&ctx->reid_seq, memory_order_acquire);
    if (s1 == 0u || (s1 & 1u) != 0u) {
        return 0;
    }
    gid = atomic_load_explicit(&ctx->reid_gid, memory_order_relaxed);
    fid = atomic_load_explicit(&ctx->reid_frame_id, memory_order_relaxed);
    db_pub = atomic_load_explicit(&ctx->reid_db, memory_order_relaxed);
    atomic_thread_fence(memory_order_acquire);
    s2 = atomic_load_explicit(&ctx->reid_seq, memory_order_acquire);
    if (s2 != s1) {
        return 0;
    }
    if (db_pub != 0u && (uintptr_t)db != db_pub) {
        return 0;
    }
    cur_fid = *(volatile const uint32_t *)((const uint8_t *)db + ZF_BR_DB_FRAME_ID_OFF);
    if (cur_fid == 0u || fid == 0u) {
        return 0;
    }
    age = (int32_t)(cur_fid - fid);
    if (age < ZF_BR_REID_MIN_AGE || age > ZF_BR_REID_MAX_AGE) {
        return 0;
    }
    if (out_gid) {
        *out_gid = gid;
    }
    return 1;
}

static void br_inj_set_reason(zf_bridge_ctx_t *ctx, uint32_t reason)
{
    atomic_store_explicit(&ctx->inj_last_reason, reason, memory_order_relaxed);
}

int zf_bridge_inj_prepare(zf_bridge_ctx_t *ctx, uint32_t mode,
                          const z8_subject_db_t *db, int32_t pre_sel_gid,
                          zf_bridge_inj_view_t *view, zf_bridge_inj_state_t *st)
{
    uint32_t src_cmd;
    uint32_t g;
    uint32_t human_cnt = 0u;
    int32_t gid = -1;
    const z8_subject_group_t *grp;
    uint32_t saved_cmd;
    int32_t saved_slot;
    int32_t saved_gid;

    if (st) {
        st->armed = 0;
        st->saved_cmd = 0u;
        st->saved_slot = 0;
        st->saved_gid = 0;
        st->target_gid = -1;
    }
    if (!ctx || !view || !st || !view->src_cmd || !view->src_slot || !view->src_gid ||
        !view->ss_cmd || !view->ss_slot || !view->ss_gid || !view->ss_reason) {
        return 0;
    }
    src_cmd = *view->src_cmd;
    atomic_store_explicit(&ctx->inj_last_cmd, src_cmd, memory_order_relaxed);
    if (mode != (uint32_t)Z8_FP_MODE_REID) {
        br_inj_set_reason(ctx, ZF_BR_INJ_BAD_MODE);
        return 0;
    }
    if (src_cmd < 32u) {
        atomic_fetch_or_explicit(&ctx->inj_cmd_mask, 1u << src_cmd, memory_order_relaxed);
    }
    if (!br_inj_mailbox_fresh(ctx, db, &gid)) {
        br_inj_set_reason(ctx, ZF_BR_INJ_MAILBOX);
        return 0;
    }
    if (gid < 0 || gid >= (int32_t)Z8_MAX_GROUPS) {
        br_inj_set_reason(ctx, ZF_BR_INJ_BAD_GROUP);
        return 0;
    }
    grp = &db->groups[gid];
    /* The stock cmd6 path (FUN_410c5c1c -> FUN_410c3bd0) validates by scanning
     * group_id, then FUN_410b7910 uses the returned gid as the group array
     * index (FUN_410bf1a8). Only inject when those coincide and the group is
     * active and not all-parts-expired. */
    if (grp->group_id != gid || grp->state != (uint32_t)Z8_SUBJ_STATE_ACTIVE ||
        grp->all_parts_expired != 0u) {
        br_inj_set_reason(ctx, ZF_BR_INJ_BAD_GROUP);
        return 0;
    }
    if (!br_group_has_face_or_head(db, grp)) {
        br_inj_set_reason(ctx, ZF_BR_INJ_NO_PART);
        return 0;
    }
    /* Z8 HIL experience: cmd6 on a FaceInd-only group can spawn a KLT zombie;
     * the Zf cmd6 branch is inline and no tracker/part-state writes were found
     * in its indexed callees, but gate on an active HeadInd for the first
     * on-camera round and report FaceInd-only as r5. */
    if (!br_part_is_active(db, grp, (uint32_t)Z8_CAT_HEAD_IND)) {
        atomic_fetch_add_explicit(&ctx->inj_rej_head, 1u, memory_order_relaxed);
        br_inj_set_reason(ctx, ZF_BR_INJ_NO_HEAD);
        return 0;
    }
    if (src_cmd != 0u) {
        atomic_fetch_add_explicit(&ctx->inj_rej_src_cmd, 1u, memory_order_relaxed);
        br_inj_set_reason(ctx, ZF_BR_INJ_SRC_CMD);
        return 0;
    }
    for (g = 0u; g < Z8_MAX_GROUPS; ++g) {
        const z8_subject_group_t *other = &db->groups[g];
        if (other->state == (uint32_t)Z8_SUBJ_STATE_ACTIVE &&
            other->all_parts_expired == 0u && other->group_id >= 0 &&
            br_group_has_face_or_head(db, other)) {
            ++human_cnt;
        }
    }
    if (human_cnt <= 1u && pre_sel_gid == gid) {
        br_inj_set_reason(ctx, ZF_BR_INJ_SINGLE);
        return 0;
    }
    /* Re-check immediately before writing: a manual command arriving during
     * the 26-group scan must not be pre-empted for this frame. */
    if (*view->src_cmd != 0u) {
        atomic_fetch_add_explicit(&ctx->inj_rej_src_cmd, 1u, memory_order_relaxed);
        br_inj_set_reason(ctx, ZF_BR_INJ_SRC_CMD);
        return 0;
    }

    saved_cmd = *view->src_cmd;
    saved_slot = *view->src_slot;
    saved_gid = *view->src_gid;
    *view->src_gid = gid;
    zf_dmb_ishst();
    *view->src_cmd = 6u;
    zf_dmb_ishst();
    if (*view->src_gid != gid || *view->src_cmd != 6u) {
        /* Torn readback: never leave cmd=6 pointing at another gid. Cancel
         * only our own cmd value and let orig() run on whatever is there. */
        if (*view->src_cmd == 6u) {
            *view->src_cmd = saved_cmd;
            zf_dmb_ishst();
        }
        br_inj_set_reason(ctx, ZF_BR_INJ_TORN);
        return 0;
    }
    st->armed = 1;
    st->saved_cmd = saved_cmd;
    st->saved_slot = saved_slot;
    st->saved_gid = saved_gid;
    st->target_gid = gid;
    atomic_fetch_add_explicit(&ctx->inj_attempts, 1u, memory_order_relaxed);
    br_inj_set_reason(ctx, ZF_BR_INJ_OK);
    return 1;
}

void zf_bridge_inj_finish(zf_bridge_inj_view_t *view, zf_bridge_inj_state_t *st)
{
    if (!st || st->armed == 0) {
        return;
    }
    if (view && view->src_cmd && view->src_slot && view->src_gid) {
        if (*view->src_cmd == 6u && *view->src_gid == st->target_gid) {
            /* Disable cmd6 first, then restore gid (reverse of injection). */
            *view->src_cmd = st->saved_cmd;
            zf_dmb_ishst();
            *view->src_gid = st->saved_gid;
            zf_dmb_ishst();
        }
    }
    if (view && view->ss_cmd && view->ss_slot && view->ss_gid && view->ss_reason) {
        *view->ss_cmd = st->saved_cmd;
        *view->ss_slot = st->saved_slot;
        *view->ss_gid = st->saved_gid;
        zf_dmb_ishst();
        if (*view->ss_reason == 2u) {
            *view->ss_reason = 0u;
            zf_dmb_ishst();
        }
    }
    /* We only inject when the original command was AUTO_KEEP (0). Stock cmd0
     * copies 0x100 B main-track -> prev-track snapshot at the end of
     * FUN_410b7910 (pseudocode lines 1559-1562); cmd6 takes the other branch
     * and zero-fills prev-track instead. Mirror the Z8
     * fp_sync_ss_post_direct_gid(AUTO_KEEP) compensation: copy 64 u32 words. */
    if (st->saved_cmd == 0u && view && view->main_track && view->prev_snap) {
        uint32_t w;
        for (w = 0u; w < 64u; ++w) {
            view->prev_snap[w] = view->main_track[w];
        }
        zf_dmb_ishst();
    }
    st->armed = 0;
}

void zf_bridge_inj_status(const zf_bridge_ctx_t *ctx, zf_bridge_inj_diag_t *out)
{
    if (!out) {
        return;
    }
    if (!ctx) {
        out->attempts = 0u;
        out->last_cmd = ZF_BR_INJ_UNSET;
        out->last_reason = ZF_BR_INJ_UNSET;
        out->rej_head = 0u;
        out->rej_src_cmd = 0u;
        out->cmd_mask = 0u;
        return;
    }
    out->attempts = atomic_load_explicit(&ctx->inj_attempts, memory_order_acquire);
    out->last_cmd = atomic_load_explicit(&ctx->inj_last_cmd, memory_order_acquire);
    out->last_reason = atomic_load_explicit(&ctx->inj_last_reason, memory_order_acquire);
    out->rej_head = atomic_load_explicit(&ctx->inj_rej_head, memory_order_acquire);
    out->rej_src_cmd = atomic_load_explicit(&ctx->inj_rej_src_cmd, memory_order_acquire);
    out->cmd_mask = atomic_load_explicit(&ctx->inj_cmd_mask, memory_order_acquire);
}


int zf_bridge_mode_wants_hook(uint32_t mode)
{
    return mode == (uint32_t)Z8_FP_MODE_LEFTMOST ||
           mode == (uint32_t)Z8_FP_MODE_RIGHTMOST ||
           mode == (uint32_t)Z8_FP_MODE_REID;
}

uint64_t zf_bridge_dispatch_with_caller(zf_bridge_ctx_t *ctx, zf_bridge_orig_fn orig,
                                        uint32_t msg_id, void *sl_raw, uintptr_t caller_lr)
{
    uint64_t ret;
    z8_selection_list_t *sl;
    int32_t c0;
    uint32_t am0 = 0u;
    int32_t gid0 = -1;
    uint32_t mode;
    const z8_subject_db_t *db;
    int rc;
    uint32_t reid_s1 = 0u;
    uint32_t reid_s2 = 0u;
    uint32_t reid_fid = 0u;
    int32_t reid_gid = -1;
    int32_t reid_age = 0;
    uint32_t cur_fid;
    uintptr_t reid_db_pub = 0u;
    uint32_t mo;
    uint32_t mr;
    uint32_t sc;
    int is_select;
#if !ZF_BRIDGE_HOST_TEST
    zf_bridge_inj_view_t inj_view;
    zf_bridge_inj_state_t inj_st;
    int inj_ready = 0;
#endif

    if (!ctx || !orig) {
        return 0u;
    }
    is_select = (msg_id == ZF_BR_MSG_REQ_SELECT && sl_raw != NULL) ? 1 : 0;
    if (is_select) {
        atomic_fetch_add_explicit(&ctx->select_calls, 1u, memory_order_relaxed);
        atomic_store_explicit(&ctx->sel_gid, -1, memory_order_relaxed);
        atomic_store_explicit(&ctx->sel_target_state, 0u, memory_order_relaxed);
        atomic_store_explicit(&ctx->sel_sl_count, 0u, memory_order_relaxed);
        atomic_store_explicit(&ctx->sel_age, 0, memory_order_relaxed);
        atomic_store_explicit(&ctx->sel_manual_flags, 0u, memory_order_relaxed);
        atomic_store_explicit(&ctx->sel_caller_tag, 0u, memory_order_relaxed);
        atomic_store_explicit(&ctx->sel_c0, 0u, memory_order_relaxed);
    }
    atomic_fetch_add_explicit(&ctx->hook_calls, 1u, memory_order_relaxed);
    if (msg_id != ZF_BR_MSG_REQ_SELECT || sl_raw == NULL) {
        atomic_store_explicit(&ctx->last_why, ZF_BR_WHY_NOT_SELECT, memory_order_relaxed);
        return orig(msg_id, sl_raw);
    }
    if (atomic_load_explicit(&ctx->stopping, memory_order_acquire) != 0u) {
        br_set_why(ctx, is_select, ZF_BR_WHY_STOPPING);
        atomic_fetch_add_explicit(&ctx->passes, 1u, memory_order_relaxed);
        return orig(msg_id, sl_raw);
    }
    mode = atomic_load_explicit(&ctx->mode, memory_order_acquire);
    if (mode == (uint32_t)Z8_FP_MODE_OFF) {
        br_set_why(ctx, is_select, ZF_BR_WHY_OFF);
        atomic_fetch_add_explicit(&ctx->passes, 1u, memory_order_relaxed);
        return orig(msg_id, sl_raw);
    }
    if (mode != (uint32_t)Z8_FP_MODE_LEFTMOST && mode != (uint32_t)Z8_FP_MODE_RIGHTMOST &&
        mode != (uint32_t)Z8_FP_MODE_REID) {
        br_set_why(ctx, is_select, ZF_BR_WHY_BAD_MODE);
        atomic_fetch_add_explicit(&ctx->passes, 1u, memory_order_relaxed);
        return orig(msg_id, sl_raw);
    }
    /* LV/REID policy only on the commit-capable caller (FUN_40fb0e28, LR
     * 0x40fb0e78). FUN_40fb2aac (LR 0x40fb2aec) invokes 0x04150009 without a
     * following commit/clear; editing SL there would leave stray rank edits. */
    if (caller_lr != 0u && (uint64_t)caller_lr != ZF_BR_COMMIT_CALLER_RET) {
        uint32_t tag = ((uint64_t)caller_lr == ZF_BR_NONCOMMIT_CALLER_RET) ? 1u : 2u;
        atomic_store_explicit(&ctx->sel_caller_tag, tag, memory_order_relaxed);
        br_set_why(ctx, is_select, ZF_BR_WHY_FOREIGN_CALLER);
        atomic_fetch_add_explicit(&ctx->passes, 1u, memory_order_relaxed);
        return orig(msg_id, sl_raw);
    }

#if !ZF_BRIDGE_HOST_TEST
    if ((uintptr_t)sl_raw != (uintptr_t)ZF_BR_SELECTION_LIST) {
        /* Only the verified shared SelectionList buffer may be edited. */
        br_set_why(ctx, is_select, ZF_BR_WHY_BAD_LIST);
        atomic_fetch_add_explicit(&ctx->skips, 1u, memory_order_relaxed);
        return orig(msg_id, sl_raw);
    }
#endif
    sl = (z8_selection_list_t *)sl_raw;
    c0 = sl->count;
    atomic_store_explicit(&ctx->sel_c0, (uint32_t)c0, memory_order_relaxed);
    if (c0 >= 1 && c0 <= (int32_t)Z8_MAX_SELECTION_ENTRIES) {
        am0 = sl->entries[0].action_mode;
        gid0 = sl->entries[0].group_id;
    }
#if !ZF_BRIDGE_HOST_TEST
    if (mode == (uint32_t)Z8_FP_MODE_REID) {
        const z8_subject_db_t *predb =
            (const z8_subject_db_t *)atomic_load_explicit(&ctx->db_ptr, memory_order_acquire);
        int32_t pre_sel = *(volatile const int32_t *)(uintptr_t)ZF_BR_SS_SELECTED_GID;
        inj_st.armed = 0;
        inj_view.src_cmd = (volatile uint32_t *)(uintptr_t)ZF_BR_INJ_SNAP_CMD;
        inj_view.src_slot = (volatile int32_t *)(uintptr_t)ZF_BR_INJ_SNAP_SLOT;
        inj_view.src_gid = (volatile int32_t *)(uintptr_t)ZF_BR_INJ_SNAP_GID;
        inj_view.ss_cmd = (volatile uint32_t *)(uintptr_t)ZF_BR_SS_SWITCH_CMD;
        inj_view.ss_slot = (volatile int32_t *)(uintptr_t)ZF_BR_SS_SWITCH_SLOT;
        inj_view.ss_gid = (volatile int32_t *)(uintptr_t)ZF_BR_SS_DIRECT_GID;
        inj_view.ss_reason = (volatile uint32_t *)(uintptr_t)ZF_BR_SS_MANUAL_WHY;
        inj_view.main_track = (volatile uint32_t *)(uintptr_t)ZF_BR_SS_MAIN_TRACK;
        inj_view.prev_snap = (volatile uint32_t *)(uintptr_t)ZF_BR_SS_PREV_SNAP;
        inj_ready = zf_bridge_inj_prepare(ctx, mode, predb, pre_sel, &inj_view, &inj_st);
    }
#endif
    ret = orig(msg_id, sl_raw);
#if !ZF_BRIDGE_HOST_TEST
    if (inj_ready) {
        zf_bridge_inj_finish(&inj_view, &inj_st);
    }
#endif

    if (!zf_bridge_list_valid(sl)) {
        atomic_store_explicit(&ctx->sel_sl_count, (uint32_t)sl->count, memory_order_relaxed);
        br_set_why(ctx, is_select, ZF_BR_WHY_BAD_LIST);
        atomic_fetch_add_explicit(&ctx->skips, 1u, memory_order_relaxed);
        return ret;
    }
    atomic_store_explicit(&ctx->sel_sl_count, (uint32_t)sl->count, memory_order_relaxed);
    if (sl->count == c0 && sl->entries[0].action_mode == am0 &&
        sl->entries[0].group_id == gid0) {
        /* Either the callback did not refill SL or the refill is byte-identical
         * at the snapshot point: conservatively do not touch ranks. */
        br_set_why(ctx, is_select, ZF_BR_WHY_NOT_REFILLED);
        atomic_fetch_add_explicit(&ctx->skips, 1u, memory_order_relaxed);
        return ret;
    }
#if ZF_BRIDGE_HOST_TEST
    mo = atomic_load_explicit(&ctx->manual_override, memory_order_relaxed);
    mr = atomic_load_explicit(&ctx->manual_reason, memory_order_relaxed);
    sc = atomic_load_explicit(&ctx->switch_cmd, memory_order_relaxed);
#else
    mo = *(volatile const uint32_t *)(uintptr_t)ZF_BR_SS_MANUAL_OVR;
    mr = *(volatile const uint32_t *)(uintptr_t)ZF_BR_SS_MANUAL_WHY;
    sc = *(volatile const uint32_t *)(uintptr_t)ZF_BR_SS_SWITCH_CMD;
#endif
    atomic_store_explicit(&ctx->sel_manual_flags,
                          (mo & 0xFFu) | ((mr & 0xFFu) << 8) | ((sc & 0xFFFFu) << 16),
                          memory_order_relaxed);
    if (zf_bridge_manual_yield(mo, mr, sc)) {
        br_set_why(ctx, is_select, ZF_BR_WHY_MANUAL_YIELD);
        atomic_fetch_add_explicit(&ctx->passes, 1u, memory_order_relaxed);
        return ret;
    }
    db = (const z8_subject_db_t *)atomic_load_explicit(&ctx->db_ptr, memory_order_acquire);
    if (mode == (uint32_t)Z8_FP_MODE_REID) {
        /* REID: promote matched group_id published by the (future) worker.
         * Mailbox is a seqlock; frame freshness uses SubjectDb.frame_id (+0x844). */
        reid_s1 = atomic_load_explicit(&ctx->reid_seq, memory_order_acquire);
        if (reid_s1 == 0u || (reid_s1 & 1u) != 0u) {
            br_set_why(ctx, is_select, ZF_BR_WHY_REID_PENDING);
            atomic_fetch_add_explicit(&ctx->passes, 1u, memory_order_relaxed);
            return ret;
        }
        reid_gid = atomic_load_explicit(&ctx->reid_gid, memory_order_relaxed);
        reid_fid = atomic_load_explicit(&ctx->reid_frame_id, memory_order_relaxed);
        reid_db_pub = atomic_load_explicit(&ctx->reid_db, memory_order_relaxed);
        atomic_thread_fence(memory_order_acquire);
        reid_s2 = atomic_load_explicit(&ctx->reid_seq, memory_order_acquire);
        if (reid_s2 != reid_s1) {
            br_set_why(ctx, is_select, ZF_BR_WHY_REID_PENDING);
            atomic_fetch_add_explicit(&ctx->passes, 1u, memory_order_relaxed);
            return ret;
        }
        atomic_store_explicit(&ctx->sel_gid, reid_gid, memory_order_relaxed);
        if (!db) {
            br_set_why(ctx, is_select, ZF_BR_WHY_REID_STALE);
            atomic_fetch_add_explicit(&ctx->passes, 1u, memory_order_relaxed);
            return ret;
        }
        cur_fid = *(volatile const uint32_t *)((const uint8_t *)db + ZF_BR_DB_FRAME_ID_OFF);
        reid_age = (int32_t)(cur_fid - reid_fid);
        atomic_store_explicit(&ctx->sel_age, reid_age, memory_order_relaxed);
        if (reid_db_pub != 0u && (uintptr_t)db != reid_db_pub) {
            br_set_why(ctx, is_select, ZF_BR_WHY_REID_DB);
            atomic_fetch_add_explicit(&ctx->passes, 1u, memory_order_relaxed);
            return ret;
        }
        if (cur_fid == 0u || reid_fid == 0u ||
            reid_age < ZF_BR_REID_MIN_AGE || reid_age > ZF_BR_REID_MAX_AGE) {
            br_set_why(ctx, is_select, ZF_BR_WHY_REID_STALE);
            atomic_fetch_add_explicit(&ctx->passes, 1u, memory_order_relaxed);
            return ret;
        }
        {
            uint32_t ts = 0u;
            int32_t i;
            int32_t sn = sl->count;
            if (sn > (int32_t)Z8_MAX_SELECTION_ENTRIES) {
                sn = (int32_t)Z8_MAX_SELECTION_ENTRIES;
            }
            for (i = 0; i < sn; ++i) {
                const z8_selection_entry_t *e = &sl->entries[i];
                if (e->group_id == reid_gid) {
                    if (e->action_mode != 0u) {
                        ts = 2u;
                        break;
                    }
                    ts = 1u;
                }
            }
            atomic_store_explicit(&ctx->sel_target_state, ts, memory_order_relaxed);
        }
        rc = zf_bridge_apply_gid_policy(sl, reid_gid);
    } else {
        rc = zf_bridge_apply_extreme_policy(sl, db, mode == (uint32_t)Z8_FP_MODE_RIGHTMOST);
    }
    if (rc == ZF_BR_POLICY_APPLIED) {
        br_set_why(ctx, is_select, ZF_BR_WHY_APPLIED);
        atomic_fetch_add_explicit(&ctx->applied, 1u, memory_order_relaxed);
    } else if (rc == ZF_BR_POLICY_NO_TARGET) {
        br_set_why(ctx, is_select, ZF_BR_WHY_NO_TARGET);
        atomic_fetch_add_explicit(&ctx->skips, 1u, memory_order_relaxed);
    } else if (rc == ZF_BR_POLICY_ALREADY_PRIMARY) {
        br_set_why(ctx, is_select, ZF_BR_WHY_ALREADY_PRIMARY);
        atomic_fetch_add_explicit(&ctx->skips, 1u, memory_order_relaxed);
    } else {
        br_set_why(ctx, is_select, ZF_BR_WHY_POLICY_ERR);
        atomic_fetch_add_explicit(&ctx->skips, 1u, memory_order_relaxed);
    }
    zf_dmb_ish();
    return ret;
}
zf_bridge_ctx_t *zf_bridge_global(void)
{
    return &g_bridge;
}

void zf_bridge_set_mode(uint32_t mode)
{
    uint32_t prev = atomic_load_explicit(&g_bridge.mode, memory_order_acquire);
    atomic_store_explicit(&g_bridge.mode, mode, memory_order_release);
    if (prev != mode) {
        atomic_store_explicit(&g_bridge.applied, 0u, memory_order_relaxed);
        atomic_store_explicit(&g_bridge.select_calls, 0u, memory_order_relaxed);
        atomic_store_explicit(&g_bridge.last_select_why, 0u, memory_order_relaxed);
        atomic_store_explicit(&g_bridge.sel_gid, -1, memory_order_relaxed);
        atomic_store_explicit(&g_bridge.sel_target_state, 0u, memory_order_relaxed);
        atomic_store_explicit(&g_bridge.sel_sl_count, 0u, memory_order_relaxed);
        atomic_store_explicit(&g_bridge.sel_age, 0, memory_order_relaxed);
        atomic_store_explicit(&g_bridge.sel_manual_flags, 0u, memory_order_relaxed);
        atomic_store_explicit(&g_bridge.sel_caller_tag, 0u, memory_order_relaxed);
        atomic_store_explicit(&g_bridge.sel_c0, 0u, memory_order_relaxed);
        atomic_store_explicit(&g_bridge.inj_attempts, 0u, memory_order_relaxed);
        atomic_store_explicit(&g_bridge.inj_last_cmd, ZF_BR_INJ_UNSET, memory_order_relaxed);
        atomic_store_explicit(&g_bridge.inj_last_reason, ZF_BR_INJ_UNSET, memory_order_relaxed);
        atomic_store_explicit(&g_bridge.inj_rej_head, 0u, memory_order_relaxed);
        atomic_store_explicit(&g_bridge.inj_rej_src_cmd, 0u, memory_order_relaxed);
        atomic_store_explicit(&g_bridge.inj_cmd_mask, 0u, memory_order_relaxed);
    }
}
void zf_bridge_set_stopping(uint32_t stopping)
{
    atomic_store_explicit(&g_bridge.stopping, stopping ? 1u : 0u, memory_order_release);
}

void zf_bridge_set_db_ptr(uintptr_t db)
{
    atomic_store_explicit(&g_bridge.db_ptr, db, memory_order_release);
}

static inline uintptr_t zf_bridge_capture_lr(void)
{
#if defined(__aarch64__)
    uintptr_t lr;
    __asm__ volatile("mov %0, x30" : "=r"(lr) :: "memory");
    return lr;
#else
    return 0u; /* host tests call dispatch_with_caller directly */
#endif
}

static uint64_t zf_bridge_hook_entry(uint32_t msg_id, void *sl)
{
    /* Original callback pointer is fixed and verified before the swap; never
     * re-read the slot (cv_self may be freed on a mode switch). */
    zf_bridge_orig_fn orig = (zf_bridge_orig_fn)(uintptr_t)ZF_BR_SS_DISPATCH_VA;
    uintptr_t caller_lr = zf_bridge_capture_lr();
    return zf_bridge_dispatch_with_caller(&g_bridge, orig, msg_id, sl, caller_lr);
}

uint64_t zf_bridge_dispatch(zf_bridge_ctx_t *ctx, zf_bridge_orig_fn orig,
                            uint32_t msg_id, void *sl_raw)
{
    return zf_bridge_dispatch_with_caller(ctx, orig, msg_id, sl_raw, 0u);
}

int zf_bridge_dram_window_ok(uint64_t ptr, uint64_t bytes)
{
    if (bytes == 0u || bytes > (ZF_BR_DRAM_HI - ZF_BR_DRAM_LO)) {
        return 0;
    }
    if (ptr >= ZF_BR_DRAM_LO && ptr <= ZF_BR_DRAM_HI - bytes) {
        return 1;
    }
    if (ptr >= ZF_BR_DRAM_ALIAS_LO && ptr <= ZF_BR_DRAM_ALIAS_HI - bytes) {
        return 1;
    }
    return 0;
}

int zf_bridge_translated_page_ok(uint64_t va, uint64_t pa_page)
{
    if ((pa_page & UINT64_C(0xFFF)) != 0u) {
        return 0;
    }
    if (va >= ZF_BR_DRAM_LO && va < ZF_BR_DRAM_HI) {
        return pa_page >= ZF_BR_DRAM_LO && pa_page < ZF_BR_DRAM_HI;
    }
    if (va >= ZF_BR_DRAM_ALIAS_LO && va < ZF_BR_DRAM_ALIAS_HI) {
        uint64_t expect = (va - UINT64_C(0x400000000)) & UINT64_C(0x0000FFFFFFFFF000);
        return pa_page == expect;
    }
    return 0;
}

static const zf_bridge_record_t g_cv_records[ZF_BR_RECORD_COUNT] = {
    { UINT64_C(0x0A02932B30), 0x201u },
    { UINT64_C(0x0A02933958), 0x200u },
    { UINT64_C(0x0A02934780), 0x215u },
    { UINT64_C(0x0A029355A8), 0x214u },
    { UINT64_C(0x0A029363D0), 0x203u },
    { UINT64_C(0x0A029371F8), 0x202u },
    { UINT64_C(0x0A02938020), 0x204u },
    { UINT64_C(0x0A02938E48), 0x216u },
    { UINT64_C(0x0A02939C70), 0x205u },
    { UINT64_C(0x0A0293AA98), 0x219u },
    { UINT64_C(0x0A0293BAF0), 0x218u },
    { UINT64_C(0x0A0293CB48), 0x217u },
    { UINT64_C(0x0A0293DBA0), 0x21Au },
    { UINT64_C(0x0A0293EBF8), 0x21Bu },
    { UINT64_C(0x0A0293F5C0), 0x20Au },
    { UINT64_C(0x0A02940618), 0x209u },
    { UINT64_C(0x0A02941670), 0x208u },
    { UINT64_C(0x0A029426C8), 0x207u },
    { UINT64_C(0x0A02943720), 0x206u },
    { UINT64_C(0x0A02944778), 0x211u },
    { UINT64_C(0x0A029457D0), 0x210u },
    { UINT64_C(0x0A02946828), 0x20Fu },
    { UINT64_C(0x0A02947880), 0x20Cu },
    { UINT64_C(0x0A029488D8), 0x20Bu },
    { UINT64_C(0x0A02949930), 0x20Du },
    { UINT64_C(0x0A0294A988), 0x20Eu },
    { UINT64_C(0x0A0294B350), 0x21Cu }
};

const zf_bridge_record_t *zf_bridge_records(uint32_t *count)
{
    if (count) {
        *count = ZF_BR_RECORD_COUNT;
    }
    return g_cv_records;
}

uint32_t zf_bridge_record_id_for_addr(uint64_t addr)
{
    uint32_t i;
    for (i = 0u; i < ZF_BR_RECORD_COUNT; ++i) {
        if (g_cv_records[i].addr == addr) {
            return g_cv_records[i].id;
        }
    }
    return 0u;
}

int zf_bridge_ctor_obj_usable(uint64_t obj, uint64_t rec)
{
    if ((obj & 7u) != 0u) {
        return 0;
    }
    if (!zf_bridge_dram_window_ok(obj, ZF_BR_REC_OBJ_BYTES)) {
        return 0;
    }
    return zf_bridge_record_id_for_addr(rec) != 0u;
}

uintptr_t zf_bridge_sanitize_db_ptr(uint64_t dbp)
{
    if ((dbp & 7u) != 0u || !zf_bridge_dram_window_ok(dbp, ZF_BR_DB_BYTES)) {
        return 0u;
    }
    return (uintptr_t)dbp;
}

static zf_bridge_ptr_check_fn g_ptr_check;

void zf_bridge_set_ptr_check(zf_bridge_ptr_check_fn fn)
{
    g_ptr_check = fn;
}

uintptr_t zf_bridge_sanitize_db_ptr_checked(uint64_t dbp, zf_bridge_ptr_check_fn check)
{
    uintptr_t sane = zf_bridge_sanitize_db_ptr(dbp);
    if (sane == 0u || !check) {
        return 0u;
    }
    return check((uint64_t)sane, ZF_BR_DB_BYTES) ? sane : 0u;
}

#if !ZF_BRIDGE_HOST_TEST
typedef void (*zf_bridge_ctor_fn)(void *reg_struct, void *obj);

/* Runs in firmware CV task context instead of FUN_40faeb60 (record+0x20).
 * Leaf-like: call original constructor, validate obj, CAS [obj+0x40] stock ->
 * hook. No locks, allocation, FP/SIMD or Fenestra service calls. If
 * FUN_40cc9948 frees the object right after the constructor, the hook pointer
 * is left in freed memory exactly like the stock 0x410B7910 pointer was. */
static void zf_bridge_ctor_hook(void *reg_struct, void *obj)
{
    zf_bridge_ctor_fn orig = (zf_bridge_ctor_fn)(uintptr_t)ZF_BR_REC_CTOR_VA;
    uintptr_t o = (uintptr_t)obj;
    uint64_t rec;
    uint32_t expect_id;
    uint32_t mode;
    uint64_t *slot;
    uint64_t cur;
    uint64_t expected;

    orig(reg_struct, obj);
    if (o == 0u) {
        return;
    }
    mode = atomic_load_explicit(&g_bridge.mode, memory_order_acquire);
    if (!zf_bridge_mode_wants_hook(mode)) {
        return;
    }
    if ((o & 7u) != 0u || !zf_bridge_dram_window_ok((uint64_t)o, ZF_BR_REC_OBJ_BYTES)) {
        return;
    }
    rec = *(volatile const uint64_t *)(o + 0x10u);
    expect_id = zf_bridge_record_id_for_addr(rec);
    if (expect_id == 0u) {
        return;
    }
    if (*(volatile const uint32_t *)(uintptr_t)(rec + 4u) != expect_id) {
        return;
    }
    slot = (uint64_t *)(o + 0x40u);
    cur = *(volatile const uint64_t *)slot;
    if (cur != ZF_BR_SS_DISPATCH_VA) {
        return;
    }
    expected = ZF_BR_SS_DISPATCH_VA;
    (void)__atomic_compare_exchange_n(slot, &expected,
                                      (uint64_t)(uintptr_t)&zf_bridge_hook_entry,
                                      0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
}

/* Validate each explicit record (id, size, constructor) by readback, then CAS
 * record+0x20 stock constructor -> zf_bridge_ctor_hook. Records whose id/size
 * do not read back are skipped (not registered/initialised on this camera
 * state); a validated record that neither holds the stock constructor nor the
 * wrapper fails the pass. Retried by the caller on every poll tick. */
static uint32_t zf_bridge_install_ctor_hooks(void)
{
    uint32_t i;
    uint32_t validated = 0u;
    uint32_t patched = 0u;
    uint32_t failed = 0u;

    for (i = 0u; i < ZF_BR_RECORD_COUNT; ++i) {
        uint64_t addr = g_cv_records[i].addr;
        uint32_t id;
        uint32_t size;
        uint64_t ctor;
        uint64_t expected;

        if (!zf_bridge_dram_window_ok(addr, 0x58u)) {
            continue;
        }
        id = *(volatile const uint32_t *)(uintptr_t)(addr + 4u);
        if (id != g_cv_records[i].id) {
            continue;
        }
        size = *(volatile const uint32_t *)(uintptr_t)(addr + 0x10u);
        if (size != 0x5188u) {
            continue;
        }
        validated++;
        ctor = *(volatile const uint64_t *)(uintptr_t)(addr + 0x20u);
        if (ctor == (uint64_t)(uintptr_t)&zf_bridge_ctor_hook) {
            patched++;
            continue;
        }
        if (ctor != ZF_BR_REC_CTOR_VA) {
            failed++;
            continue;
        }
        expected = ZF_BR_REC_CTOR_VA;
        if (__atomic_compare_exchange_n((uint64_t *)(uintptr_t)(addr + 0x20u), &expected,
                                        (uint64_t)(uintptr_t)&zf_bridge_ctor_hook,
                                        0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            patched++;
        } else if (expected == (uint64_t)(uintptr_t)&zf_bridge_ctor_hook) {
            patched++;
        } else {
            failed++;
        }
    }
    if (failed != 0u) {
        return ZF_BR_POLL_PATCH_FAILED;
    }
    if (validated == 0u) {
        return ZF_BR_POLL_BAD_RECORD;
    }
    if (patched != validated) {
        return ZF_BR_POLL_WAIT_SELF;
    }
    return ZF_BR_POLL_HOOKED;
}

/* Also adopt an already-existing, live cv_self object (one constructed before
 * the record constructors were patched, e.g. stable across frames). Requires
 * the same slot pointer + record to be seen on two consecutive 100 ms polls,
 * rejects the allocator free-list signature, and validates the fixed
 * reg_struct fields copied by FUN_40faeb60 (+0x48/+0x50). Transient/freed
 * blocks observed on 2027-01-01 fail these checks and are never written. */
static uint64_t g_adopt_self;
static uint64_t g_adopt_rec;

__attribute__((noinline)) static int zf_bridge_try_hook_current_self(void)
{
    uint64_t self = *(volatile const uint64_t *)(uintptr_t)ZF_BR_CV_SELF_PTR;
    uint64_t q0;
    uint64_t q8;
    uint64_t rec;
    uint64_t slot_val;
    uint32_t expect_id;
    uint64_t *slot;
    uint64_t expected;

    if (self == 0u || (self & 7u) != 0u ||
        !zf_bridge_dram_window_ok(self, ZF_BR_REC_OBJ_BYTES)) {
        g_adopt_self = 0u;
        g_adopt_rec = 0u;
        return 0;
    }
    q0 = *(volatile const uint64_t *)(uintptr_t)self;
    q8 = *(volatile const uint64_t *)(uintptr_t)(self + 8u);
    if (q0 == self - 0x10u && q8 == self - 0x10u) {
        g_adopt_self = 0u;
        g_adopt_rec = 0u;
        return 0;
    }
    rec = *(volatile const uint64_t *)(uintptr_t)(self + 0x10u);
    expect_id = zf_bridge_record_id_for_addr(rec);
    if (expect_id == 0u ||
        *(volatile const uint32_t *)(uintptr_t)(rec + 4u) != expect_id) {
        g_adopt_self = 0u;
        g_adopt_rec = 0u;
        return 0;
    }
    if (*(volatile const uint64_t *)(uintptr_t)(self + 0x48u) != UINT64_C(0x0A04A14C30) ||
        *(volatile const uint64_t *)(uintptr_t)(self + 0x50u) != UINT64_C(0x0A04A15FC8)) {
        g_adopt_self = 0u;
        g_adopt_rec = 0u;
        return 0;
    }
    slot = (uint64_t *)(uintptr_t)(self + 0x40u);
    slot_val = *(volatile const uint64_t *)slot;
    if (slot_val == (uint64_t)(uintptr_t)&zf_bridge_hook_entry) {
        g_adopt_self = 0u;
        g_adopt_rec = 0u;
        return 1;
    }
    if (slot_val != ZF_BR_SS_DISPATCH_VA) {
        g_adopt_self = 0u;
        g_adopt_rec = 0u;
        return 0;
    }
    if (g_adopt_self != self || g_adopt_rec != rec) {
        g_adopt_self = self;
        g_adopt_rec = rec;
        return 0;
    }
    expected = ZF_BR_SS_DISPATCH_VA;
    g_adopt_self = 0u;
    g_adopt_rec = 0u;
    if (__atomic_compare_exchange_n(slot, &expected,
                                    (uint64_t)(uintptr_t)&zf_bridge_hook_entry,
                                    0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE) ||
        expected == (uint64_t)(uintptr_t)&zf_bridge_hook_entry) {
        atomic_store_explicit(&g_bridge.cv_self, (uintptr_t)self, memory_order_release);
        atomic_store_explicit(&g_bridge.slot_addr, (uintptr_t)slot, memory_order_release);
        return 1;
    }
    return 0;
}
#endif

uint32_t zf_bridge_poll(void)
{
#if ZF_BRIDGE_HOST_TEST
    return ZF_BR_POLL_WAIT_SELF;
#else
    uint32_t mode;
    uint32_t st;

    /* Publish the SubjectDb pointer snapshot on every poll (even in Off mode),
     * but only if it is 8-aligned and the whole 0x41F40 B DB fits in DRAM
     * (0x0A window or its 0x0E VA alias; preflight observed 0x0E21580600). */
    {
        uint64_t dbp = *(volatile const uint64_t *)(uintptr_t)ZF_BR_DB_PTR_SLOT;
        /* Gate 0x0A/0x0E DB pointers by the injected module-EL1 translation
         * probe (preflight only proved the debug task could read 0x0E). */
        zf_bridge_set_db_ptr(zf_bridge_sanitize_db_ptr_checked(dbp, g_ptr_check));
    }

    if (atomic_load_explicit(&g_bridge.stopping, memory_order_acquire) != 0u) {
        return atomic_load_explicit(&g_bridge.poll_state, memory_order_relaxed);
    }
    mode = atomic_load_explicit(&g_bridge.mode, memory_order_acquire);
    if (!zf_bridge_mode_wants_hook(mode)) {
        /* Off / invalid: do not install a new hook. */
        if (atomic_load_explicit(&g_bridge.installed, memory_order_acquire) == 0u) {
            atomic_store_explicit(&g_bridge.poll_state, ZF_BR_POLL_WAIT_SELF, memory_order_release);
            return ZF_BR_POLL_WAIT_SELF;
        }
        atomic_store_explicit(&g_bridge.poll_state, ZF_BR_POLL_HOOKED, memory_order_release);
        return ZF_BR_POLL_HOOKED;
    }
    /* v2.6: patch mode-record constructors (record+0x20) instead of polling
     * the short-lived heap cv_self slot 0x0A03CDB330. Re-validate every poll
     * (idempotent 27-entry readback; re-CAS if stock, clear installed if a
     * validated constructor became foreign) so a re-registered record can
     * never silently lose the hook while the UI still says Hooked. */
    st = zf_bridge_install_ctor_hooks();
    if (st == ZF_BR_POLL_HOOKED) {
        if (atomic_load_explicit(&g_bridge.installed, memory_order_acquire) == 0u) {
            atomic_store_explicit(&g_bridge.installed, 1u, memory_order_release);
        }
        (void)zf_bridge_try_hook_current_self();
    } else {
        atomic_store_explicit(&g_bridge.installed, 0u, memory_order_release);
    }
    atomic_store_explicit(&g_bridge.poll_state, st, memory_order_release);
    return st;
#endif
}

void zf_bridge_status(uint32_t *installed, uint32_t *poll_state, uint32_t *why,
                      uint32_t *calls, uint32_t *applied, uint32_t *skips)
{
    if (installed) {
        *installed = atomic_load_explicit(&g_bridge.installed, memory_order_acquire);
    }
    if (poll_state) {
        *poll_state = atomic_load_explicit(&g_bridge.poll_state, memory_order_acquire);
    }
    if (why) {
        *why = atomic_load_explicit(&g_bridge.last_why, memory_order_acquire);
    }
    if (calls) {
        *calls = atomic_load_explicit(&g_bridge.hook_calls, memory_order_acquire);
    }
    if (applied) {
        *applied = atomic_load_explicit(&g_bridge.applied, memory_order_acquire);
    }
    if (skips) {
        *skips = atomic_load_explicit(&g_bridge.skips, memory_order_acquire);
    }
}

void zf_bridge_select_status(const zf_bridge_ctx_t *ctx, zf_bridge_select_diag_t *out)
{
    if (!out) {
        return;
    }
    if (!ctx) {
        out->calls = 0u;
        out->why = 0u;
        out->gid = -1;
        out->target_state = 0u;
        out->sl_count = 0u;
        out->age = 0;
        out->manual_flags = 0u;
        out->caller_tag = 0u;
        out->c0 = 0u;
        return;
    }
    out->calls = atomic_load_explicit(&ctx->select_calls, memory_order_acquire);
    out->why = atomic_load_explicit(&ctx->last_select_why, memory_order_acquire);
    out->gid = atomic_load_explicit(&ctx->sel_gid, memory_order_acquire);
    out->target_state = atomic_load_explicit(&ctx->sel_target_state, memory_order_acquire);
    out->sl_count = atomic_load_explicit(&ctx->sel_sl_count, memory_order_acquire);
    out->age = atomic_load_explicit(&ctx->sel_age, memory_order_acquire);
    out->manual_flags = atomic_load_explicit(&ctx->sel_manual_flags, memory_order_acquire);
    out->caller_tag = atomic_load_explicit(&ctx->sel_caller_tag, memory_order_acquire);
    out->c0 = atomic_load_explicit(&ctx->sel_c0, memory_order_acquire);
}
