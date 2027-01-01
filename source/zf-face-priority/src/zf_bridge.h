/* SPDX-License-Identifier: GPL-3.0-only
 * zf_bridge.h - Zf C3.01 subject-selection bridge (mode-record constructor hook).
 *
 * Firmware chain (reports 03/04/09/15, verified by raw instructions):
 *   27 CV mode records (ids 0x200..0x21c except 0x212/0x213)
 *     record+0x10 = object size 0x5188
 *     record+0x20 = FUN_40faeb60 (shared constructor)
 *   FUN_40cc9948(id) allocates the cv_self object, sets obj+0x10 = record,
 *     then calls record+0x20(reg_struct, obj).
 *   FUN_40faeb60 copies reg_struct into obj+0x30..0x57 (so
 *     obj+0x40 = FUN_410b7910, the SS callback dispatch) and writes
 *     *(u64*)0x0A03CDB330 = obj.
 *   [obj+0x40](0x04150009, &0x0A03CDBAE0) is called by FUN_40fb0e28 and
 *     FUN_40fb2b2c (both are entries in the mode record's handler list and
 *     take param_1 = obj); FUN_40fb0e28 then calls FUN_40fbe668 (commit).
 * Runtime probing (2027-01-01) showed cv_self is NOT a stable pointer: the
 * 0x0A03CDB330 slot points to objects that are constructed and freed
 * repeatedly, so v2.5's 100 ms poll + CAS on [cv_self+0x40] reported
 * BAD_RECORD (error 3) and could write freed blocks.
 * v2.6: patch record+0x20 (stock FUN_40faeb60) for every validated CV mode
 * record to zf_bridge_ctor_hook(), which calls the original constructor and
 * then swaps [obj+0x40] to zf_bridge_hook_entry() synchronously before the
 * object can be used. Record patches are validated by readback, installed
 * once from zf_bridge_poll() and pinned until reboot (Off = pass-through in
 * dispatch and wrapper). The old 0x0A03CDB330 polling path is removed.
 *
 * The SelectionList / SubjectDb / SelectionEntry layouts are the Z8 layouts
 * (z8_subject_select_abi.h) whose field offsets were verified on Zf in report 03.
 */
#ifndef ZF_BRIDGE_H
#define ZF_BRIDGE_H

#include <stdint.h>

#include "z8_subject_select_abi.h"

/* Zf C3.01 firmware constants (reports 02/03/04). */
#define ZF_BR_CV_STATE_BASE   UINT64_C(0x0A03CDB130) /* CvAlgorithm state base */
#define ZF_BR_SELECTION_LIST  UINT64_C(0x0A03CDBAE0) /* base + 0x9B0, 0xB84 B */
#define ZF_BR_DB_PTR_SLOT     UINT64_C(0x0A03CDCE98) /* base + 0x1D68 -> db*  */
#define ZF_BR_CV_CB_MIRROR    UINT64_C(0x0A03CDB328) /* base + 0x1F8 = cb copy*/
#define ZF_BR_CV_SELF_PTR     UINT64_C(0x0A03CDB330) /* base + 0x200 -> cv_self*/
#define ZF_BR_SS_DISPATCH_VA  UINT64_C(0x410B7910)   /* FUN_410b7910          */
#define ZF_BR_COMMIT_FN_VA    UINT64_C(0x40FBE668)   /* FUN_40fbe668          */
/* Return addresses (LR) after the known [cv_self+0x40] call sites for
 * msg 0x04150009 (report 12):
 *   FUN_40fb0e28 @0x40fb0e74 blr x8 -> 0x40fb0e78 (commit path: apply policy)
 *   FUN_40fb2aac @0x40fb2ae8 blr x8 -> 0x40fb2aec (no commit/clear: pass through) */
