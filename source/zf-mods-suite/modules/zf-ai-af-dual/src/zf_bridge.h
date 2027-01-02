/* SPDX-License-Identifier: GPL-3.0-only
 * zf_bridge.h - Zf C3.01 bridge for the ported z8-extended SubjectPolicy v2.
 *
 * Zf-side localization (Ghidra run02 index, source sha 0b536313...89f8; stock
 * EG build/qemu-inputs-20261117/eg-original.bin):
 *   - FUN_40fbe668 (ROM VA 0x40FBE668) is the Zf commitSubjectSelection
 *     counterpart: it reads the same 0x48 B commit context (frame_id +0x00,
 *     timestamp +0x08, prev_primary +0x10, prev_secondary[2] +0x18..+0x27,
 *     db +0x28, banks +0x30, selection_list +0x38, status +0x40), validates
 *     the same 0xB84 B selection list (count 1..32, rank==2 max 1 -> -7,
 *     rank==1 max 2 -> -8, input_cat<14 -> -2, gid<26 -> -3) and applies it
 *     to the same SubjectDb layout (groups @ db+0x20 stride 0x50,
 *     bank stride 0x4AC8, banks @ db+0x848).
 *   - The function entry prologue is 4 relocatable instructions; we shadow-
 *     map ROM page 0x40FBE000 to our own RAM copy and replace the 16-byte
 *     prologue with movz/movk x16 / br x16 -> zf_commit_gate, which calls
 *     zf_bridge_commit(ctx) (runs SubjectPolicy v2 on the selection list)
 *     then executes the displaced prologue and resumes at 0x40FBE678.
 */
#ifndef ZF_BRIDGE_H
#define ZF_BRIDGE_H

#include <stdint.h>

#include "aiaf_port_config.h"
#include "aiaf_core.h"
#include "z8_subject_policy_v2_abi.h"

#define ZF_BRIDGE_PAGE_VA       UINT64_C(0x40FBE000)
#define ZF_BRIDGE_COMMIT_VA     UINT64_C(0x40FBE668)
#define ZF_BRIDGE_COMMIT_OFF    0x668u
#define ZF_BRIDGE_COMMIT_RESUME UINT64_C(0x40FBE678)

/* Hook B1 (AF packet optimizer) Zf hook point:
 *   - FUN_410b7910 packs the 0x1D28 B AF targets packet via FUN_410c3034
 *     (same field/entry layout as z8_af_subject_packet_t) and dispatches it
 *     through the RAM function-pointer slot 0x0A04A06D50 (stock 0x40FF79EC)
 *     with message 0x04140002. We CAS that slot to zf_ss_msg_gate, which
 *     runs z8_hook_b1_on_af_packet(payload) before chaining to stock. */
#define ZF_SS_MSG_SLOT_VA       UINT64_C(0x0A04A06D50)
#define ZF_SS_DISPATCH_STOCK    UINT64_C(0x40FF79EC)
#define ZF_MSG_AF_TARGETS       UINT32_C(0x04140002)
#define ZF_AF_TARGETS_PACKER_VA UINT64_C(0x410C3034)

/* Zf SubjectSelectService state object (same offsets as Z8 SS_STATE):
 *   FUN_410b7910 uses x19/x20/x26 = 0x0A04A06CF8 and accesses +0x1564,
 *   +0x1B44 (AF area mode), +0x1BC0 (Q12 rect i16[4]), +0x1C08, +0x1C38,
 *   +0x85D8, +0x8824, +0x8830 (grid x/y i16[2]); FUN_410bac08 uses the same
 *   base for +0x1B44/+0x1BC0. Read-only area fields are attached to the
 *   policy/B1 host envs (manual/cache fields stay NULL, see report §5). */
#define ZF_SS_STATE_VA          UINT64_C(0x0A04A06CF8)
#define ZF_SS_AF_AREA_MODE_OFF  0x1B44u
#define ZF_SS_AF_AREA_Q12_OFF   0x1BC0u
#define ZF_SS_AF_GRID_XY_OFF    0x8830u

