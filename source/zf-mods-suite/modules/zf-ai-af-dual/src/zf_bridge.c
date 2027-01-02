/* SPDX-License-Identifier: GPL-3.0-only
 * zf_bridge.c - Zf C3.01 SubjectPolicy v2 bridge: config mapping, commit gate
 * callback and pure preimage/shadow-page helpers.
 */
#include "zf_bridge.h"

#include <stddef.h>
#include <string.h>

#if defined(__aarch64__)
#include "fenestra_native_hook.h"
#endif

/* Policy runtime state + host env used by the vendored host-branch code. */
static z8_subject_policy_state_t g_pol_state;
static z8_policy_host_env_t g_pol_env;
static z8_policy_v2_host_ext_t g_pol_v2_ext;

static uint32_t g_policy_enabled = 0u;
static uint32_t g_commit_calls = 0u;
static int g_installed = 0;
static int g_last_error = ZF_BRIDGE_ERR_STATE;
static int g_commit_permanent_failure = 0;

/* Hook B1 state + host env (host-branch of z8_hook_b1_af_roi.c). */
static Z8AfB1State g_b1_state;
static z8_af_b1_host_env_t g_b1_env;
static uint32_t g_b1_effective_enabled = 0u;
static uint32_t g_b1_gate_calls = 0u;
static int g_b1_installed = 0;
static int g_b1_error = ZF_BRIDGE_ERR_STATE;

/* Zf PDAF depth-grid resolver counters. */
static uint32_t g_depth_checks = 0u;
static uint32_t g_depth_b1_ok = 0u;
static uint32_t g_depth_pol_ok = 0u;
static uint32_t g_depth_last_slot = 0xFFFFFFFFu;

/* v10: Occlusion Coast input mirrors (Wave2 removed in v12). */
static uint32_t g_manual_override_mirror = 0u;
static uint8_t g_manual_active_mirror = 0u;
static uint64_t g_manual_latch_start_us = 0ULL;
static uint32_t g_manual_yield_calls = 0u;
static uint32_t g_gyro_state_last = 0u;
static uint32_t g_af_in_focus_last = 0u;
static uint32_t g_subject_db_valid = 0u;
static uint32_t g_pol_manual_seen = 0u;
static uint32_t g_b1_manual_seen = 0u;
#if defined(__aarch64__)
static FxNativePointerHook g_b1_hook;
#endif

/* v11/v13: B1->L4 post-copy hook state. Defaults OFF at bridge init so the
 * verified v10 path is unchanged until the UI requests it; v13 persists the
 * preference in AIAF_L4.CFG and restores it after AFOPT load. */
static uint32_t g_l4_requested = 0u;
static uint32_t g_l4_installed = 0u;
static uint32_t g_l4_active = 0u;
static uint32_t g_l4_attempted = 0u;
static int g_l4_error = ZF_BRIDGE_ERR_STATE;
static uint32_t g_l4_gate_calls = 0u;
static z8_b1_l4_sync_mbox_t g_l4_sync_mbox;
static z8_b1_l4_sync_telem_t g_l4_sync_telem;
#if !defined(__aarch64__)
static uint8_t *g_host_l4_hdr = NULL;
static const uint16_t *g_host_l4_grid = NULL;
#endif

volatile zf_aiaf_diag_t g_zf_aiaf_diag;

#if defined(__aarch64__)
/* Monotonic microsecond clock for Occlusion Coast timers (coast_start_us,
 * cap_us expiry, 1.5 s turnaround re-lock) and B1 trace timestamps. Uses the
 * AArch64 generic timer that Fenestra itself reads on Zf (cntpct_el0 /
 * cntfrq_el0; see Fenestra card_boot_native.c / port_lifecycle.c). */
static __attribute__((noinline)) uint64_t zf_now_us(void)
{
    uint64_t cnt, frq;
    __asm__ volatile("isb; mrs %0, cntpct_el0; mrs %1, cntfrq_el0"
                     : "=&r"(cnt), "=r"(frq) :: "memory");
    if (!frq) {
        return 0ULL;
    }
    return (cnt / frq) * UINT64_C(1000000) +
           ((cnt % frq) * UINT64_C(1000000)) / frq;
}
#endif

/* Bounded manual-switch lease: Z8 latch is sticky across frames; Zf
 * SS_HELPER+0x138 low byte is cleared only by cmd 8/reset. Mirroring it
 * directly could permanently shadow Hook B1 after one manual L/R press, so
 * keep it active for at most 6 s (same lease length face-priority uses). */
uint8_t zf_bridge_manual_active_step(uint8_t latch, uint64_t now_us, uint64_t *lease_start)
{
    if (!latch) {
        if (lease_start) {
            *lease_start = 0ULL;
        }
        return 0u;
    }
    /* Fail-safe: if the monotonic clock is unavailable (0), never grant the
     * latch-based yield (the override/reason mirror + switch_cmd still work),
     * instead of pinning lease_start at 0 and yielding forever. */
    if (now_us == 0ULL) {
        return 0u;
    }
    if (!lease_start) {
        return 1u;
    }
    if (*lease_start == 0ULL || now_us < *lease_start) {
        *lease_start = now_us;
        return 1u;
    }
    if (now_us - *lease_start < ZF_MANUAL_LATCH_LEASE_US) {
        return 1u;
    }
    return 0u;
}

/* The upstream host branch hardcodes manual_reason=2, so the mirror must
 * already encode the full Z8 predicate (override==2 && reason==2); otherwise
 * wiring the raw SS override field would yield on every auto-keep frame. */
uint32_t zf_bridge_manual_override_pred(uint32_t override_state, uint32_t reason)
{
    return (override_state == 2u && reason == 2u) ? 2u : 0u;
}

/* Pure pointer-range check matching Z8 b1_valid_dram_ptr(): 0x0A/0x0E
 * windows, low 32 bits < 0x3FFF0000, 8-byte aligned. volatile halves keep
 * the compiler from folding the check into a 0xA00000000 immediate (offline
 * verifier forbids full Z8-range immediates in operands). */
int zf_bridge_commit_failure_is_permanent(int rc, uint32_t used_before,
                                          uint32_t used_after)
{
    return (rc != ZF_BRIDGE_OK && used_after != used_before) ? 1 : 0;
}