#define ZF_BR_COMMIT_CALLER_RET    UINT64_C(0x40FB0E78)
#define ZF_BR_NONCOMMIT_CALLER_RET UINT64_C(0x40FB2AEC)
#define ZF_BR_MSG_REQ_SELECT  0x04150009u            /* CV -> SS REQ_SELECT   */
#define ZF_BR_DB_FRAME_ID_OFF 0x844u                 /* SubjectDb.frame_id (Zf FUN_40fb52b0 uses +0x844) */
#define ZF_BR_REID_MIN_AGE    (-2)                   /* allowed (cur_fid - reid_fid) range */
#define ZF_BR_REID_MAX_AGE    8
#define ZF_BR_REC_FIRST       UINT64_C(0x0A0293AA98) /* v2.5 range lo (history) */
#define ZF_BR_REC_LAST        UINT64_C(0x0A0294C3A8) /* v2.5 range hi (history) */
#define ZF_BR_REC_CTOR_VA     UINT64_C(0x40FAEB60)   /* FUN_40faeb60 (record+0x20) */
#define ZF_BR_REC_OBJ_BYTES   UINT64_C(0x5188)       /* cv_self allocation size */
#define ZF_BR_RECORD_COUNT    27u                    /* explicit CV record table */
#define ZF_BR_DRAM_LO         UINT64_C(0x0A00000000)
#define ZF_BR_DRAM_HI         UINT64_C(0x0A40000000)
/* Zf firmware also exposes DRAM through the 0x0E VA alias window (preflight
 * 2027-01-01: SubjectDb pointer 0x0E21580600 translates to phys 0x0A21580600).
 * Both windows are accepted for the SubjectDb pointer; ZF_BR_REC_* stays 0x0A. */
#define ZF_BR_DRAM_ALIAS_LO   UINT64_C(0x0E00000000)
#define ZF_BR_DRAM_ALIAS_HI   UINT64_C(0x0E40000000)
#define ZF_BR_DB_BYTES        UINT64_C(0x41F40)

/* SubjectSelect state (SS_STATE base 0x0A04A06CF8, Zf offsets match Z8). */
#define ZF_BR_SS_STATE_BASE   UINT64_C(0x0A04A06CF8)
#define ZF_BR_SS_MANUAL_OVR   UINT64_C(0x0A04A0825C) /* +0x1564 manual override state */
#define ZF_BR_SS_MANUAL_GID   UINT64_C(0x0A04A08260) /* +0x1568 manual lock gid      */
#define ZF_BR_SS_MANUAL_WHY   UINT64_C(0x0A04A08294) /* +0x159C manual switch reason */
#define ZF_BR_SS_SWITCH_CMD   UINT64_C(0x0A04A0F51C) /* +0x8824 switch command       */
#define ZF_BR_SS_SWITCH_SLOT  UINT64_C(0x0A04A0F520) /* +0x8828 switch slot          */
#define ZF_BR_SS_RUN_STATE    UINT64_C(0x0A04A0F514) /* +0x881C 2 = SS running       */
#define ZF_BR_SS_SELECTED_GID UINT64_C(0x0A04A08900) /* +0x1C08 selected group id    */
#define ZF_BR_SS_DIRECT_GID   UINT64_C(0x0A04A0F524) /* +0x882C direct target gid    */
#define ZF_BR_SS_MAIN_TRACK   UINT64_C(0x0A04A08830) /* +0x1B38 main track block (0x100 B) */
#define ZF_BR_SS_PREV_SNAP    UINT64_C(0x0A04A0F778) /* +0x8A80 prev-track snapshot (0x100 B) */
/* Global input snapshot copied into SS by thunk_FUN_40e25dd8 at the start of
 * FUN_410b7910 case 0x04150009 (Zf C3.01; raw disasm FUN_40e25dd8:
 * x21 = 0x0A03A0B350, x20 = x21 + 0x278 = 0x0A03A0B5C8, cmd [x21,#0x408]).
 * Writing these fields just before orig() makes the stock copy deliver
 * switch_cmd=6 + direct_target_gid (cmd6) to the SS callback. */
