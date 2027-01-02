/* SPDX-License-Identifier: GPL-3.0-only */
/* Fenestra v1.0 native v4 bridge module (zfbridge.wlm + zfbridge.zfp).
 *  - Streams zfbridge.zfp (28-localization + 30-menus + 31-settings + 0x40961590 helper)
 *    with 0 B heap overhead and real-HW 0xFF-cave compatibility.
 *  - Post-apply registers the 31 custom DSIDs from 31-settings via 0x40FD9D9C.
 *  - Maps bridge_cave.S RWX at fixed VA 0x48140000 and dynamically chains the 2 entry branches:
 *      0x40338ee8 -> b 0x40918800 (28-localization -> saved Fenestra fx_zf_menu_text @0x48140100)
 *      0x403e42b4 -> b 0x40942e00 (30-menus        -> saved Fenestra fx_zf_menu_page @0x48140108)
 *  - Cleanly restores DDR + LIVE edits on FX_RESIDENT_SHUTDOWN.
 */
#include <stdint.h>
#include "fenestra_native_sdk.h"
#include "fenestra_native_rtos.h"
#include "fenestra_platform.h"
#include "fenestra_resources.h"
#include "fenestra_mapping.h"
#include "fenestra_machine.h"
#include "fenestra_nor_redirect.h"
#include "zfm_stream.h"
#include "zfbridge_cave.h"
#include "zfp_pin_zfbridge.h"

#define PTR(a) ((void *)(uintptr_t)(a))
#define BR_PAGE_BYTES 4096u
#define BR_MAP_ATTR_RWX(a) (((uint32_t)(a) & ~3u) | 2u)

static const FxNativeBootstrap *g_api;
static int32_t (*g_task_create)(const FxRtosNativeTask *);
static int32_t (*g_task_resume)(int32_t);
static int32_t (*g_task_delay)(uint32_t);
static uint64_t (*g_translate)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t);

static volatile uint32_t g_stop;
static volatile uint32_t g_restored;
static uint32_t g_err_stage;
static uint32_t g_err_rc;
static uint32_t g_patched;
static uint32_t g_zfp_ok;
static uint32_t g_cfg31_called;
static uint32_t g_cfg31_rc;
static uint32_t g_private_roots;
static uint32_t g_attrs;
static uint64_t g_mem_h, g_map_h, g_mach_h;
static uint64_t g_cave_buf, g_cave_native, g_cave_pa;
static FxUiControl g_ctrl;

static ZfpRollbackSlot g_rb_slots[128];
static uint8_t         g_rb_bytes[2048];
static ZfmStreamCfg    g_zfp_cfg;
static ZfmStreamState  g_zfp_st;

static const uint8_t k_zf_c301_id[32] = {
    0x68, 0x91, 0xed, 0xd2, 0x2d, 0x9a, 0x40, 0x04,
    0x2e, 0x47, 0x18, 0x48, 0x0d, 0x29, 0x08, 0x26,
    0x82, 0xbb, 0xd1, 0x2a, 0xea, 0x17, 0x2c, 0x51,
    0xf4, 0xf1, 0x64, 0xb9, 0x7f, 0x74, 0xfe, 0x08,
};

static void cpy_b(void *dst, const void *src, uint32_t n)
{
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    for (uint32_t i = 0u; i < n; ++i) d[i] = s[i];
}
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

static FxResult fail_at(uint32_t stage, FxResult rc)
{
    if (!g_err_stage) { g_err_stage = stage; g_err_rc = (uint32_t)rc; }
    return rc;
}

static int open_binding(const char *name, uint64_t *handle)
{
    char nm[64];
    zero_b(nm, (uint32_t)sizeof(nm));
    for (uint32_t i = 0u; i < 63u && name[i]; ++i) nm[i] = name[i];
    const uint64_t args[4] = { FX_BIND_OPEN, 1u, 0u, 0u };
    FxServiceReply rep;
    zero_b(&rep, (uint32_t)sizeof(rep));
    if (fx_native_request(g_api, FX_S_PLATFORM, args, nm, (uint32_t)sizeof(nm), &rep) != FX_OK || !rep.value[0])
        return 0;
    *handle = rep.value[0];
    return 1;
}