int zf_bridge_valid_dram_ptr(uint64_t p)
{
    volatile uint32_t hi = (uint32_t)(p >> 32);
    volatile uint32_t lo = (uint32_t)p;
    if (hi != 0x0Au && hi != 0x0Eu) {
        return 0;
    }
    if (lo >= 0x3FFF0000u) {
        return 0;
    }
    if ((lo & 7u) != 0u) {
        return 0;
    }
    return 1;
}

#if defined(__aarch64__)
static void zf_poll_manual_state(void)
{
    uint32_t ov = __atomic_load_n((const volatile uint32_t *)(uintptr_t)ZF_SS_MANUAL_OVERRIDE_VA,
                                  __ATOMIC_RELAXED);
    uint32_t rs = __atomic_load_n((const volatile uint32_t *)(uintptr_t)ZF_SS_MANUAL_REASON_VA,
                                  __ATOMIC_RELAXED);
    uint16_t lat = __atomic_load_n((const volatile uint16_t *)(uintptr_t)ZF_SS_MANUAL_ACTIVE_VA,
                                   __ATOMIC_RELAXED);
    uint64_t now = zf_now_us();
    uint32_t ovr = zf_bridge_manual_override_pred(ov, rs);
    uint8_t act = zf_bridge_manual_active_step((uint8_t)(lat & 0xFFu), now,
                                               &g_manual_latch_start_us);
    __atomic_store_n(&g_manual_override_mirror, ovr, __ATOMIC_RELAXED);
    __atomic_store_n(&g_manual_active_mirror, act, __ATOMIC_RELAXED);
}

static uint32_t zf_read_gyro_state(void)
{
    return __atomic_load_n((const volatile uint32_t *)(uintptr_t)ZF_CV_GYRO_STATE_VA,
                           __ATOMIC_RELAXED);
}

static uint8_t zf_read_af_in_focus(void)
{
    return __atomic_load_n((const volatile uint8_t *)(uintptr_t)ZF_L4_AF_IN_FOCUS_VA,
                           __ATOMIC_RELAXED);
}

static const void *zf_live_subject_db(void)
{
    uint64_t p = __atomic_load_n((const volatile uint64_t *)(uintptr_t)ZF_SUBJECT_DB_PTR_VA,
                                 __ATOMIC_ACQUIRE);
    return zf_bridge_valid_dram_ptr(p) ? (const void *)(uintptr_t)p : NULL;
}
#endif

static void zf_l4_clear_mbox(void)
{
    __atomic_store_n(&g_l4_sync_mbox.seq, 0u, __ATOMIC_RELAXED);
    __atomic_store_n(&g_l4_sync_mbox.magic, 0u, __ATOMIC_RELAXED);
    __atomic_store_n(&g_l4_sync_mbox.frame_id, 0u, __ATOMIC_RELAXED);
    __atomic_store_n(&g_l4_sync_mbox.flags, 0u, __ATOMIC_RELAXED);
    __atomic_store_n(&g_l4_sync_mbox.final_slot, (int8_t)-1, __ATOMIC_RELAXED);
}

/* z8_af_b1_set_host_env() clears the optional L4 buffers on every B1 packet,
 * so re-attach them whenever L4 writeback is requested. When OFF this leaves
 * the pointers NULL, preserving the exact v10 B1 path (no mbox writes). */
static void zf_l4_attach_buffers(void)
{
    if (__atomic_load_n(&g_l4_requested, __ATOMIC_ACQUIRE) == 0u) {
        return;
    }
#if defined(__aarch64__)
    /* Grid rect pointer intentionally NULL: 0x0A03929D38 is four int8 fields
     * on Zf, not the Z8 u16[4] grid rect (v11 correction). */
    z8_af_b1_set_host_l4_buffers(
        (uint8_t *)(uintptr_t)ZF_L4_HDR_VA,
        NULL,
        &g_l4_sync_mbox,
        &g_l4_sync_telem);
#else
    if (g_host_l4_hdr != NULL) {
        z8_af_b1_set_host_l4_buffers(g_host_l4_hdr, g_host_l4_grid,
                                     &g_l4_sync_mbox, &g_l4_sync_telem);
    }
#endif
}