#define ZF_BR_INJ_SNAP_CMD     UINT64_C(0x0A03A0B758) /* snapshot +0x190 switch_cmd   */
#define ZF_BR_INJ_SNAP_SLOT    UINT64_C(0x0A03A0B75C) /* snapshot +0x194 switch_slot  */
#define ZF_BR_INJ_SNAP_GID     UINT64_C(0x0A03A0B760) /* snapshot +0x198 direct gid   */

typedef uint64_t (*zf_bridge_orig_fn)(uint32_t msg_id, void *sl);

/* Why codes for zf_bridge_dispatch (telemetry / host tests). */
enum {
    ZF_BR_WHY_NONE = 0u,
    ZF_BR_WHY_NOT_SELECT = 1u,
    ZF_BR_WHY_OFF = 2u,
    ZF_BR_WHY_STOPPING = 3u,
    ZF_BR_WHY_REID_PENDING = 4u,
    ZF_BR_WHY_BAD_MODE = 5u,
    ZF_BR_WHY_BAD_LIST = 6u,
    ZF_BR_WHY_NOT_REFILLED = 7u,
    ZF_BR_WHY_NO_TARGET = 8u,
    ZF_BR_WHY_ALREADY_PRIMARY = 9u,
    ZF_BR_WHY_APPLIED = 10u,
    ZF_BR_WHY_POLICY_ERR = 11u,
    ZF_BR_WHY_MANUAL_YIELD = 12u,
    ZF_BR_WHY_REID_STALE = 13u,
    ZF_BR_WHY_FOREIGN_CALLER = 14u,
    ZF_BR_WHY_REID_DB = 15u /* mailbox published against a different SubjectDb pointer */
};

/* Return codes for zf_bridge_apply_extreme_policy. */
enum {
    ZF_BR_POLICY_APPLIED = 1,
    ZF_BR_POLICY_NO_TARGET = 0,
    ZF_BR_POLICY_ALREADY_PRIMARY = 2,
    ZF_BR_POLICY_INVALID = -1
};

/* cmd6 injection gate outcomes (CTL_INJ_DIAG r<code>). */
enum {
    ZF_BR_INJ_OK = 0u,
    ZF_BR_INJ_BAD_MODE = 1u,
    ZF_BR_INJ_MAILBOX = 2u,
    ZF_BR_INJ_BAD_GROUP = 3u,
    ZF_BR_INJ_NO_PART = 4u,
    ZF_BR_INJ_NO_HEAD = 5u,
    ZF_BR_INJ_SRC_CMD = 6u,
    ZF_BR_INJ_SINGLE = 7u,
    ZF_BR_INJ_TORN = 8u,
    ZF_BR_INJ_UNSET = 0xFFFFFFFFu
};

/* Poll codes (zf_bridge_poll). */
enum {
    ZF_BR_POLL_HOOKED = 0u,
    ZF_BR_POLL_WAIT_SELF = 1u,
    ZF_BR_POLL_BAD_SELF = 2u,
    ZF_BR_POLL_BAD_RECORD = 3u,
    ZF_BR_POLL_BAD_ID = 4u,
    ZF_BR_POLL_BAD_SLOT = 5u,
    ZF_BR_POLL_CAS_FAILED = 6u,
    ZF_BR_POLL_BAD_CTOR = 7u,
    ZF_BR_POLL_PATCH_FAILED = 8u
};

/* Explicit CV mode record table (address, record+0x04 id), sorted by address.
 * Enumerated from the local EG image: 27 records share constructor FUN_40faeb60,
 * ids 0x200..0x21c except 0x212/0x213. v2.5's contiguous range + id whitelist
 * missed the 9 low records (ids 0x200..0x205, 0x214..0x216). */
typedef struct zf_bridge_record {
    uint64_t addr;
    uint32_t id;
} zf_bridge_record_t;

const zf_bridge_record_t *zf_bridge_records(uint32_t *count);
uint32_t zf_bridge_record_id_for_addr(uint64_t addr);

/* True when obj is 8-aligned, the whole 0x5188 B object lies in the 0x0A/0x0E
 * DRAM windows, and rec is one of the 27 explicit CV mode records. */