static FxResult bind_call(uint64_t h, uint32_t subop, const void *data, uint32_t bytes, FxServiceReply *rep)
{
    const uint64_t args[4] = { FX_BIND_CALL, h, subop, 0u };
    return fx_native_request(g_api, FX_S_PLATFORM, args, data, bytes, rep);
}

static FxResult map_op(uint32_t op, uint64_t va, uint64_t pa, FxServiceReply *rep)
{
    FxMappingRootRequest rq;
    zero_b(&rq, (uint32_t)sizeof(rq));
    rq.mapping.address = va;
    uint32_t subop = op;
    uint32_t len = (uint32_t)sizeof(FxMappingRequest);
    if (op == FX_MAPPING_MAP) {
        rq.mapping.physical = pa;
        rq.mapping.bytes = BR_PAGE_BYTES;
        rq.mapping.attributes = BR_MAP_ATTR_RWX(g_attrs);
    }
    if (g_private_roots) {
        subop = (op == FX_MAPPING_MAP) ? FX_MAPPING_MAP_ROOT : FX_MAPPING_TRANSLATE_ROOT;
        len = (uint32_t)sizeof(rq);
    }
    return bind_call(g_map_h, subop, &rq, len, rep);
}

static FxResult install_cave(void)
{
    FxServiceReply rep;
    zero_b(&rep, (uint32_t)sizeof(rep));
    FxResult rc = bind_call(g_map_h, FX_MAPPING_QUERY, (const void *)0, 0u, &rep);
    if (rc != FX_OK || rep.bytes != sizeof(FxMappingInfo)) return fail_at(5u, rc ? rc : FX_INTEGRITY);
    FxMappingInfo info;
    cpy_b(&info, rep.data, (uint32_t)sizeof(info));
    g_private_roots = info.private_roots ? 1u : 0u;

    FxMemoryRequest mem;
    zero_b(&mem, (uint32_t)sizeof(mem));
    mem.bytes = BR_PAGE_BYTES + 4095u;
    rc = bind_call(g_mem_h, FX_MEMORY_ALLOCATE, &mem, (uint32_t)sizeof(mem), &rep);
    if (rc != FX_OK) return fail_at(6u, rc);
    g_cave_buf = rep.value[0];
    g_cave_native = (rep.value[1] + 4095ull) & ~4095ull;
    zero_b(PTR(g_cave_native), BR_PAGE_BYTES);
    cpy_b(PTR(g_cave_native), k_zfbr_cave_bin, ZFBR_CAVE_BYTES);

    FxMachineRequest mr = { g_cave_native, 0u, BR_PAGE_BYTES, 0u };
    rc = bind_call(g_mach_h, FX_MACHINE_INSTRUCTIONS, &mr, (uint32_t)sizeof(mr), &rep);
    if (rc != FX_OK) return fail_at(7u, rc);

    rc = map_op(FX_MAPPING_TRANSLATE, g_cave_native, 0u, &rep);
    if (rc != FX_OK) return fail_at(8u, rc);
    g_cave_pa = rep.value[0];
    g_attrs = (uint32_t)rep.value[1];

    rc = map_op(FX_MAPPING_TRANSLATE, ZFBR_CAVE_VA, 0u, &rep);
    if (rc == FX_IO) {
        rc = map_op(FX_MAPPING_MAP, ZFBR_CAVE_VA, g_cave_pa, &rep);
        if (rc != FX_OK) return fail_at(9u, rc);
    } else if (rc == FX_OK) {
        if ((rep.value[0] & 0x0000fffffffff000ull) != (g_cave_pa & 0x0000fffffffff000ull))
            return fail_at(9u, FX_BUSY);
    } else {
        return fail_at(9u, rc);
    }

    mr.address = ZFBR_CAVE_VA;
    rc = bind_call(g_mach_h, FX_MACHINE_INSTRUCTIONS, &mr, (uint32_t)sizeof(mr), &rep);
    if (rc != FX_OK) return fail_at(10u, rc);

    uint64_t par = g_translate(ZFBR_CAVE_VA, 0u, 0u, 0u, 0u, 0u, 0u, 0u);
    if ((par & 1ull) || (par & 0x0000fffffffff000ull) != (g_cave_pa & 0x0000fffffffff000ull))
        return fail_at(11u, FX_STATE);
    return FX_OK;
}