static void zf_diag_update(void)
{
    g_zf_aiaf_diag.magic = ZF_AIAF_DIAG_MAGIC;
    g_zf_aiaf_diag.version = 5u;
    g_zf_aiaf_diag.installed = (uint32_t)g_installed;
    g_zf_aiaf_diag.enabled = __atomic_load_n(&g_policy_enabled, __ATOMIC_RELAXED);
    g_zf_aiaf_diag.last_error = (uint32_t)g_last_error;
    g_zf_aiaf_diag.gate_calls = __atomic_load_n(&g_commit_calls, __ATOMIC_RELAXED);
    g_zf_aiaf_diag.policy_calls = __atomic_load_n(&g_pol_state.hook_calls, __ATOMIC_RELAXED);
    g_zf_aiaf_diag.bypass_disabled = g_pol_state.bypass_disabled;
    g_zf_aiaf_diag.bypass_empty = g_pol_state.bypass_empty;
    g_zf_aiaf_diag.profile = g_pol_state.profile;
    g_zf_aiaf_diag.feature_mask = g_pol_state.feature_mask;
    g_zf_aiaf_diag.promotions = g_pol_state.promotions;
    g_zf_aiaf_diag.invariant_demotes = g_pol_state.invariant_demotes;
    g_zf_aiaf_diag.state_magic = g_pol_state.magic;
    g_zf_aiaf_diag.state_version = g_pol_state.version;
    g_zf_aiaf_diag.reserved = 0u;
    g_zf_aiaf_diag.b1_installed = (uint32_t)g_b1_installed;
    g_zf_aiaf_diag.b1_enabled = __atomic_load_n(&g_b1_effective_enabled, __ATOMIC_RELAXED);
    g_zf_aiaf_diag.b1_last_error = (uint32_t)g_b1_error;
    g_zf_aiaf_diag.b1_gate_calls = __atomic_load_n(&g_b1_gate_calls, __ATOMIC_RELAXED);
    g_zf_aiaf_diag.b1_state_magic = g_b1_state.magic;
    g_zf_aiaf_diag.b1_feature_mask = __atomic_load_n(&g_b1_state.feature_mask, __ATOMIC_RELAXED);
    g_zf_aiaf_diag.b1_bypass_disabled = g_b1_state.bypass_disabled;
    g_zf_aiaf_diag.reserved2 = 0u;
    g_zf_aiaf_diag.depth_grid_checks = __atomic_load_n(&g_depth_checks, __ATOMIC_RELAXED);
    g_zf_aiaf_diag.depth_grid_b1_ok = __atomic_load_n(&g_depth_b1_ok, __ATOMIC_RELAXED);
    g_zf_aiaf_diag.depth_grid_pol_ok = __atomic_load_n(&g_depth_pol_ok, __ATOMIC_RELAXED);
    g_zf_aiaf_diag.depth_grid_last_slot = __atomic_load_n(&g_depth_last_slot, __ATOMIC_RELAXED);
    g_zf_aiaf_diag.gyro_state_last = __atomic_load_n(&g_gyro_state_last, __ATOMIC_RELAXED);
    g_zf_aiaf_diag.af_in_focus_last = __atomic_load_n(&g_af_in_focus_last, __ATOMIC_RELAXED);
    g_zf_aiaf_diag.manual_yield_calls = __atomic_load_n(&g_manual_yield_calls, __ATOMIC_RELAXED);
    g_zf_aiaf_diag.coast_refresh_hits =
        __atomic_load_n((const uint32_t *)&g_b1_state.coast_refresh_hits, __ATOMIC_RELAXED);
    g_zf_aiaf_diag.subject_db_valid = __atomic_load_n(&g_subject_db_valid, __ATOMIC_RELAXED);
    g_zf_aiaf_diag.manual_override_mirror =
        __atomic_load_n(&g_manual_override_mirror, __ATOMIC_RELAXED);
    g_zf_aiaf_diag.reserved3 = 0u;
    g_zf_aiaf_diag.l4_requested = __atomic_load_n(&g_l4_requested, __ATOMIC_RELAXED);
    g_zf_aiaf_diag.l4_installed = __atomic_load_n(&g_l4_installed, __ATOMIC_RELAXED);
    g_zf_aiaf_diag.l4_active = __atomic_load_n(&g_l4_active, __ATOMIC_RELAXED);
    g_zf_aiaf_diag.l4_last_error = (uint32_t)g_l4_error;
    g_zf_aiaf_diag.l4_gate_calls = __atomic_load_n(&g_l4_gate_calls, __ATOMIC_RELAXED);
    g_zf_aiaf_diag.l4_hook_calls =
        __atomic_load_n((const uint32_t *)&g_l4_sync_telem.l4_hook_calls, __ATOMIC_RELAXED);
    g_zf_aiaf_diag.l4_sync_hits =
        __atomic_load_n((const uint32_t *)&g_l4_sync_telem.l4_sync_hits, __ATOMIC_RELAXED);
    g_zf_aiaf_diag.l4_eye_floor_hits =
        __atomic_load_n((const uint32_t *)&g_l4_sync_telem.l4_eye_floor_hits, __ATOMIC_RELAXED);
}