/* Zf 37x25 PDAF depth ring (static base DAT_a04a175a8, 0x0A04A175A8):
 *   FUN_410c6cb0 -> FUN_410c7b0c(&DAT_a04a175a8, 0xfa000): stores base at
 *   global 0x0A04B1F3C8, 10-slot ring at base+0x1514 stride 0x1D34, next-write
 *   slot index at base+0x1391C (0..9; stock advances index BEFORE filling the
 *   slot, so idx-1 may be in-progress; resolver uses previous completed slot
 *   (idx+8)%10). Slot: u32 key +0x00, u16 +0x04, grid
 *   at +0x08 (0xE84 B). Writer FUN_410c7df4, consumers FUN_410baa9c /
 *   FUN_410cccdc. Grid matches z8_pdaf_depth_grid_t: header +0, depth_val
 *   i16[25][37] +0x004, depth_bin u8[25][37] +0x73E, invalid_flag u8[25][37]
 *   +0xADB, cols i16 +0xE78 (37), rows i16 +0xE7A (25), origin_x +0xE7C,
 *   origin_y +0xE7E, cell_w +0xE80, cell_h +0xE82 (same as Z8 except Z8's
 *   header labels +0xE78/+0xE7A geom_pad0/1). */
#define ZF_PDAF_RING_BASE_VA        UINT64_C(0x0A04A175A8)
#define ZF_PDAF_RING_PTR_GLOBAL_VA  UINT64_C(0x0A04B1F3C8)
#define ZF_PDAF_RING_IDX_OFF        0x1391Cu
#define ZF_PDAF_RING_SLOT_OFF       0x1514u
#define ZF_PDAF_RING_SLOT_STRIDE    0x1D34u
#define ZF_PDAF_RING_SLOT_COUNT     10u
#define ZF_PDAF_SLOT_GRID_OFF       0x0008u
#define ZF_PDAF_GRID_COLS_OFF       0x0E78u
#define ZF_PDAF_GRID_ROWS_OFF       0x0E7Au
#define ZF_PDAF_GRID_CELL_W_OFF     0x0E80u
#define ZF_PDAF_GRID_CELL_H_OFF     0x0E82u
#define ZF_PDAF_GRID_COLS           37u
#define ZF_PDAF_GRID_ROWS           25u

/* Zf C3.01 Occlusion Coast inputs (localized from local Zf EG run02 index +
 * Z8 C3.11 reference image; see evidence/zf-c301-coast-inputs-*.json):
 *   - CV motion/gyro state: Z8 writer 0x40FED730 / getter 0x40FED7D8 / clear
 *     0x40FED7F0 on 0x0A03BD4D08 maps 1:1 (same instruction logic and 0/1/2/3
 *     state machine) to Zf 0x40FB3BEC / 0x40FB3C94 / 0x40FB3CAC on
 *     0x0A03CDD928 (CV object +0x27F8; Zf inserts the 6x4 DMA pointer table
 *     at +0x2738..+0x27F7).
 *   - L4 AF in-focus latch: Z8 state machine 0x40E117F0 on 0x0A037DBED0 maps
 *     to Zf 0x40E11CE0 on 0x0A0392C790 (same field offsets: u16 state @+0,
 *     +1 flag, +2 byte, +12 counter, +16/+20 window, +24 limit, +32/+40 ptrs);
 *     byte +0 is set to 1 at 0x40E11DF4 and cleared at 0x40E11E84.
 *   - Zf L4 copy function 0x40E00CC0 (= Z8 0x40DFF928) memcpy(0x2B68) from
 *     0x0A039271A8 to 0x0A03924640; L4 grid rect candidate 0x0A03929D38.
 *     The B1->L4 post-copy hook is NOT installed in v10; these two addresses
 *     are recorded for a later version.
 *   - SS manual/frame fields (same SS object 0x0A04A06CF8 / helper
 *     0x0A04A14A38 as Z8; plugin/zf-face-priority reports 05/11): manual
 *     override +0x1564, manual reason +0x159C, switch cmd +0x8824,
 *     helper latch +0x138 (low byte), helper frame rect +0x1C.
 *   - SubjectDb pointer global 0x0A03CDCE98 (FUN_40fb2df0 returns value).
 */