int zf_bridge_ctor_obj_usable(uint64_t obj, uint64_t rec);

typedef struct zf_bridge_ctx {
    _Atomic uint32_t mode;        /* Z8_FP_MODE_* published by the task */
    _Atomic uint32_t stopping;
    _Atomic uint32_t installed;
    _Atomic uint32_t hook_calls;
    _Atomic uint32_t applied;
    _Atomic uint32_t passes;
    _Atomic uint32_t skips;
    _Atomic uint32_t last_why;
    _Atomic uint32_t poll_state;
    _Atomic uintptr_t db_ptr;     /* *0x0A03CDCE98 snapshot */
    _Atomic uint32_t manual_override; /* host-test injection; device reads SS fields */
    _Atomic uint32_t manual_reason;
    _Atomic uint32_t switch_cmd;
    _Atomic uint32_t reid_seq;      /* seqlock; 0=no result, odd=writing, even=committed */
    _Atomic int32_t reid_gid;       /* matched group_id 0..25 */
    _Atomic uint32_t reid_frame_id; /* SubjectDb frame_id when matched */
    _Atomic uintptr_t reid_db;      /* SubjectDb pointer when matched (0 = legacy/none) */
    _Atomic uintptr_t cv_self;
    _Atomic uintptr_t slot_addr;
    /* Detailed REQ_SELECT diagnostics (non-select hook messages never touch
     * these; see zf_bridge_select_status). */
    _Atomic uint32_t select_calls;
    _Atomic uint32_t last_select_why;
    _Atomic int32_t  sel_gid;
    _Atomic uint32_t sel_target_state; /* 0 absent, 1 action_mode==0, 2 active */
    _Atomic uint32_t sel_sl_count;
    _Atomic int32_t  sel_age;
    _Atomic uint32_t sel_manual_flags; /* override | reason<<8 | switch_cmd<<16 */
    _Atomic uint32_t sel_caller_tag;   /* 0 commit/0, 1 noncommit, 2 other */
    _Atomic uint32_t sel_c0;
    /* v2.15 cmd6 direct-gid injection diagnostics. */
    _Atomic uint32_t inj_attempts;    /* verified injections since reset/mode change */
    _Atomic uint32_t inj_last_cmd;    /* last source snapshot cmd read in REID commit */
    _Atomic uint32_t inj_last_reason; /* last gate result; UNSET = no REID commit yet */
    _Atomic uint32_t inj_rej_head;    /* count of r5 (no active HeadInd) rejects */
    _Atomic uint32_t inj_rej_src_cmd; /* count of r6 (source cmd != 0) rejects */
    _Atomic uint32_t inj_cmd_mask;    /* bit n set when source switch_cmd n seen in REID commit */
} zf_bridge_ctx_t;

void zf_bridge_reset(zf_bridge_ctx_t *ctx);

/* Shape validation of a Zf SelectionList (Z8 layout): count 1..32, ranks
 * 0/1/2 with <=1 primary and <=2 secondary, action_mode in {0,1,2},
 * group_id 0..25, input_cat < 14 for non-zero action_mode entries. */
int zf_bridge_list_valid(const z8_selection_list_t *sl);

/* Resolve a human FaceInd/HeadInd center X from SubjectDb (fallback entry rect). */
int zf_bridge_resolve_face_cx(const z8_subject_db_t *db,
                              const z8_selection_entry_t *entry, int32_t *out_cx);

/* LEFTMOST (pick_rightmost=0) / RIGHTMOST (1) safe rank swap. Returns one of
 * ZF_BR_POLICY_*. Only writes target +0x38/+0x3c/+0x50 and old primary
 * +0x38/+0x50 while preserving the commit invariants. */
int zf_bridge_apply_extreme_policy(z8_selection_list_t *sl,
                                   const z8_subject_db_t *db, int pick_rightmost);

/* REID policy: promote the entry with group_id == target_gid (highest rank
 * entry wins; single-entry list allowed). Same invariants as extreme policy. */