void zf_bridge_reset(void)
{
    memset(&g_pol_state, 0, sizeof(g_pol_state));
    memset(&g_pol_env, 0, sizeof(g_pol_env));
    memset(&g_pol_v2_ext, 0, sizeof(g_pol_v2_ext));

    z8_subject_policy_init_defaults(&g_pol_state);
    g_pol_state.enabled = 0u;
    g_pol_state.feature_mask = Z8_POL_V2_FEAT_ALL;
    g_pol_state.flags = (uint32_t)Z8_POL_FLAG_DEFAULT_MASK | (uint32_t)Z8_POL_FLAG_STANDALONE_NO_NF;

    /* Host-domain pointers: only the policy state is provided. Optional Z8
     * runtime inputs (AF center SettingDB, PDAF depth grid, VIP state, B1
     * state, L2 trace, gyro, manual switch) stay NULL -> the policy treats
     * them as unavailable/inert instead of touching Z8 fixed DRAM addresses. */
    g_pol_env.pol_state = &g_pol_state;
    memset(&g_b1_state, 0, sizeof(g_b1_state));
    memset(&g_b1_env, 0, sizeof(g_b1_env));
    __atomic_store_n(&g_manual_override_mirror, 0u, __ATOMIC_RELAXED);
    __atomic_store_n(&g_manual_active_mirror, 0u, __ATOMIC_RELAXED);
    g_manual_latch_start_us = 0ULL;
    __atomic_store_n(&g_manual_yield_calls, 0u, __ATOMIC_RELAXED);
    __atomic_store_n(&g_gyro_state_last, 0u, __ATOMIC_RELAXED);
    __atomic_store_n(&g_af_in_focus_last, 0u, __ATOMIC_RELAXED);
    __atomic_store_n(&g_subject_db_valid, 0u, __ATOMIC_RELAXED);
    g_pol_manual_seen = 0u;
    g_b1_manual_seen = 0u;
    memset(&g_l4_sync_mbox, 0, sizeof(g_l4_sync_mbox));
    memset(&g_l4_sync_telem, 0, sizeof(g_l4_sync_telem));
    g_l4_sync_mbox.final_slot = (int8_t)-1;
    __atomic_store_n(&g_l4_requested, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&g_l4_installed, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&g_l4_active, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&g_l4_attempted, 0u, __ATOMIC_RELEASE);
    g_l4_error = ZF_BRIDGE_ERR_STATE;
    __atomic_store_n(&g_l4_gate_calls, 0u, __ATOMIC_RELAXED);
#if !defined(__aarch64__)
    g_host_l4_hdr = NULL;
    g_host_l4_grid = NULL;
#endif
    z8_af_b1_init_defaults(&g_b1_state);
    g_b1_state.enabled = 0u;
    g_b1_state.flags = (uint32_t)Z8_B1_FLAG_DEFAULT_MASK | (uint32_t)Z8_B1_FLAG_STANDALONE_NO_NF;
    g_b1_env.b1_state = &g_b1_state;
    /* Policy -> B1 coast/style handoff (previously left NULL, which disabled
     * pol_sync_b1_coast() and the AF-Style bits read from b1_ro). */
    g_pol_v2_ext.b1_state = &g_b1_state;
#if defined(__aarch64__)
    /* Read-only Zf SS AF-area fields (same offsets as Z8 SS_STATE). */
    g_pol_v2_ext.ss_af_area_q12_rect =
        (int16_t *)(uintptr_t)(ZF_SS_STATE_VA + (uint64_t)ZF_SS_AF_AREA_Q12_OFF);
    g_pol_v2_ext.ss_af_grid_xy =
        (int16_t *)(uintptr_t)(ZF_SS_STATE_VA + (uint64_t)ZF_SS_AF_GRID_XY_OFF);
    g_pol_v2_ext.ss_af_area_mode =
        (const uint32_t *)(uintptr_t)(ZF_SS_STATE_VA + (uint64_t)ZF_SS_AF_AREA_MODE_OFF);
    g_b1_env.ss_af_area_q12_rect =
        (int16_t *)(uintptr_t)(ZF_SS_STATE_VA + (uint64_t)ZF_SS_AF_AREA_Q12_OFF);
    g_b1_env.ss_af_grid_xy =
        (int16_t *)(uintptr_t)(ZF_SS_STATE_VA + (uint64_t)ZF_SS_AF_GRID_XY_OFF);
    /* Occlusion Coast inputs (Zf equivalents localized in v10; see
     * zf_bridge.h and evidence/zf-c301-coast-inputs-*.json). */
    g_pol_env.cv_gyro_state = (uint32_t *)(uintptr_t)ZF_CV_GYRO_STATE_VA;
    g_pol_env.ss_manual_switch_active = &g_manual_active_mirror;
    g_pol_env.ss_manual_override_state = &g_manual_override_mirror;
    g_pol_env.ss_switch_cmd = (uint32_t *)(uintptr_t)ZF_SS_SWITCH_CMD_VA;
    g_pol_env.ss_frame_rect = (int16_t *)(uintptr_t)ZF_SS_FRAME_RECT_VA;
    g_b1_env.cv_gyro_state = (uint32_t *)(uintptr_t)ZF_CV_GYRO_STATE_VA;
    g_b1_env.l4_af_in_focus = (uint8_t *)(uintptr_t)ZF_L4_AF_IN_FOCUS_VA;
    g_b1_env.ss_manual_switch_active = &g_manual_active_mirror;
    g_b1_env.ss_manual_override_state = &g_manual_override_mirror;
    g_b1_env.ss_switch_cmd = (uint32_t *)(uintptr_t)ZF_SS_SWITCH_CMD_VA;
    g_b1_env.ss_frame_rect = (int16_t *)(uintptr_t)ZF_SS_FRAME_RECT_VA;
    /* Monotonic clock so Occlusion Coast caps/expiry work (now_us=0 made the
     * synthetic coast box never expire and disabled 1.5 s turnaround re-lock). */
    g_pol_env.now_us_fn = zf_now_us;
    g_b1_env.now_us_fn = zf_now_us;
#endif
    z8_subject_policy_set_host_env(&g_pol_env);
    z8_subject_policy_v2_set_host_ext(&g_pol_v2_ext);
    z8_af_b1_set_host_env(&g_b1_env);
    zf_l4_attach_buffers();

    __atomic_store_n(&g_policy_enabled, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&g_commit_calls, 0u, __ATOMIC_RELAXED);
    __atomic_store_n(&g_b1_effective_enabled, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&g_b1_gate_calls, 0u, __ATOMIC_RELAXED);
    g_installed = 0;
    g_last_error = ZF_BRIDGE_ERR_STATE;
    g_commit_permanent_failure = 0;
    g_b1_installed = 0;
    g_b1_error = ZF_BRIDGE_ERR_STATE;
    __atomic_store_n(&g_depth_checks, 0u, __ATOMIC_RELAXED);
    __atomic_store_n(&g_depth_b1_ok, 0u, __ATOMIC_RELAXED);
    __atomic_store_n(&g_depth_pol_ok, 0u, __ATOMIC_RELAXED);
    __atomic_store_n(&g_depth_last_slot, 0xFFFFFFFFu, __ATOMIC_RELAXED);
    zf_diag_update();
}

void zf_bridge_apply_cfg(const ExtAfOptCfg *cfg)
{
    uint32_t profile;
    uint32_t enabled;

    if (!cfg) {
        return;
    }
    profile = g_pol_state.profile;
    if (cfg->preset < Z8_AF_PRESET_CUSTOM) {
        aiaf_preset_params(cfg->preset, &profile, NULL, NULL, NULL);
    }
    if (profile > (uint32_t)Z8_POL_PROFILE_FOREGROUND) {
        profile = (uint32_t)Z8_POL_PROFILE_STOCK;
    }
    /* Update only scalar config fields; tracking state stays untouched. */
    __atomic_store_n(&g_pol_state.profile, profile, __ATOMIC_RELEASE);
    __atomic_store_n(&g_pol_state.feature_mask, cfg->pol_feat_mask, __ATOMIC_RELEASE);
    __atomic_store_n(&g_pol_state.flags,
                     (uint32_t)Z8_POL_FLAG_DEFAULT_MASK | (uint32_t)Z8_POL_FLAG_STANDALONE_NO_NF,
                     __ATOMIC_RELEASE);
    enabled = (cfg->master_on && g_installed && cfg->pol_feat_mask != 0u) ? 1u : 0u;
    __atomic_store_n(&g_policy_enabled, enabled, __ATOMIC_RELEASE);
    __atomic_store_n(&g_pol_state.enabled, enabled, __ATOMIC_RELEASE);

    /* Hook B1 config, mirroring upstream z8_allinone_apply_af_ui().
     * Wave2 is abandoned in v12: always strip its mailbox feature bit. */
    {
        uint32_t master = cfg->master_on ? 1u : 0u;
        uint32_t bm = aiaf_effective_b1(cfg->preset, cfg->b1_feat_mask);
        uint32_t b1_en;
        bm &= ~Z8_B1_FEAT_WAVE2_MBOX;
        __atomic_store_n(&g_b1_state.feature_mask, bm, __ATOMIC_RELEASE);
        g_b1_state.body_shrink_pct = 68u;
        g_b1_state.head_shrink_pct = 100u;
        b1_en = (master && (bm & (Z8_B1_FEAT_ALL & ~Z8_B1_FEAT_WAVE2_MBOX)) != 0u) ? 1u : 0u;
        __atomic_store_n(&g_b1_state.enabled, b1_en, __ATOMIC_RELEASE);
        __atomic_store_n(&g_b1_effective_enabled,
                         (b1_en && g_b1_installed) ? 1u : 0u, __ATOMIC_RELEASE);
    }
    zf_diag_update();
}