#define ZF_CV_GYRO_STATE_VA      UINT64_C(0x0A03CDD928)
#define ZF_L4_AF_IN_FOCUS_VA     UINT64_C(0x0A0392C790)
#define ZF_L4_HDR_VA             UINT64_C(0x0A03924640)
#define ZF_L4_STAGING_VA         UINT64_C(0x0A039271A8)
/* v11 correction: 0x0A03929D38 is NOT a u16[4] grid rectangle. Byte-level
 * Zf disassembly shows 0x0A03929D34/38/3C/40 are four int8 fields (initialized
 * 0xFF at 0x40E08870.. and read with ldrsb/clamp at 0x40E0BF14..). Therefore
 * zf_bridge.c passes NULL for l4_grid_rect4 and the sync uses the existing
 * coordinate-mismatch DX fallback until a real Zf grid rect is localized. */
#define ZF_SS_MANUAL_ACTIVE_VA   UINT64_C(0x0A04A14B70)
#define ZF_SS_MANUAL_OVERRIDE_VA UINT64_C(0x0A04A0825C)
#define ZF_SS_MANUAL_REASON_VA   UINT64_C(0x0A04A08294)
#define ZF_SS_SWITCH_CMD_VA      UINT64_C(0x0A04A0F51C)
#define ZF_SS_FRAME_RECT_VA      UINT64_C(0x0A04A14A54)
#define ZF_SUBJECT_DB_PTR_VA     UINT64_C(0x0A03CDCE98)
#define ZF_MANUAL_LATCH_LEASE_US UINT64_C(6000000)

/* Zf C3.01 L4 copy stage (FUN_40e00cc0):
 *   0x40E00D24 mov w2,#0x2b68 ; 0x40E00D28 bl memcpy(0x0A03924640, 0x0A039271A8)
 *   0x40E00D2C mov w2,#0x54   ; mov x0,x22 ; mov x1,x20 ; bl memcpy
 *   0x40E00D3C resume.
 * The B1->L4 post-copy hook (default OFF, session switch) shadows page
 * 0x40E00000 and patches the four instructions at 0x40E00D2C with a branch
 * to zf_l4_gate. The gate replays those four instructions, calls
 * zf_bridge_l4_post_copy() (no-op unless L4 writeback is active), then jumps
 * to 0x40E00D3C. */
#define ZF_L4_PAGE_VA           UINT64_C(0x40E00000)
#define ZF_L4_HOOK_VA           UINT64_C(0x40E00D2C)
#define ZF_L4_HOOK_OFF          0xD2Cu
#define ZF_L4_RESUME_VA         UINT64_C(0x40E00D3C)
#define ZF_L4_COPY_MOV_W        UINT32_C(0x52856D02) /* 0x40E00D24 mov w2,#0x2b68 */
#define ZF_L4_COPY_BL_W         UINT32_C(0x9410F216) /* 0x40E00D28 bl 0x4123d580 */
#define ZF_L4_COPY_BL_51AIAF    UINT32_C(0x97ED12AE) /* 0x40E00D28 bl 0x409457e0 (51-ai-af) */
#define ZF_L4_HOOK_W0           UINT32_C(0x52800A82) /* 0x40E00D2C mov w2,#0x54 */
#define ZF_L4_HOOK_W1           UINT32_C(0xAA1603E0) /* 0x40E00D30 mov x0,x22 */
#define ZF_L4_HOOK_W2           UINT32_C(0xAA1403E1) /* 0x40E00D34 mov x1,x20 */
#define ZF_L4_HOOK_W3           UINT32_C(0x9410F212) /* 0x40E00D38 bl 0x4123d580 */
#define ZF_L4_RESUME_WORD       UINT32_C(0xD28B2F08) /* 0x40E00D3C mov x8,#0x5978 */

/* Stock prologue of FUN_40fbe668 (first 4 instructions at entry). */
#define ZF_BRIDGE_PROLOGUE_W0   UINT32_C(0xD101C3FF) /* sub sp, sp, #0x70        */
#define ZF_BRIDGE_PROLOGUE_W1   UINT32_C(0xA9016FFC) /* stp x28, x27, [sp, #0x10] */
#define ZF_BRIDGE_PROLOGUE_W2   UINT32_C(0xA90267FA) /* stp x26, x25, [sp, #0x20] */
#define ZF_BRIDGE_PROLOGUE_W3   UINT32_C(0xA9035FF8) /* stp x24, x23, [sp, #0x30] */

