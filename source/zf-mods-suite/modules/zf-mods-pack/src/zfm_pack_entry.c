/* SPDX-License-Identifier: GPL-3.0-only */
/* Shared Fenestra v1.0 native v4 streaming .zfp wrapper for zfm_ctl, zfm_af,
 * zfm_sht, and zfm_snd. Uses 0 B General Heap, restores DDR + LIVE writes on
 * FX_RESIDENT_SHUTDOWN, and publishes status under Setup -> WonderLantern.
 */
#include <stdint.h>
#include "fenestra_native_sdk.h"
#include "fenestra_native_rtos.h"
#include "fenestra_platform.h"
#include "zfm_stream.h"

#ifndef ZFM_TITLE
#define ZFM_TITLE "zfm-pack"
#endif
#ifndef ZFM_DETAIL
#define ZFM_DETAIL "ZFP1 overlay"
#endif
#ifndef ZFM_RB_SLOTS_CAP
#define ZFM_RB_SLOTS_CAP 640u
#endif
#ifndef ZFM_RB_BYTES_CAP
#define ZFM_RB_BYTES_CAP 4096u
#endif
#ifndef ZFM_PIN_HEADER
#error "ZFM_PIN_HEADER must be defined"
#endif
#include ZFM_PIN_HEADER

static const FxNativeBootstrap *g_api;
static int32_t (*g_task_create)(const FxRtosNativeTask *);
static int32_t (*g_task_resume)(int32_t);
static int32_t (*g_task_delay)(uint32_t);
static volatile uint32_t g_stop;
static volatile uint32_t g_stream_busy;
static volatile uint32_t g_restored;
static FxUiControl g_ctrl;

static void stream_lock(void)
{
    while (__atomic_exchange_n(&g_stream_busy, 1u, __ATOMIC_ACQ_REL) != 0u) {
        if (g_task_delay) g_task_delay(1u);
    }
}

static void stream_unlock(void)
{
    __atomic_store_n(&g_stream_busy, 0u, __ATOMIC_RELEASE);
}

static ZfpRollbackSlot g_rb_slots[ZFM_RB_SLOTS_CAP];
static uint8_t         g_rb_bytes[ZFM_RB_BYTES_CAP];
static ZfmStreamCfg    g_zfp_cfg;
static ZfmStreamState  g_zfp_st;
static FxResult        g_apply_rc = FX_STATE;
static uint32_t        g_applied;
static uint32_t        g_guard_fail; /* 0=ok, 1=need zfbridge, 2=need zfm_af */

static int zfm_bridge_ready(void)
{
    return *(const volatile uint32_t *)(uintptr_t)UINT64_C(0x40338ee8) == 0x14177e46u &&
           *(const volatile uint32_t *)(uintptr_t)UINT64_C(0x403e42b4) == 0x14157ad3u;
}
#ifdef ZFM_AIAF_GUARDS
static int zfm_af_ready(void)
{
    return *(const volatile uint32_t *)(uintptr_t)UINT64_C(0x4093411c) == 0xa9be53f5u &&
           *(const volatile uint32_t *)(uintptr_t)UINT64_C(0x409391e0) == 0x000002a7u &&
           *(const volatile uint32_t *)(uintptr_t)UINT64_C(0x410b8090) == 0x97e1f01cu &&
           *(const volatile uint32_t *)(uintptr_t)UINT64_C(0x0a0291e0b8) == 0x06210002u;
}
#endif
#ifdef ZFM_POST_SHUTTER_REFILL
static uint32_t g_refill_state; /* 0=not run, 1=done, 2=skip */
#endif

static const uint8_t k_zf_c301_id[32] = {
    0x68, 0x91, 0xed, 0xd2, 0x2d, 0x9a, 0x40, 0x04,
    0x2e, 0x47, 0x18, 0x48, 0x0d, 0x29, 0x08, 0x26,
    0x82, 0xbb, 0xd1, 0x2a, 0xea, 0x17, 0x2c, 0x51,
    0xf4, 0xf1, 0x64, 0xb9, 0x7f, 0x74, 0xfe, 0x08,
};