static int16_t zf_rd_le16(const uint8_t *p)
{
    uint16_t v = (uint16_t)p[0] | (uint16_t)((uint16_t)p[1] << 8);
    return (int16_t)v;
}

int32_t zf_bridge_depth_slot_from_index(uint32_t next_index)
{
    if (next_index >= ZF_PDAF_RING_SLOT_COUNT) {
        return -1;
    }
    /* FUN_410c7b64 advances the index BEFORE filling slot idx-1, so idx-1 may
     * still be in progress. Use the previous completed slot: (idx + 8) % 10. */
    return (int32_t)((next_index + (ZF_PDAF_RING_SLOT_COUNT - 2u)) % ZF_PDAF_RING_SLOT_COUNT);
}

int zf_bridge_validate_depth_grid(const void *grid)
{
    const uint8_t *g = (const uint8_t *)grid;
    int16_t cols, rows, cw, ch;
    if (g == NULL) {
        return 0;
    }
    cols = zf_rd_le16(g + ZF_PDAF_GRID_COLS_OFF);
    rows = zf_rd_le16(g + ZF_PDAF_GRID_ROWS_OFF);
    cw = zf_rd_le16(g + ZF_PDAF_GRID_CELL_W_OFF);
    ch = zf_rd_le16(g + ZF_PDAF_GRID_CELL_H_OFF);
    if (cols != (int16_t)ZF_PDAF_GRID_COLS || rows != (int16_t)ZF_PDAF_GRID_ROWS) {
        return 0;
    }
    if (cw <= 0 || ch <= 0 || cw > 0x7000 || ch > 0x7000) {
        return 0;
    }
    return 1;
}

#if !defined(__aarch64__)
static const void *g_host_depth_grid_test = NULL;
void zf_bridge_test_set_depth_grid(const void *grid)
{
    g_host_depth_grid_test = grid;
}
#endif

const void *zf_bridge_depth_grid_resolve(void)
{
#if defined(__aarch64__)
    const uint64_t *pg = (const uint64_t *)(uintptr_t)ZF_PDAF_RING_PTR_GLOBAL_VA;
    const uint32_t *ip;
    const void *grid;
    uint64_t base;
    uint32_t idx;
    int32_t slot;

    base = __atomic_load_n(pg, __ATOMIC_ACQUIRE);
    if (base != ZF_PDAF_RING_BASE_VA) {
        return NULL;
    }
    ip = (const uint32_t *)(uintptr_t)(base + (uint64_t)ZF_PDAF_RING_IDX_OFF);
    idx = __atomic_load_n(ip, __ATOMIC_ACQUIRE);
    slot = zf_bridge_depth_slot_from_index(idx);
    if (slot < 0) {
        return NULL;
    }
    grid = (const void *)(uintptr_t)(base + (uint64_t)ZF_PDAF_RING_SLOT_OFF +
                                     (uint64_t)(uint32_t)slot * (uint64_t)ZF_PDAF_RING_SLOT_STRIDE +
                                     (uint64_t)ZF_PDAF_SLOT_GRID_OFF);
    if (!zf_bridge_validate_depth_grid(grid)) {
        return NULL;
    }
    __atomic_store_n(&g_depth_last_slot, (uint32_t)slot, __ATOMIC_RELAXED);
    return grid;
#else
    if (g_host_depth_grid_test != NULL &&
        zf_bridge_validate_depth_grid(g_host_depth_grid_test)) {
        return g_host_depth_grid_test;
    }
    return NULL;
#endif
}

void zf_bridge_commit(void *ctx)
{
    if (!ctx) {
        return;
    }
    if (__atomic_load_n(&g_policy_enabled, __ATOMIC_ACQUIRE) == 0u) {
        return;
    }
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    __atomic_fetch_add(&g_commit_calls, 1u, __ATOMIC_RELAXED);
#if defined(__aarch64__)
    zf_poll_manual_state();
    __atomic_store_n(&g_gyro_state_last, zf_read_gyro_state(), __ATOMIC_RELAXED);
#endif
    {
        const void *dg;
        __atomic_fetch_add(&g_depth_checks, 1u, __ATOMIC_RELAXED);
        dg = zf_bridge_depth_grid_resolve();
        g_pol_v2_ext.depth_grid = (const z8_pdaf_depth_grid_t *)dg;
        g_pol_v2_ext.b1_state = &g_b1_state;
        z8_subject_policy_v2_set_host_ext(&g_pol_v2_ext);
        if (dg != NULL) {
            __atomic_fetch_add(&g_depth_pol_ok, 1u, __ATOMIC_RELAXED);
        }
    }
    z8_subject_policy_on_commit((z8_commit_ctx_t *)ctx);
    {
        uint32_t seen = __atomic_load_n((const uint32_t *)&g_pol_state.bypass_manual,
                                        __ATOMIC_RELAXED);
        if (seen > g_pol_manual_seen) {
            __atomic_fetch_add(&g_manual_yield_calls, seen - g_pol_manual_seen,
                               __ATOMIC_RELAXED);
        }
        g_pol_manual_seen = seen;
    }
    zf_diag_update();
}