/* Bridge install/status codes. */
#define ZF_BRIDGE_OK            0
#define ZF_BRIDGE_ERR_STATE     (-1)
#define ZF_BRIDGE_ERR_PREIMAGE  (-2)
#define ZF_BRIDGE_ERR_NO_PAGE   (-3)
#define ZF_BRIDGE_ERR_MMU       (-4)
#define ZF_BRIDGE_ERR_VERIFY    (-5)

void zf_bridge_reset(void);
void zf_bridge_shutdown(void);
void zf_bridge_apply_cfg(const ExtAfOptCfg *cfg);
void zf_bridge_commit(void *ctx);

/* Installs the commit hook (AArch64 module only; host build returns ERR_STATE).
 * Returns ZF_BRIDGE_OK on success or a negative error code. */
int zf_bridge_install(void);
int zf_bridge_installed(void);
int zf_bridge_last_error(void);
int zf_bridge_enabled(void);
uint32_t zf_bridge_policy_calls(void);
const z8_subject_policy_state_t *zf_bridge_policy_state(void);

/* Hook B1 (AF packet optimizer) via SS message slot 0x0A04A06D50. */
int zf_bridge_b1_install(void);
void zf_bridge_note_b1_install(int rc);
int zf_bridge_b1_installed(void);
int zf_bridge_b1_last_error(void);
uint32_t zf_bridge_b1_gate_calls(void);
const Z8AfB1State *zf_bridge_b1_state(void);
void zf_bridge_b1_apply_packet(z8_af_subject_packet_t *pkt);
uint64_t zf_ss_msg_gate(uint64_t msg, uint64_t a1, uint64_t a2, uint64_t a3);

/* Pure helpers (host-tested): verify stock prologue and build the patched
 * 4 KiB shadow copy with the 16-byte absolute branch stub at offset 0x668. */
int zf_bridge_verify_stock_page(const uint8_t page[4096]);
int zf_bridge_build_shadow_page(uint8_t dst[4096], const uint8_t src[4096],
                                uintptr_t gate_addr);

/* L4 post-copy hook (default OFF at bridge init; v13 UI persists the row
 * preference in AIAF_L4.CFG and calls zf_bridge_set_l4_writeback() after
 * AFOPT load; the 64 B ZAF1 v1 AFOPT format is unchanged). */
int zf_bridge_verify_l4_stock_page(const uint8_t page[4096]);
int zf_bridge_build_l4_shadow_page(uint8_t dst[4096], const uint8_t src[4096],
                                   uintptr_t gate_addr);
int zf_bridge_l4_install(void);
void zf_bridge_note_l4_install(int rc);
/* Pure policy helper: a failed commit install that allocated any shadow pool
 * page must never be retried (the persistent pool must not leak or remap). */
int zf_bridge_commit_failure_is_permanent(int rc, uint32_t used_before,
                                          uint32_t used_after);
void zf_bridge_set_l4_writeback(int on);
int zf_bridge_l4_requested(void);
int zf_bridge_l4_installed(void);
int zf_bridge_l4_active(void);
int zf_bridge_l4_attempted(void);
int zf_bridge_l4_last_error(void);
uint32_t zf_bridge_l4_gate_calls(void);
uint32_t zf_bridge_l4_hook_calls(void);
uint32_t zf_bridge_l4_sync_hits(void);
uint32_t zf_bridge_l4_eye_floor_hits(void);
void zf_bridge_l4_post_copy(void);
#if !defined(__aarch64__)
/* Host tests only: bind synthetic L4 header/grid buffers; mbox/telem stay in
 * zf_bridge.c and are inspectable through the two accessors below. */
void zf_bridge_test_set_l4_buffers(uint8_t *hdr, const uint16_t *grid);
z8_b1_l4_sync_mbox_t *zf_bridge_test_l4_mbox(void);
z8_b1_l4_sync_telem_t *zf_bridge_test_l4_telem(void);
#endif