static void zero_b(void *dst, uint32_t n)
{
    uint8_t *d = (uint8_t *)dst;
    for (uint32_t i = 0u; i < n; ++i) d[i] = 0u;
}
static void cpy_str(char *dst, uint32_t cap, const char *src)
{
    uint32_t i = 0u;
    if (!cap) return;
    while (i + 1u < cap && src[i]) { dst[i] = src[i]; ++i; }
    dst[i] = '\0';
}
static uint32_t app_str(char *dst, uint32_t pos, uint32_t cap, const char *s)
{
    while (*s && pos + 1u < cap) dst[pos++] = *s++;
    dst[pos] = '\0';
    return pos;
}
static uint32_t app_u32(char *dst, uint32_t pos, uint32_t cap, uint32_t v)
{
    char tmp[12];
    uint32_t n = 0u;
    if (v == 0u) { if (pos + 1u < cap) dst[pos++] = '0'; dst[pos] = '\0'; return pos; }
    while (v && n < 12u) { tmp[n++] = (char)('0' + (v % 10u)); v /= 10u; }
    while (n && pos + 1u < cap) dst[pos++] = tmp[--n];
    dst[pos] = '\0';
    return pos;
}

#ifdef ZFM_POST_SHUTTER_REFILL
static void post_shutter_sound_refill(void)
{
    static const struct { uint16_t off, len; } k_pairs[8] = {
        { 0x0050u, 0x2580u }, { 0x25dcu, 0x12c0u },
        { 0x389cu, 0x12c0u }, { 0x4b5cu, 0x12c0u },
        { 0x5e1cu, 0x2580u }, { 0x839cu, 0x12c0u },
        { 0x965cu, 0x2580u }, { 0xbbdcu, 0x30c0u },
    };
    volatile uint8_t *tbl = (volatile uint8_t *)(uintptr_t)UINT64_C(0xA03A0C708);
    uint64_t base = *(volatile uint64_t *)tbl;
    g_refill_state = 2u;
    if (!base) return;
    for (uint32_t i = 0u; i < 8u; ++i) {
        volatile uint8_t *ent = tbl + i * 16u;
        uint64_t p = *(volatile uint64_t *)ent;
        uint16_t l = *(volatile uint16_t *)(ent + 8u);
        if (p != base || l != 0u) return;
    }
    if (*(const volatile uint32_t *)(uintptr_t)(base + 80u) != 0x23902390u) return;
    for (uint32_t i = 0u; i < 8u; ++i) {
        volatile uint8_t *ent = tbl + i * 16u;
        *(volatile uint64_t *)ent = base + (uint64_t)k_pairs[i].off;
        *(volatile uint16_t *)(ent + 8u) = k_pairs[i].len;
    }
    zfm_dcache_clean_range((uintptr_t)tbl, 128u);
    g_refill_state = 1u;
}
#endif

static FxResult ui_send(uint32_t id, uint32_t kind, const char *label, const char *text)
{
    zero_b(&g_ctrl, (uint32_t)sizeof(g_ctrl));
    g_ctrl.abi = FX_UI_CONTROL_ABI;
    g_ctrl.bytes = (uint32_t)sizeof(g_ctrl);
    g_ctrl.id = id;
    g_ctrl.parent = (id == 1u) ? 0u : 1u;
    g_ctrl.kind = kind;
    g_ctrl.flags = FX_UI_VISIBLE | FX_UI_ENABLED | ((id == 1u) ? FX_UI_ROOT : 0u);
    cpy_str(g_ctrl.label, (uint32_t)sizeof(g_ctrl.label), label);
    if (text) cpy_str(g_ctrl.text, (uint32_t)sizeof(g_ctrl.text), text);
    return fx_native_ui_put(g_api, &g_ctrl);
}