int zf_bridge_verify_stock_page(const uint8_t page[4096])
{
    uint32_t w0, w1, w2, w3, r0;
    if (!page) {
        return ZF_BRIDGE_ERR_PREIMAGE;
    }
    memcpy(&w0, page + ZF_BRIDGE_COMMIT_OFF + 0u, 4u);
    memcpy(&w1, page + ZF_BRIDGE_COMMIT_OFF + 4u, 4u);
    memcpy(&w2, page + ZF_BRIDGE_COMMIT_OFF + 8u, 4u);
    memcpy(&w3, page + ZF_BRIDGE_COMMIT_OFF + 12u, 4u);
    memcpy(&r0, page + ZF_BRIDGE_COMMIT_OFF + 16u, 4u);
    if (w0 != ZF_BRIDGE_PROLOGUE_W0 || w1 != ZF_BRIDGE_PROLOGUE_W1 ||
        w2 != ZF_BRIDGE_PROLOGUE_W2 || w3 != ZF_BRIDGE_PROLOGUE_W3) {
        return ZF_BRIDGE_ERR_PREIMAGE;
    }
    /* Next instruction after the displaced prologue must be the stock
     * stp x22, x21, [sp, #0x40] (resume target). */
    if (r0 != UINT32_C(0xA90457F6)) {
        return ZF_BRIDGE_ERR_PREIMAGE;
    }
    return ZF_BRIDGE_OK;
}

int zf_bridge_build_shadow_page(uint8_t dst[4096], const uint8_t src[4096],
                                uintptr_t gate_addr)
{
    uint32_t stub[4];
    if (!dst || !src) {
        return ZF_BRIDGE_ERR_STATE;
    }
    if (zf_bridge_verify_stock_page(src) != ZF_BRIDGE_OK) {
        return ZF_BRIDGE_ERR_PREIMAGE;
    }
    if (gate_addr == 0u || (gate_addr >> 48) != 0u) {
        return ZF_BRIDGE_ERR_STATE;
    }
    memcpy(dst, src, 4096u);
    stub[0] = UINT32_C(0xD2800010) | ((uint32_t)(gate_addr & 0xFFFFu) << 5);
    stub[1] = UINT32_C(0xF2A00010) | ((uint32_t)((gate_addr >> 16) & 0xFFFFu) << 5);
    stub[2] = UINT32_C(0xF2C00010) | ((uint32_t)((gate_addr >> 32) & 0xFFFFu) << 5);
    stub[3] = UINT32_C(0xD61F0200);
    memcpy(dst + ZF_BRIDGE_COMMIT_OFF, stub, sizeof(stub));
    return ZF_BRIDGE_OK;
}

/* ------------------------------------------------------------------ */
/* v11 B1 -> L4 post-copy hook (default OFF; session UI switch)        */
/* ------------------------------------------------------------------ */
int zf_bridge_verify_l4_stock_page(const uint8_t page[4096])
{
    uint32_t w[7];
    if (!page) {
        return ZF_BRIDGE_ERR_PREIMAGE;
    }
    memcpy(&w[0], page + ZF_L4_HOOK_OFF - 8u, 4u); /* 0x40E00D24 mov w2,#0x2b68 */
    memcpy(&w[1], page + ZF_L4_HOOK_OFF - 4u, 4u); /* 0x40E00D28 bl memcpy      */
    memcpy(&w[2], page + ZF_L4_HOOK_OFF + 0u, 4u); /* 0x40E00D2C mov w2,#0x54   */
    memcpy(&w[3], page + ZF_L4_HOOK_OFF + 4u, 4u); /* 0x40E00D30 mov x0,x22     */
    memcpy(&w[4], page + ZF_L4_HOOK_OFF + 8u, 4u); /* 0x40E00D34 mov x1,x20     */
    memcpy(&w[5], page + ZF_L4_HOOK_OFF + 12u, 4u);/* 0x40E00D38 bl memcpy      */
    memcpy(&w[6], page + ZF_L4_HOOK_OFF + 16u, 4u);/* 0x40E00D3C resume target  */
    if (w[0] != ZF_L4_COPY_MOV_W ||
        (w[1] != ZF_L4_COPY_BL_W && w[1] != ZF_L4_COPY_BL_51AIAF) ||
        w[2] != ZF_L4_HOOK_W0 || w[3] != ZF_L4_HOOK_W1 ||
        w[4] != ZF_L4_HOOK_W2 || w[5] != ZF_L4_HOOK_W3 ||
        w[6] != ZF_L4_RESUME_WORD) {
        return ZF_BRIDGE_ERR_PREIMAGE;
    }
    return ZF_BRIDGE_OK;
}

int zf_bridge_build_l4_shadow_page(uint8_t dst[4096], const uint8_t src[4096],
                                   uintptr_t gate_addr)
{
    uint32_t stub[4];
    if (!dst || !src) {
        return ZF_BRIDGE_ERR_STATE;
    }
    if (zf_bridge_verify_l4_stock_page(src) != ZF_BRIDGE_OK) {
        return ZF_BRIDGE_ERR_PREIMAGE;
    }
    if (gate_addr == 0u || (gate_addr >> 48) != 0u) {
        return ZF_BRIDGE_ERR_STATE;
    }
    memcpy(dst, src, 4096u);
    stub[0] = UINT32_C(0xD2800010) | ((uint32_t)(gate_addr & 0xFFFFu) << 5);
    stub[1] = UINT32_C(0xF2A00010) | ((uint32_t)((gate_addr >> 16) & 0xFFFFu) << 5);
    stub[2] = UINT32_C(0xF2C00010) | ((uint32_t)((gate_addr >> 32) & 0xFFFFu) << 5);
    stub[3] = UINT32_C(0xD61F0200);
    memcpy(dst + ZF_L4_HOOK_OFF, stub, sizeof(stub));
    return ZF_BRIDGE_OK;
}

void zf_bridge_note_l4_install(int rc)
{
    uint32_t ok = (rc == ZF_BRIDGE_OK) ? 1u : 0u;
    __atomic_store_n(&g_l4_attempted, 1u, __ATOMIC_RELEASE);
    __atomic_store_n(&g_l4_installed, ok, __ATOMIC_RELEASE);
    g_l4_error = rc;
    if (ok && __atomic_load_n(&g_l4_requested, __ATOMIC_ACQUIRE) != 0u) {
        zf_l4_attach_buffers();
        __atomic_store_n(&g_l4_active, 1u, __ATOMIC_RELEASE);
    } else {
        __atomic_store_n(&g_l4_active, 0u, __ATOMIC_RELEASE);
    }
    zf_diag_update();
}