/* Zf PDAF depth-grid resolver. Pure helpers are host-tested; the memory read
 * path exists only in the AArch64 build (host build resolves NULL). */
int32_t zf_bridge_depth_slot_from_index(uint32_t next_index);
int zf_bridge_validate_depth_grid(const void *grid);
const void *zf_bridge_depth_grid_resolve(void);
#if !defined(__aarch64__)
void zf_bridge_test_set_depth_grid(const void *grid); /* host tests only */
#endif

/* Occlusion Coast bridge helpers (host-tested pure parts + runtime). */
uint8_t zf_bridge_manual_active_step(uint8_t latch, uint64_t now_us, uint64_t *lease_start);
uint32_t zf_bridge_manual_override_pred(uint32_t override_state, uint32_t reason);
int zf_bridge_valid_dram_ptr(uint64_t p);

/* Snapshot/UI diagnostics block (fixed layout, non-static symbol; also
 * decoded by offline QEMU heap snapshots). */
typedef struct zf_aiaf_diag {
    uint32_t magic;            /* 0x5A494146 */
    uint32_t version;          /* 5 (v11 L4 tail; v12 removes Wave2 fields) */
    uint32_t installed;
    uint32_t enabled;
    uint32_t last_error;       /* two's complement negative error code */
    uint32_t gate_calls;       /* gate entries while enabled */
    uint32_t policy_calls;     /* policy hook_calls */
    uint32_t bypass_disabled;
    uint32_t bypass_empty;
    uint32_t profile;
    uint32_t feature_mask;
    uint32_t promotions;
    uint32_t invariant_demotes;
    uint32_t state_magic;
    uint32_t state_version;
    uint32_t reserved;
    uint32_t b1_installed;
    uint32_t b1_enabled;
    uint32_t b1_last_error;
    uint32_t b1_gate_calls;
    uint32_t b1_state_magic;
    uint32_t b1_feature_mask;
    uint32_t b1_bypass_disabled;
    uint32_t reserved2;
    uint32_t depth_grid_checks;
    uint32_t depth_grid_b1_ok;
    uint32_t depth_grid_pol_ok;
    uint32_t depth_grid_last_slot; /* 0..9, or 0xFFFFFFFF */
    /* v10 (diag version 3): appended tail, v9 prefix offsets unchanged. */
    uint32_t gyro_state_last;      /* last sampled cv_gyro_state (0..3) */
    uint32_t af_in_focus_last;     /* last sampled l4_af_in_focus (0/1) */
    uint32_t manual_yield_calls;   /* policy+B1 manual bypass deltas */
    uint32_t coast_refresh_hits;   /* b1_state.coast_refresh_hits */
    uint32_t subject_db_valid;     /* 1 when live SubjectDb ptr passed to B1 */
    uint32_t manual_override_mirror; /* 2 only when real override==2 && reason==2 */
    uint32_t reserved3;
    /* v11 tail (diag version 4 -> v12 version 5 removed Wave2 fields). */
    uint32_t l4_requested;         /* session UI switch */
    uint32_t l4_installed;         /* shadow page + gate installed */
    uint32_t l4_active;            /* gate calls z8_l4_post_copy_sync() */
    uint32_t l4_last_error;        /* two's complement negative error code */
    uint32_t l4_gate_calls;        /* zf_l4_gate C wrapper entries */
    uint32_t l4_hook_calls;        /* upstream telemetry l4_hook_calls */
    uint32_t l4_sync_hits;         /* upstream telemetry l4_sync_hits */
    uint32_t l4_eye_floor_hits;    /* upstream telemetry l4_eye_floor_hits */
} zf_aiaf_diag_t;
#define ZF_AIAF_DIAG_MAGIC UINT32_C(0x5A494146)
extern volatile zf_aiaf_diag_t g_zf_aiaf_diag;

/* Internal helpers shared between zf_bridge.c and zf_mmu_shadow.c. */
void zf_bridge_note_install(int rc);
int  zf_mmu_install_commit_hook(void);
int  zf_mmu_install_l4_hook(void);
uint32_t zf_mmu_shadow_used(void);

#endif /* ZF_BRIDGE_H */