int zf_bridge_apply_gid_policy(z8_selection_list_t *sl, int32_t target_gid);

/* Worker -> hook result mailbox (seqlock; gid 0..25, frame_id = SubjectDb frame_id). */
void zf_bridge_reid_publish(zf_bridge_ctx_t *ctx, int32_t gid, uint32_t frame_id);
void zf_bridge_reid_publish_db(zf_bridge_ctx_t *ctx, int32_t gid, uint32_t frame_id,
                               uintptr_t db_ptr);
void zf_bridge_reid_clear(zf_bridge_ctx_t *ctx);

/* Pure dispatch core with caller LR gating (report 12): apply L/R/REID
 * policy only when caller_lr is 0 (legacy host-test path) or equals
 * ZF_BR_COMMIT_CALLER_RET (0x40fb0e78, FUN_40fb0e28 commit path); any other
 * nonzero LR (e.g. 0x40fb2aec FUN_40fb2aac no-commit path) forwards orig
 * unchanged with ZF_BR_WHY_FOREIGN_CALLER. */
uint64_t zf_bridge_dispatch_with_caller(zf_bridge_ctx_t *ctx, zf_bridge_orig_fn orig,
                                        uint32_t msg_id, void *sl_raw, uintptr_t caller_lr);

/* Legacy wrapper: caller_lr = 0 (host tests / old callers; policy applies). */
uint64_t zf_bridge_dispatch(zf_bridge_ctx_t *ctx, zf_bridge_orig_fn orig,
                            uint32_t msg_id, void *sl_raw);

/* Manual L/R yield predicate (Z8 A1 anti-fight semantics): yield when
 * manual_override==2 && manual_reason==2, or switch_cmd in {2,3,6,9}. */
int zf_bridge_manual_yield(uint32_t override_state, uint32_t reason, uint32_t switch_cmd);

/* Returns 1 when the mode needs the [cv_self+0x40] pointer-slot hook installed
 * (LEFTMOST, RIGHTMOST or REID); 0 for OFF/invalid. */
int zf_bridge_mode_wants_hook(uint32_t mode);

/* True when [ptr, ptr+bytes) lies entirely in the 0x0A DRAM window or its
 * 0x0E VA alias window. bytes must be nonzero and fit the window. */
int zf_bridge_dram_window_ok(uint64_t ptr, uint64_t bytes);

/* Translation-result predicate for a 4 KiB page (pa_page = PAR & mask).
 * 0x0E VA alias requires the preflight-proven PA page == VA-0x400000000.
 * 0x0A form requires no fault (checked by caller) and PA page inside the
 * 0x0A DRAM window [0x0A00000000, 0x0A40000000) — preflight never translated
 * a 0x0A address, so exact identity is NOT required there. */
int zf_bridge_translated_page_ok(uint64_t va, uint64_t pa_page);

/* 8-aligned SubjectDb pointer sanitizer used by zf_bridge_poll() and the REID
 * frame task; returns 0 when the pointer is not fully inside either window. */
uintptr_t zf_bridge_sanitize_db_ptr(uint64_t dbp);

/* Device-only EL1 translation gate injected by fenestra_native.c
 * (core.translation AT S1E1R probe of base+last page). When set,
 * zf_bridge_poll() publishes the SubjectDb pointer only if check(ptr, size)
 * returns 1; a NULL check fails closed in the checked helper. */
typedef int (*zf_bridge_ptr_check_fn)(uint64_t ptr, uint64_t bytes);
uintptr_t zf_bridge_sanitize_db_ptr_checked(uint64_t dbp, zf_bridge_ptr_check_fn check);
void zf_bridge_set_ptr_check(zf_bridge_ptr_check_fn fn);