int zf_bridge_l4_install(void)
{
#if defined(__aarch64__)
    int rc;
    if (__atomic_load_n(&g_l4_installed, __ATOMIC_ACQUIRE) != 0u) {
        return ZF_BRIDGE_OK;
    }
    if (__atomic_load_n(&g_l4_attempted, __ATOMIC_ACQUIRE) != 0u) {
        return g_l4_error;
    }
    if (!g_installed || !g_b1_installed) {
        return ZF_BRIDGE_ERR_STATE;
    }
    __atomic_store_n(&g_l4_attempted, 1u, __ATOMIC_RELEASE);
    rc = zf_mmu_install_l4_hook();
    zf_bridge_note_l4_install(rc);
    return rc;
#else
    if (__atomic_load_n(&g_l4_installed, __ATOMIC_ACQUIRE) != 0u) {
        return ZF_BRIDGE_OK;
    }
    if (__atomic_load_n(&g_l4_attempted, __ATOMIC_ACQUIRE) != 0u) {
        return g_l4_error;
    }
    if (!g_installed || !g_b1_installed) {
        return ZF_BRIDGE_ERR_STATE;
    }
    zf_bridge_note_l4_install(ZF_BRIDGE_ERR_STATE);
    return ZF_BRIDGE_ERR_STATE;
#endif
}

void zf_bridge_set_l4_writeback(int on)
{
    uint32_t req = on ? 1u : 0u;
    uint32_t prev = __atomic_exchange_n(&g_l4_requested, req, __ATOMIC_ACQ_REL);
    if (req != 0u) {
        if (prev == 0u) {
            zf_l4_clear_mbox();
        }
        zf_l4_attach_buffers();
        if (__atomic_load_n(&g_l4_installed, __ATOMIC_ACQUIRE) != 0u) {
            __atomic_store_n(&g_l4_active, 1u, __ATOMIC_RELEASE);
        } else {
            __atomic_store_n(&g_l4_active, 0u, __ATOMIC_RELEASE);
        }
    } else {
        __atomic_store_n(&g_l4_active, 0u, __ATOMIC_RELEASE);
        zf_l4_clear_mbox();
    }
    zf_diag_update();
}

int zf_bridge_l4_requested(void)
{
    return (int)__atomic_load_n(&g_l4_requested, __ATOMIC_ACQUIRE);
}

int zf_bridge_l4_installed(void)
{
    return (int)__atomic_load_n(&g_l4_installed, __ATOMIC_ACQUIRE);
}

int zf_bridge_l4_active(void)
{
    return (int)__atomic_load_n(&g_l4_active, __ATOMIC_ACQUIRE);
}

int zf_bridge_l4_attempted(void)
{
    return (int)__atomic_load_n(&g_l4_attempted, __ATOMIC_ACQUIRE);
}

int zf_bridge_l4_last_error(void)
{
    return g_l4_error;
}

uint32_t zf_bridge_l4_gate_calls(void)
{
    return __atomic_load_n(&g_l4_gate_calls, __ATOMIC_RELAXED);
}

uint32_t zf_bridge_l4_hook_calls(void)
{
    return __atomic_load_n((const uint32_t *)&g_l4_sync_telem.l4_hook_calls,
                           __ATOMIC_RELAXED);
}

uint32_t zf_bridge_l4_sync_hits(void)
{
    return __atomic_load_n((const uint32_t *)&g_l4_sync_telem.l4_sync_hits,
                           __ATOMIC_RELAXED);
}

uint32_t zf_bridge_l4_eye_floor_hits(void)
{
    return __atomic_load_n((const uint32_t *)&g_l4_sync_telem.l4_eye_floor_hits,
                           __ATOMIC_RELAXED);
}

/* Called by zf_l4_gate after replaying the four displaced stock instructions
 * (including the 0x54-byte memcpy). No-op unless L4 writeback is active. */
void zf_bridge_l4_post_copy(void)
{
    __atomic_fetch_add(&g_l4_gate_calls, 1u, __ATOMIC_RELAXED);
    if (__atomic_load_n(&g_l4_active, __ATOMIC_ACQUIRE) == 0u ||
        !zf_bridge_l4_requested() || !zf_bridge_enabled()) {
        return;
    }
    z8_l4_post_copy_sync();
    zf_diag_update();
}

#if !defined(__aarch64__)
void zf_bridge_test_set_l4_buffers(uint8_t *hdr, const uint16_t *grid)
{
    g_host_l4_hdr = hdr;
    g_host_l4_grid = grid;
    zf_l4_attach_buffers();
}

z8_b1_l4_sync_mbox_t *zf_bridge_test_l4_mbox(void)
{
    return &g_l4_sync_mbox;
}

z8_b1_l4_sync_telem_t *zf_bridge_test_l4_telem(void)
{
    return &g_l4_sync_telem;
}
#endif

void zf_bridge_note_install(int rc)
{
    g_installed = (rc == ZF_BRIDGE_OK) ? 1 : 0;
    g_last_error = rc;
    zf_diag_update();
}

int zf_bridge_install(void)
{
#if defined(__aarch64__)
    int rc;
    uint32_t used_before;
    if (g_installed) {
        return ZF_BRIDGE_OK;
    }
    if (g_commit_permanent_failure) {
        return g_last_error;
    }
    used_before = zf_mmu_shadow_used();
    rc = zf_mmu_install_commit_hook();
    if (zf_bridge_commit_failure_is_permanent(rc, used_before, zf_mmu_shadow_used())) {
        g_commit_permanent_failure = 1;
    }
    zf_bridge_note_install(rc);
    return rc;
#else
    zf_bridge_note_install(ZF_BRIDGE_ERR_STATE);
    return ZF_BRIDGE_ERR_STATE;
#endif
}