static FxResult commit_entries(void)
{
    for (uint32_t i = 0u; i < ZFBR_SPAN_COUNT; ++i) {
        const ZfBrSpan *sp = &k_zfbr_spans[i];
        FxResult r;
        if (sp->kind == 0u) {
            r = zfm_stream_chain_branch(&g_zfp_cfg, &g_zfp_st,
                                        sp->va, sp->target_va, sp->fallback_slot_va);
        } else {
            r = zfm_stream_patch_ddr_word(&g_zfp_cfg, &g_zfp_st,
                                          sp->va, sp->repl_word, sp->orig_sha256);
        }
        if (r != FX_OK) {
            zfm_stream_restore(&g_zfp_cfg, &g_zfp_st);
            return fail_at(12u + i, r);
        }
    }
    g_patched = 1u;
    return FX_OK;
}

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

static void zfbridge_task(void *arg)
{
    (void)arg;
    (void)ui_send(1u, FX_UI_PAGE, "原生菜单与设置扩展", (const char *)0);
    {
        char line[48];
        if (g_err_stage) {
            uint32_t p = app_str(line, 0u, sizeof(line), "错误 ");
            p = app_u32(line, p, sizeof(line), g_err_stage);
            p = app_str(line, p, sizeof(line), ":");
            (void)app_u32(line, p, sizeof(line), g_err_rc);
        } else {
            (void)app_str(line, 0u, sizeof(line), g_patched ? "正常 4/4" : "待机");
        }
        (void)ui_send(2u, FX_UI_ACTION, "连接状态", line);
    }
    {
        char sline[32];
        uint32_t p = app_str(sline, 0u, sizeof(sline), "C");
        p = app_u32(sline, p, sizeof(sline), g_zfp_st.cave_ok);
        p = app_str(sline, p, sizeof(sline), " X");
        p = app_u32(sline, p, sizeof(sline), g_zfp_st.xip_ok);
        p = app_str(sline, p, sizeof(sline), " D");
        p = app_u32(sline, p, sizeof(sline), g_zfp_st.ddr_ok);
        p = app_str(sline, p, sizeof(sline), " L");
        (void)app_u32(sline, p, sizeof(sline), g_zfp_st.live_ok);
        (void)ui_send(3u, FX_UI_ACTION, "扩展组件", sline);
    }
    {
        char cline[32];
        uint32_t p = app_str(cline, 0u, sizeof(cline), g_cfg31_called ? "rc=" : "跳过");
        if (g_cfg31_called) (void)app_u32(cline, p, sizeof(cline), g_cfg31_rc);
        (void)ui_send(4u, FX_UI_ACTION, "配置注册", cline);
    }
    while (!g_stop) {
        const uint64_t args[4] = { FX_UI_POLL, 0u, 0u, 0u };
        FxServiceReply rep;
        (void)fx_native_request(g_api, FX_S_UI, args, (const void *)0, 0u, &rep);
        g_task_delay(500u);
    }
}