static void zfm_task(void *arg)
{
    (void)arg;
    /* Fallback path ONLY if zfbridge (or zfm_af) wasn't ready synchronously during Phase-A entry. */
    if (!g_applied) {
        for (uint32_t i = 0u; i < 30u && !g_stop; ++i) {
            if (!zfm_bridge_ready()) {
                g_guard_fail = 1u;
            }
#ifdef ZFM_AIAF_GUARDS
            else if (!zfm_af_ready()) {
                g_guard_fail = 2u;
            }
#endif
            else {
                g_guard_fail = 0u;
                break;
            }
            g_task_delay(100u);
        }
        if (g_guard_fail == 0u) {
            uint32_t ran_apply = 0u;
            for (uint32_t tries = 0u; tries < 12u && !g_stop; ++tries) {
                stream_lock();
                if (!g_stop) {
                    ran_apply = 1u;
                    g_apply_rc = zfm_stream_apply(&g_zfp_cfg, &g_zfp_st);
                }
                stream_unlock();
                if (!ran_apply || g_apply_rc == FX_OK || g_stop) break;
                g_task_delay(200u);
            }
            if (ran_apply) g_applied = 1u;
#ifdef ZFM_POST_SHUTTER_REFILL
            if (!g_stop && ran_apply && g_apply_rc == FX_OK) post_shutter_sound_refill();
#endif
        }
    }
    FxResult r = g_apply_rc;

    (void)ui_send(1u, FX_UI_PAGE, ZFM_TITLE, (const char *)0);
    {
        char line[48];
        if (g_guard_fail == 1u) {
            (void)app_str(line, 0u, sizeof(line), "需启用原生菜单扩展");
        } else if (g_guard_fail == 2u) {
            (void)app_str(line, 0u, sizeof(line), "需启用对焦增强包");
        } else if (r != FX_OK) {
            uint32_t p = app_str(line, 0u, sizeof(line), "错误 ");
            p = app_u32(line, p, sizeof(line), g_zfp_st.err_stage);
            p = app_str(line, p, sizeof(line), ":");
            p = app_u32(line, p, sizeof(line), g_zfp_st.err_idx);
            p = app_str(line, p, sizeof(line), ":");
            (void)app_u32(line, p, sizeof(line), g_zfp_st.err_rc);
        } else {
            uint32_t p = app_str(line, 0u, sizeof(line), "正常 ");
            p = app_u32(line, p, sizeof(line), g_zfp_st.cave_ok);
            p = app_str(line, p, sizeof(line), "/");
            p = app_u32(line, p, sizeof(line), g_zfp_st.xip_ok);
            p = app_str(line, p, sizeof(line), "/");
            p = app_u32(line, p, sizeof(line), g_zfp_st.ddr_ok);
            p = app_str(line, p, sizeof(line), "/");
            (void)app_u32(line, p, sizeof(line), g_zfp_st.live_ok);
        }
        (void)ui_send(2u, FX_UI_ACTION, "加载状态", line);
    }
    (void)ui_send(3u, FX_UI_ACTION, "功能内容", ZFM_DETAIL);
#ifdef ZFM_POST_SHUTTER_REFILL
    (void)ui_send(4u, FX_UI_ACTION, "音频数据",
                  g_refill_state == 1u ? "已完成" : (g_refill_state == 2u ? "跳过" : "未执行"));
    uint32_t refill_ticks = 0u;
#endif
    while (!g_stop) {
#ifdef ZFM_POST_SHUTTER_REFILL
        if (!g_stop && refill_ticks < 16u && g_apply_rc == FX_OK && g_refill_state != 1u) {
            post_shutter_sound_refill();
            if (g_refill_state == 1u) {
                (void)ui_send(4u, FX_UI_ACTION, "音频数据", "已完成");
            }
            ++refill_ticks;
        }
#endif
        const uint64_t args[4] = { FX_UI_POLL, 0u, 0u, 0u };
        FxServiceReply rep;
        (void)fx_native_request(g_api, FX_S_UI, args, (const void *)0, 0u, &rep);
        g_task_delay(500u);
    }
}