void zf_bridge_b1_apply_packet(z8_af_subject_packet_t *pkt)
{
    if (!pkt) {
        return;
    }
    if (__atomic_load_n(&g_b1_effective_enabled, __ATOMIC_ACQUIRE) == 0u) {
        return;
    }
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    __atomic_fetch_add(&g_b1_gate_calls, 1u, __ATOMIC_RELAXED);
#if defined(__aarch64__)
    zf_poll_manual_state();
    g_b1_env.subject_db = (const z8_subject_db_t *)zf_live_subject_db();
    __atomic_store_n(&g_gyro_state_last, zf_read_gyro_state(), __ATOMIC_RELAXED);
    __atomic_store_n(&g_af_in_focus_last, (uint32_t)zf_read_af_in_focus(), __ATOMIC_RELAXED);
    __atomic_store_n(&g_subject_db_valid, g_b1_env.subject_db != NULL ? 1u : 0u,
                     __ATOMIC_RELAXED);
#endif
    {
        const void *dg;
        __atomic_fetch_add(&g_depth_checks, 1u, __ATOMIC_RELAXED);
        dg = zf_bridge_depth_grid_resolve();
        g_b1_env.depth_grid = (const z8_pdaf_depth_grid_t *)dg;
        z8_af_b1_set_host_env(&g_b1_env);
        zf_l4_attach_buffers();
        if (dg != NULL) {
            __atomic_fetch_add(&g_depth_b1_ok, 1u, __ATOMIC_RELAXED);
        }
    }
    z8_hook_b1_on_af_packet(pkt);
    {
        uint32_t seen = __atomic_load_n((const uint32_t *)&g_b1_state.bypass_manual,
                                        __ATOMIC_RELAXED);
        if (seen > g_b1_manual_seen) {
            __atomic_fetch_add(&g_manual_yield_calls, seen - g_b1_manual_seen,
                               __ATOMIC_RELAXED);
        }
        g_b1_manual_seen = seen;
    }
    zf_diag_update();
}

uint64_t zf_ss_msg_gate(uint64_t msg, uint64_t a1, uint64_t a2, uint64_t a3)
{
    if (msg == (uint64_t)ZF_MSG_AF_TARGETS) {
        zf_bridge_b1_apply_packet((z8_af_subject_packet_t *)(uintptr_t)a1);
    }
    return ((uint64_t (*)(uint64_t, uint64_t, uint64_t, uint64_t))(uintptr_t)ZF_SS_DISPATCH_STOCK)(
        msg, a1, a2, a3);
}

void zf_bridge_note_b1_install(int rc)
{
    g_b1_installed = (rc == ZF_BRIDGE_OK) ? 1 : 0;
    g_b1_error = rc;
    zf_diag_update();
}

int zf_bridge_b1_install(void)
{
#if defined(__aarch64__)
    _Atomic uintptr_t *slot = (_Atomic uintptr_t *)(uintptr_t)ZF_SS_MSG_SLOT_VA;
    uintptr_t gate = (uintptr_t)&zf_ss_msg_gate;
    uintptr_t cur;
    FxResult fr;
    if (g_b1_installed) {
        return ZF_BRIDGE_OK;
    }
    cur = __atomic_load_n((const uintptr_t *)slot, __ATOMIC_ACQUIRE);
    if (cur == gate) {
        zf_bridge_note_b1_install(ZF_BRIDGE_OK);
        return ZF_BRIDGE_OK;
    }
    /* Fenestra v1.0 native pointer-hook helper (C11 atomic CAS + restore). */
    fr = fx_native_hook_pointer(&g_b1_hook, slot, (uintptr_t)ZF_SS_DISPATCH_STOCK, gate);
    if (fr == FX_STALE) {
        if (__atomic_load_n((const uintptr_t *)slot, __ATOMIC_ACQUIRE) == gate) {
            zf_bridge_note_b1_install(ZF_BRIDGE_OK);
            return ZF_BRIDGE_OK;
        }
        zf_bridge_note_b1_install(ZF_BRIDGE_ERR_PREIMAGE);
        return ZF_BRIDGE_ERR_PREIMAGE;
    }
    if (fr != FX_OK) {
        zf_bridge_note_b1_install(ZF_BRIDGE_ERR_MMU);
        return ZF_BRIDGE_ERR_MMU;
    }
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    if (__atomic_load_n((const uintptr_t *)slot, __ATOMIC_ACQUIRE) != gate) {
        (void)fx_native_hook_restore(&g_b1_hook);
        zf_bridge_note_b1_install(ZF_BRIDGE_ERR_VERIFY);
        return ZF_BRIDGE_ERR_VERIFY;
    }
    zf_bridge_note_b1_install(ZF_BRIDGE_OK);
    return ZF_BRIDGE_OK;
#else
    zf_bridge_note_b1_install(ZF_BRIDGE_ERR_STATE);
    return ZF_BRIDGE_ERR_STATE;
#endif
}

int zf_bridge_b1_installed(void)
{
    return g_b1_installed;
}

void zf_bridge_shutdown(void)
{
    __atomic_store_n(&g_policy_enabled, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&g_b1_effective_enabled, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&g_l4_active, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&g_pol_state.enabled, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&g_b1_state.enabled, 0u, __ATOMIC_RELEASE);
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
#if defined(__aarch64__)
    if (g_b1_installed) {
        (void)fx_native_hook_restore(&g_b1_hook);
        g_b1_installed = 0;
    }
#endif
    zf_diag_update();
}

int zf_bridge_b1_last_error(void)
{
    return g_b1_error;
}

uint32_t zf_bridge_b1_gate_calls(void)
{
    return __atomic_load_n(&g_b1_gate_calls, __ATOMIC_RELAXED);
}

const Z8AfB1State *zf_bridge_b1_state(void)
{
    return &g_b1_state;
}

int zf_bridge_installed(void)
{
    return g_installed;
}

int zf_bridge_last_error(void)
{
    return g_last_error;
}

int zf_bridge_enabled(void)
{
    return (int)__atomic_load_n(&g_policy_enabled, __ATOMIC_ACQUIRE);
}

uint32_t zf_bridge_policy_calls(void)
{
    return __atomic_load_n(&g_pol_state.hook_calls, __ATOMIC_RELAXED);
}

const z8_subject_policy_state_t *zf_bridge_policy_state(void)
{
    return &g_pol_state;
}