/* Device glue. */
zf_bridge_ctx_t *zf_bridge_global(void);
void zf_bridge_set_mode(uint32_t mode);
void zf_bridge_set_stopping(uint32_t stopping);
void zf_bridge_set_db_ptr(uintptr_t db);
uint32_t zf_bridge_poll(void);
void zf_bridge_status(uint32_t *installed, uint32_t *poll_state, uint32_t *why,
                      uint32_t *calls, uint32_t *applied, uint32_t *skips);

/* Diagnostics for the last REQ_SELECT dispatch (msg 0x04150009 with a
 * non-NULL list). Unlike zf_bridge_status()->why, this is NOT overwritten by
 * other hook messages such as 0x04150007 that share the [cv_self+0x40] slot. */
typedef struct zf_bridge_select_diag {
    uint32_t calls;         /* REQ_SELECT calls seen since reset/mode change */
    uint32_t why;           /* last REQ_SELECT why code; 0 = none seen yet */
    int32_t  gid;           /* REID matched gid (or -1) */
    uint32_t target_state;  /* 0 gid absent, 1 present action_mode==0, 2 active */
    uint32_t sl_count;      /* SelectionList count after orig() */
    int32_t  age;           /* REID frame age (cur_fid - reid_fid) */
    uint32_t manual_flags;  /* override | reason<<8 | switch_cmd<<16 */
    uint32_t caller_tag;    /* 0 commit (or host 0), 1 noncommit, 2 other */
    uint32_t c0;            /* SelectionList count before orig() */
} zf_bridge_select_diag_t;

void zf_bridge_select_status(const zf_bridge_ctx_t *ctx, zf_bridge_select_diag_t *out);

/* v2.15: cmd6 direct-gid injection. zf_bridge_inj_prepare() validates the
 * fresh REID mailbox, the target SubjectDb slot (group_id==slot, ACTIVE,
 * not all_parts_expired, active FaceInd/HeadInd, active HeadInd required),
 * source snapshot switch_cmd==0 (AUTO_KEEP), and the single-person skip
 * rule; then writes source gid first and cmd=6 last, re-reads both, and arms
 * the restore state. zf_bridge_inj_finish() restores the source snapshot
 * only if still equal to the injected pair (cmd first, then gid), restores
 * the SS work copy of cmd/slot/gid, and clears the SS manual reason (+0x38)
 * if cmd6 set it to 2. Host tests drive both through zf_bridge_inj_view_t;
 * device dispatch points the view at the fixed Zf addresses. */
typedef struct zf_bridge_inj_view {
    volatile uint32_t *src_cmd;
    volatile int32_t  *src_slot;
    volatile int32_t  *src_gid;
    volatile uint32_t *ss_cmd;
    volatile int32_t  *ss_slot;
    volatile int32_t  *ss_gid;
    volatile uint32_t *ss_reason;
    volatile uint32_t *main_track; /* optional: 64 u32 from SS+0x1B38 */
    volatile uint32_t *prev_snap;  /* optional: 64 u32 to SS+0x8A80; copied only when saved_cmd==0 */
} zf_bridge_inj_view_t;

typedef struct zf_bridge_inj_state {
    int32_t  armed;
    uint32_t saved_cmd;
    int32_t  saved_slot;
    int32_t  saved_gid;
    int32_t  target_gid;
} zf_bridge_inj_state_t;

int zf_bridge_inj_prepare(zf_bridge_ctx_t *ctx, uint32_t mode,
                          const z8_subject_db_t *db, int32_t pre_sel_gid,
                          zf_bridge_inj_view_t *view, zf_bridge_inj_state_t *st);
void zf_bridge_inj_finish(zf_bridge_inj_view_t *view, zf_bridge_inj_state_t *st);

typedef struct zf_bridge_inj_diag {
    uint32_t attempts;
    uint32_t last_cmd;
    uint32_t last_reason;
    uint32_t rej_head;
    uint32_t rej_src_cmd;
    uint32_t cmd_mask;
} zf_bridge_inj_diag_t;

void zf_bridge_inj_status(const zf_bridge_ctx_t *ctx, zf_bridge_inj_diag_t *out);

#endif /* ZF_BRIDGE_H */