static FxResult zfm_notify(void *ctx, uint32_t evt)
{
    (void)ctx;
    if (evt == FX_RESIDENT_SHUTDOWN || evt == FX_RESIDENT_PANIC) {
        __atomic_store_n(&g_stop, 1u, __ATOMIC_RELEASE);
        if (evt == FX_RESIDENT_SHUTDOWN) {
            stream_lock();
            if (__atomic_exchange_n(&g_restored, 1u, __ATOMIC_ACQ_REL) == 0u) {
                zfm_stream_restore(&g_zfp_cfg, &g_zfp_st);
            }
            stream_unlock();
        }
    }
    return FX_OK;
}

static int resolve_fn(const char *name, uintptr_t *out)
{
    FxBindingInfo info;
    if (!g_api || !out) return 0;
    if (g_api->resolve(g_api->context, name, 1u, &info) != FX_OK ||
        info.kind != FX_BIND_FUNCTION || !info.address) return 0;
    *out = (uintptr_t)info.address;
    return 1;
}

int fenestra_native_entry(const FxNativeBootstrap *api, FxNativeExports *exports)
{
    if (!api || !exports || api->abi != FX_RESIDENT_ABI || api->bytes < sizeof(*api))
        return FX_CAPABILITY;
    for (uint32_t i = 0u; i < 32u; ++i)
        if (api->target[i] != k_zf_c301_id[i]) return FX_INTEGRITY;
    g_api = api;
    uintptr_t create = 0, resume = 0, delay = 0;
    if (!resolve_fn("rtos.task.create", &create) ||
        !resolve_fn("rtos.task.resume", &resume) ||
        !resolve_fn("rtos.task.delay", &delay)) return FX_CAPABILITY;
    g_task_create = (int32_t (*)(const FxRtosNativeTask *))create;
    g_task_resume = (int32_t (*)(int32_t))resume;
    g_task_delay = (int32_t (*)(uint32_t))delay;

    /* Apply ZFP1 synchronously inside Phase-A entry barrier in loadord.txt order
     * so all caves exist BEFORE Fenestra releases boot_settled=1 and Nikon OSD starts. */
    g_zfp_cfg.api = g_api;
    g_zfp_cfg.card_filename = ZFP_FILENAME;
    g_zfp_cfg.expected_file_bytes = ZFP_FILE_BYTES;
    g_zfp_cfg.expected_sha256 = k_zfp_sha256;
    g_zfp_cfg.target_sha256 = k_zf_c301_id;
    g_zfp_cfg.rb_slots = g_rb_slots;
    g_zfp_cfg.rb_slots_cap = ZFM_RB_SLOTS_CAP;
    g_zfp_cfg.rb_bytes = g_rb_bytes;
    g_zfp_cfg.rb_bytes_cap = ZFM_RB_BYTES_CAP;
    g_zfp_cfg.skip_live_already_chained = 0u;

    if (!zfm_bridge_ready()) {
        g_guard_fail = 1u;
        g_applied = 0u;
    } else
#ifdef ZFM_AIAF_GUARDS
    if (!zfm_af_ready()) {
        g_guard_fail = 2u;
        g_applied = 0u;
    } else
#endif
    {
        g_guard_fail = 0u;
        g_apply_rc = zfm_stream_apply(&g_zfp_cfg, &g_zfp_st);
        g_applied = (g_apply_rc == FX_OK) ? 1u : 0u;
    }
#ifdef ZFM_POST_SHUTTER_REFILL
    if (g_applied && g_apply_rc == FX_OK) post_shutter_sound_refill();
#endif

    static _Alignas(16) uint8_t s_stack[16384];
    FxRtosNativeTask task = { 0u, 0u, 0u, (uintptr_t)&zfm_task, 29u, 0u,
                              sizeof(s_stack), (uintptr_t)s_stack, 1u, UINT32_MAX };
    int32_t tid = g_task_create(&task);
    if (tid < 1) return FX_BUDGET;
    if (g_task_resume(tid) != 0) return FX_STATE;
    exports->abi = FX_RESIDENT_ABI;
    exports->bytes = (uint32_t)sizeof(FxNativeExports);
    exports->purpose = FX_MODULE_EXTENSION;
    exports->flags = 0u;
    exports->context = (void *)0;
    exports->notify = zfm_notify;
    return 0;
}