static FxResult zfbridge_notify(void *ctx, uint32_t evt)
{
    (void)ctx;
    if (evt == FX_RESIDENT_SHUTDOWN || evt == FX_RESIDENT_PANIC) {
        __atomic_store_n(&g_stop, 1u, __ATOMIC_RELEASE);
        if (evt == FX_RESIDENT_SHUTDOWN &&
            __atomic_exchange_n(&g_restored, 1u, __ATOMIC_ACQ_REL) == 0u) {
            zfm_stream_restore(&g_zfp_cfg, &g_zfp_st);
            g_patched = 0u;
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
    uintptr_t create = 0, resume = 0, delay = 0, translate = 0;
    if (!resolve_fn("rtos.task.create", &create) ||
        !resolve_fn("rtos.task.resume", &resume) ||
        !resolve_fn("rtos.task.delay", &delay) ||
        !resolve_fn("core.translation", &translate)) return FX_CAPABILITY;
    g_task_create = (int32_t (*)(const FxRtosNativeTask *))create;
    g_task_resume = (int32_t (*)(int32_t))resume;
    g_task_delay = (int32_t (*)(uint32_t))delay;
    g_translate = (uint64_t (*)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t))translate;

    /* Strict cold-boot safe order BEFORE returning from fenestra_native_entry:
     *  1. Map trampoline page 0x48140000 first (before any cave branch can target it).
     *  2. Apply zfbridge.zfp (0x40338a1c / 0x40338aec are NOT patched yet).
     *  3. Register the 31 custom DSIDs via 0x40FD9D9C.
     *  4. Commit all 4 entry branches atomically at the very end. */
    g_zfp_cfg.api = g_api;
    g_zfp_cfg.card_filename = ZFP_FILENAME;
    g_zfp_cfg.expected_file_bytes = ZFP_FILE_BYTES;
    g_zfp_cfg.expected_sha256 = k_zfp_sha256;
    g_zfp_cfg.target_sha256 = k_zf_c301_id;
    g_zfp_cfg.rb_slots = g_rb_slots;
    g_zfp_cfg.rb_slots_cap = (uint32_t)(sizeof(g_rb_slots) / sizeof(g_rb_slots[0]));
    g_zfp_cfg.rb_bytes = g_rb_bytes;
    g_zfp_cfg.rb_bytes_cap = (uint32_t)sizeof(g_rb_bytes);
    g_zfp_cfg.skip_live_already_chained = 0u;

    if (!open_binding("core.memory", &g_mem_h)) {
        (void)fail_at(1u, FX_CAPABILITY);
    } else if (!open_binding("rtos.mappings", &g_map_h)) {
        (void)fail_at(2u, FX_CAPABILITY);
    } else if (!open_binding("core.machine", &g_mach_h)) {
        (void)fail_at(3u, FX_CAPABILITY);
    } else if (install_cave() == FX_OK) {
        FxResult zr = zfm_stream_apply(&g_zfp_cfg, &g_zfp_st);
        if (zr == FX_OK) {
            uint32_t (*reg_dsids)(const uint32_t *, uint32_t) =
                (uint32_t (*)(const uint32_t *, uint32_t))(uintptr_t)UINT64_C(0x40FD9D9C);
            g_cfg31_rc = reg_dsids((const uint32_t *)(uintptr_t)UINT64_C(0x409D16B8), 31u);
            g_cfg31_called = 1u;
            g_zfp_ok = 1u;
            (void)commit_entries();
        } else {
            (void)fail_at(20u + g_zfp_st.err_stage, zr);
        }
    }

    static _Alignas(16) uint8_t s_stack[16384];
    FxRtosNativeTask task = { 0u, 0u, 0u, (uintptr_t)&zfbridge_task, 29u, 0u,
                              sizeof(s_stack), (uintptr_t)s_stack, 1u, UINT32_MAX };
    int32_t tid = g_task_create(&task);
    if (tid < 1) return FX_BUDGET;
    if (g_task_resume(tid) != 0) return FX_STATE;
    exports->abi = FX_RESIDENT_ABI;
    exports->bytes = (uint32_t)sizeof(FxNativeExports);
    exports->purpose = FX_MODULE_EXTENSION;
    exports->flags = 0u;
    exports->context = (void *)0;
    exports->notify = zfbridge_notify;
    return 0;
}
