/* SPDX-License-Identifier: GPL-3.0-only */
/* Fenestra v1.0 native v4 (EL1 resident) entry point for Nikon Zf C3.01 ZFLUT V8.8.6 r5.
 *
 * Uses the exact proven Fenestra v1.0 binding pattern from zf-focal-length:
 *  - Opens core.memory, rtos.mappings, core.machine, camera.nor.redirect via FX_BIND_OPEN/CALL.
 *  - Maps a 4 KiB RWX trampoline page at fixed VA 0x48100000.
 *  - Atomically commits all 36 4-byte DDR spans via camera.nor.redirect/v1
 *    (zero overlap with Fenestra Core; routes 0x40336394 / 0x403364e4 instead of 0x40338ee8).
 *  - Initializes ZfStubState at 0x48100A00 (inside module RWX page), waits for Nikon Photo Shooting
 *    Menu readiness, calls zf_plugin_init(stub), mirrors ops to 0x48100800, sets plugin_ready=1.
 *  - Publishes a lightweight status page under Setup -> WonderLantern -> zf-photo-lut while
 *    keeping the original 4 rows inside Nikon's Photo Shooting Menu and i-Menu redirection.
 */
#include <stddef.h>
#include <stdint.h>
#include "fenestra_native_sdk.h"
#include "fenestra_native_rtos.h"
#include "fenestra_platform.h"
#include "fenestra_resources.h"
#include "fenestra_mapping.h"
#include "fenestra_machine.h"
#include "fenestra_nor_redirect.h"
#include "zf_card_abi.h"
#include "zf_lut_patch_table.h"

#define PTR(a) ((void *)(uintptr_t)(a))
#define ZF_PAGE_BYTES      4096u
#define ZF_MAP_ATTR_RWX(a) (((uint32_t)(a) & ~3u) | 2u)
#define ZF_PHOTO_PT_COUNT_VA UINT64_C(0x0a028cfb30) /* PHOTO_PT_FIELD_VA (0xa028cfb20) + 16 */
#define TASK_STACK_BYTES   32768u
#define TASK_PRIO          28u

extern int zf_plugin_init(ZfStubState *stub);

typedef struct {
    uint64_t on_151_start;
    uint64_t on_jpeg_encode;
    uint64_t on_raw_mcu;
    uint64_t on_str_lookup;
    uint64_t on_mipu_before;
    uint64_t on_mipu_after;
} ZfTrampTable;

enum {
    ST_OK = 0,
    ST_BIND_MEMORY = 1,
    ST_BIND_MAPPINGS,
    ST_BIND_MACHINE,
    ST_BIND_NOR,
    ST_MAP_QUERY,
    ST_ALLOC,
    ST_TRANSLATE_NATIVE,
    ST_TRANSLATE_ALIAS,
    ST_MAP,
    ST_CLEAN,
    ST_ICACHE,
    ST_PROBE,
    ST_NOR_BEGIN,
    ST_NOR_ADD,
    ST_NOR_FEED,
    ST_NOR_VERIFY,
    ST_NOR_COMMIT,
    ST_PLUGIN_INIT,
    ST_DONE
};

static const FxNativeBootstrap *g_api;
static int32_t (*g_task_create)(const FxRtosNativeTask *);
static int32_t (*g_task_resume)(int32_t);
static int32_t (*g_task_delay)(uint32_t);
static uint64_t (*g_translate)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t);

static volatile uint32_t g_stop;
static uint32_t g_err_stage;
static uint32_t g_err_rc;
static uint32_t g_patched;
static uint32_t g_plugin_ok;
static uint32_t g_cave_mapped;
static uint32_t g_private_roots;
static uint32_t g_attrs;
static uint64_t g_mem_h, g_map_h, g_mach_h, g_nor_h;
static uint64_t g_cave_buf, g_cave_native, g_cave_pa;
static FxUiControl g_ctrl;

/* Nikon Zf C3.01 stock SHA-256 identity */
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
    while (i + 1u < cap && src[i]) {
        dst[i] = src[i];
        ++i;
    }
    dst[i] = '\0';
}

static uint32_t app_u32(char *dst, uint32_t pos, uint32_t cap, uint32_t v)
{
    char tmp[12];
    uint32_t n = 0u;
    if (v == 0u) {
        if (pos + 1u < cap) dst[pos++] = '0';
        dst[pos] = '\0';
        return pos;
    }
    while (v != 0u && n < 12u) {
        tmp[n++] = (char)('0' + (v % 10u));
        v /= 10u;
    }
    while (n > 0u && pos + 1u < cap) dst[pos++] = tmp[--n];
    dst[pos] = '\0';
    return pos;
}

static uint32_t app_str(char *dst, uint32_t pos, uint32_t cap, const char *s)
{
    while (*s && pos + 1u < cap) dst[pos++] = *s++;
    dst[pos] = '\0';
    return pos;
}

static FxResult fail_at(uint32_t stage, FxResult rc)
{
    if (g_err_stage == ST_OK) {
        g_err_stage = stage;
        g_err_rc = (uint32_t)rc;
    }
    if (g_cave_mapped) {
        ZfStubState *stub = zf_stub_state();
        stub->load_attempted = stage;
        stub->load_rc = (int32_t)rc;
    }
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
    FxResult rc = fx_native_request(g_api, FX_S_PLATFORM, args, nm, (uint32_t)sizeof(nm), &rep);
    if (rc != FX_OK || !rep.value[0]) return 0;
    *handle = rep.value[0];
    return 1;
}

static FxResult bind_call(uint64_t binding, uint32_t subop, const void *data, uint32_t bytes,
                          FxServiceReply *rep)
{
    const uint64_t args[4] = { FX_BIND_CALL, binding, subop, 0u };
    return fx_native_request(g_api, FX_S_PLATFORM, args, data, bytes, rep);
}

static FxResult machine_instructions(uint64_t address)
{
    FxMachineRequest mr;
    mr.address = address;
    mr.value = 0u;
    mr.bytes = ZF_PAGE_BYTES;
    mr.reserved = 0u;
    FxServiceReply rep;
    return bind_call(g_mach_h, FX_MACHINE_INSTRUCTIONS, &mr, (uint32_t)sizeof(mr), &rep);
}

static FxResult map_op(uint32_t op, uint64_t address, uint64_t physical, FxServiceReply *rep)
{
    FxMappingRootRequest rq;
    zero_b(&rq, (uint32_t)sizeof(rq));
    rq.mapping.address = address;
    uint32_t subop = op;
    uint32_t len = (uint32_t)sizeof(FxMappingRequest);
    if (op == FX_MAPPING_MAP) {
        rq.mapping.physical = physical;
        rq.mapping.bytes = ZF_PAGE_BYTES;
        rq.mapping.attributes = ZF_MAP_ATTR_RWX(g_attrs);
    }
    if (g_private_roots) {
        subop = (op == FX_MAPPING_MAP) ? FX_MAPPING_MAP_ROOT : FX_MAPPING_TRANSLATE_ROOT;
        len = (uint32_t)sizeof(rq);
    }
    return bind_call(g_map_h, subop, &rq, len, rep);
}

static int at_probe_matches(uint64_t va, uint64_t exp_pa)
{
    uint64_t par = g_translate(va, 0u, 0u, 0u, 0u, 0u, 0u, 0u);
    if (par & 1ull) return 0;
    uint64_t pa = par & 0x0000fffffffff000ull;
    return (pa == (exp_pa & 0x0000fffffffff000ull)) ? 1 : 0;
}

static FxResult install_tramp_page(void)
{
    FxServiceReply rep;
    zero_b(&rep, (uint32_t)sizeof(rep));
    FxResult rc = bind_call(g_map_h, FX_MAPPING_QUERY, (const void *)0, 0u, &rep);
    if (rc != FX_OK) return fail_at(ST_MAP_QUERY, rc);
    if (rep.bytes != sizeof(FxMappingInfo)) return fail_at(ST_MAP_QUERY, FX_INTEGRITY);
    FxMappingInfo info;
    cpy_b(&info, rep.data, (uint32_t)sizeof(info));
    g_private_roots = info.private_roots ? 1u : 0u;
    if (g_private_roots && !(info.operations & (1u << FX_MAPPING_MAP_ROOT))) {
        return fail_at(ST_MAP_QUERY, FX_CAPABILITY);
    }

    FxMemoryRequest mem;
    zero_b(&mem, (uint32_t)sizeof(mem));
    mem.bytes = ZF_PAGE_BYTES + 4095u;
    rc = bind_call(g_mem_h, FX_MEMORY_ALLOCATE, &mem, (uint32_t)sizeof(mem), &rep);
    if (rc != FX_OK) return fail_at(ST_ALLOC, rc);
    g_cave_buf = rep.value[0];
    uint64_t raw = rep.value[1];
    g_cave_native = (raw + 4095ull) & ~4095ull;
    if (!g_cave_buf || !raw || g_cave_native < raw ||
        g_cave_native - raw + ZF_PAGE_BYTES > mem.bytes) {
        return fail_at(ST_ALLOC, FX_INTEGRITY);
    }
    zero_b(PTR(g_cave_native), ZF_PAGE_BYTES);
    cpy_b(PTR(g_cave_native), k_zf_lut_cave_bin, ZF_LUT_CAVE_BYTES);

    rc = machine_instructions(g_cave_native);
    if (rc != FX_OK) return fail_at(ST_CLEAN, rc);

    rc = map_op(FX_MAPPING_TRANSLATE, g_cave_native, 0u, &rep);
    if (rc != FX_OK) return fail_at(ST_TRANSLATE_NATIVE, rc);
    uint64_t pa = rep.value[0];
    g_attrs = (uint32_t)rep.value[1];
    if ((pa & 4095ull) || !pa) return fail_at(ST_TRANSLATE_NATIVE, FX_INTEGRITY);
    g_cave_pa = pa;

    rc = map_op(FX_MAPPING_TRANSLATE, ZF_LUT_CAVE_VA, 0u, &rep);
    if (rc == FX_IO) {
        rc = map_op(FX_MAPPING_MAP, ZF_LUT_CAVE_VA, g_cave_pa, &rep);
        if (rc != FX_OK) return fail_at(ST_MAP, rc);
    } else if (rc == FX_OK) {
        if ((rep.value[0] & 0x0000fffffffff000ull) != (g_cave_pa & 0x0000fffffffff000ull)) {
            return fail_at(ST_TRANSLATE_ALIAS, FX_BUSY);
        }
    } else {
        return fail_at(ST_TRANSLATE_ALIAS, rc);
    }

    rc = machine_instructions(ZF_LUT_CAVE_VA);
    if (rc != FX_OK) return fail_at(ST_ICACHE, rc);

    if (!at_probe_matches(ZF_LUT_CAVE_VA, g_cave_pa)) {
        return fail_at(ST_PROBE, FX_STATE);
    }
    g_cave_mapped = 1u;
    return FX_OK;
}

static FxResult commit_patch_batch(int in_entry)
{
    FxServiceReply rep;
    zero_b(&rep, (uint32_t)sizeof(rep));
    FxResult r = bind_call(g_nor_h, FX_NOR_REDIRECT_BEGIN_BATCH, (const void *)0, 0u, &rep);
    if (r != FX_OK) return fail_at(ST_NOR_BEGIN, r);

    /* Fixed-VA (0x48100000) RWX page layout:
     *   +0x000..+0x7FF  trampolines (cave.S)
     *   +0x800..+0x82F  ZfTrampTable
     *   +0xA00..+0xBFF  ZfStubState
     *   +0xC00..+0xDFF  ZfPluginSync */
    for (uint32_t i = 0u; i < ZF_LUT_SPAN_COUNT; ++i) {
        const ZfLutPatchSpan *sp = &k_zf_lut_spans[i];
        uint32_t live = *(const volatile uint32_t *)(uintptr_t)sp->va;
        if (live == sp->repl_word) continue; /* already patched by coexisting module (e.g. zfbridge) */
        FxNorRedirectSpec spec;
        zero_b(&spec, (uint32_t)sizeof(spec));
        spec.original_pointer = sp->va;
        spec.source_offset = sp->va - UINT64_C(0x40000000);
        spec.resource = FX_NOR_REDIRECT_CODE;
        spec.bytes = 4u;
        cpy_b(spec.original_sha256, sp->orig_sha256, 32u);
        cpy_b(spec.replacement_sha256, sp->repl_sha256, 32u);

        r = bind_call(g_nor_h, FX_NOR_REDIRECT_ADD_SPAN, &spec, (uint32_t)sizeof(spec), &rep);
        if (r != FX_OK) {
            (void)bind_call(g_nor_h, FX_NOR_REDIRECT_CANCEL, (const void *)0, 0u, &rep);
            return fail_at(ST_NOR_ADD, r);
        }

        uint8_t fbuf[sizeof(FxNorRedirectFeed) + 4u];
        FxNorRedirectFeed feed = { 0u, 4u };
        cpy_b(fbuf, &feed, (uint32_t)sizeof(feed));
        cpy_b(fbuf + sizeof(feed), &sp->repl_word, 4u);
        r = bind_call(g_nor_h, FX_NOR_REDIRECT_FEED, fbuf, (uint32_t)sizeof(fbuf), &rep);
        if (r != FX_OK) {
            (void)bind_call(g_nor_h, FX_NOR_REDIRECT_CANCEL, (const void *)0, 0u, &rep);
            return fail_at(ST_NOR_FEED, r);
        }

        FxResult vr = FX_BUSY;
        for (uint32_t tries = 0u; tries < 64u && vr == FX_BUSY; ++tries) {
            vr = bind_call(g_nor_h, FX_NOR_REDIRECT_VERIFY, (const void *)0, 0u, &rep);
            if (vr == FX_BUSY) {
                if (in_entry) {
                    __asm__ volatile("yield" ::: "memory");
                } else {
                    g_task_delay(1u);
                }
            }
        }
        if (vr != FX_OK) {
            (void)bind_call(g_nor_h, FX_NOR_REDIRECT_CANCEL, (const void *)0, 0u, &rep);
            return fail_at(ST_NOR_VERIFY, vr);
        }
    }

    r = bind_call(g_nor_h, FX_NOR_REDIRECT_COMMIT_BATCH, (const void *)0, 0u, &rep);
    if (r != FX_OK) {
        (void)bind_call(g_nor_h, FX_NOR_REDIRECT_CANCEL, (const void *)0, 0u, &rep);
        return fail_at(ST_NOR_COMMIT, r);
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

static void publish_status_ui(void)
{
    char line[48];
    uint32_t p = 0u;
    (void)ui_send(1u, FX_UI_PAGE, "3D LUT 色彩模拟", (const char *)0);
    (void)ui_send(2u, FX_UI_ACTION, "当前版本", "V8.8.6-r6 (FEN)");

    line[0] = '\0';
    if (g_err_stage != ST_OK) {
        p = app_str(line, p, sizeof(line), "错误 ");
        p = app_u32(line, p, sizeof(line), g_err_stage);
        p = app_str(line, p, sizeof(line), ":");
        (void)app_u32(line, p, sizeof(line), g_err_rc);
    } else if (g_patched) {
        (void)app_str(line, 0u, sizeof(line), "正常 36/36");
    } else {
        (void)app_str(line, 0u, sizeof(line), "待机");
    }
    (void)ui_send(3u, FX_UI_ACTION, "连接状态", line);
    (void)ui_send(4u, FX_UI_ACTION, "菜单入口", g_plugin_ok ? "照片拍摄菜单 + i 菜单" : "初始化失败");
}

static void zf_photo_lut_task(void *arg)
{
    (void)arg;
    if (g_err_stage != ST_OK || !g_patched) goto ui_loop;
    ZfStubState *stub = zf_stub_state();

    {
        uint32_t waited_after_menu = 0u;
        for (uint32_t t = 0u; t < 400u && !g_stop; ++t) {
            uint16_t rows = *(const volatile uint16_t *)(uintptr_t)ZF_PHOTO_PT_COUNT_VA;
            if (rows >= 40u) {
                if (stub->hits_lv_calls >= 15u || waited_after_menu >= 60u) break;
                ++waited_after_menu;
            }
            g_task_delay(50u);
        }
    }
    if (g_stop) goto ui_loop;
    stub->load_attempted = 107u;

    {
        int irc = -1;
        for (uint32_t attempt = 0u; attempt < 4u && !g_stop; ++attempt) {
            irc = zf_plugin_init(stub);
            if (irc == 0) break;
            if (attempt + 1u < 4u) g_task_delay(100u);
        }
        if (irc != 0) {
            stub->load_rc = -8;
            fail_at(ST_PLUGIN_INIT, (FxResult)(uint32_t)irc);
            goto ui_loop;
        }
        ZfTrampTable *tbl = (ZfTrampTable *)(uintptr_t)ZF_LUT_TABLE_VA;
        tbl->on_151_start   = (uint64_t)(uintptr_t)stub->ops.on_151_start;
        tbl->on_jpeg_encode = (uint64_t)(uintptr_t)stub->ops.on_jpeg_encode;
        tbl->on_raw_mcu     = (uint64_t)(uintptr_t)stub->ops.on_raw_mcu;
        tbl->on_str_lookup  = (uint64_t)(uintptr_t)stub->ops.on_str_lookup;
        tbl->on_mipu_before = (uint64_t)(uintptr_t)stub->ops.on_mipu_before;
        tbl->on_mipu_after  = (uint64_t)(uintptr_t)stub->ops.on_mipu_after;
        __asm__ volatile("dmb ish" ::: "memory");
        __atomic_store_n(&stub->plugin_ready, 1u, __ATOMIC_RELEASE);
        stub->load_rc = 0;
        g_plugin_ok = 1u;
    }

ui_loop:
    publish_status_ui();
    while (!g_stop) {
        const uint64_t args[4] = { FX_UI_POLL, 0u, 0u, 0u };
        FxServiceReply rep;
        (void)fx_native_request(g_api, FX_S_UI, args, (const void *)0, 0u, &rep);
        g_task_delay(500u);
    }
}

static FxResult zf_fen_notify(void *context, uint32_t event)
{
    (void)context;
    if (event == FX_RESIDENT_SHUTDOWN || event == FX_RESIDENT_PANIC) {
        g_stop = 1u;
        if (g_cave_mapped) {
            ZfStubState *stub = zf_stub_state();
            if (stub->magic == ZF_STUB_MAGIC) {
                __atomic_store_n(&stub->plugin_ready, 0u, __ATOMIC_RELEASE);
            }
        }
    }
    return FX_OK;
}

static int resolve_addr(const char *name, uintptr_t *out)
{
    FxBindingInfo info;
    if (!g_api || !out) return 0;
    FxResult r = g_api->resolve(g_api->context, name, 1u, &info);
    if (r != FX_OK || info.kind != FX_BIND_FUNCTION || !info.address) return 0;
    *out = (uintptr_t)info.address;
    return 1;
}

int fenestra_native_entry(const FxNativeBootstrap *api, FxNativeExports *exports)
{
    if (!api || !exports || api->abi != FX_RESIDENT_ABI || api->bytes < sizeof(*api)) {
        return FX_CAPABILITY;
    }
    for (uint32_t i = 0u; i < 32u; ++i) {
        if (api->target[i] != k_zf_c301_id[i]) return FX_INTEGRITY;
    }
    g_api = api;

    uintptr_t create = 0, resume = 0, delay = 0, translate = 0;
    if (!resolve_addr("rtos.task.create", &create) ||
        !resolve_addr("rtos.task.resume", &resume) ||
        !resolve_addr("rtos.task.delay", &delay) ||
        !resolve_addr("core.translation", &translate)) return FX_CAPABILITY;
    g_task_create = (int32_t (*)(const FxRtosNativeTask *))create;
    g_task_resume = (int32_t (*)(int32_t))resume;
    g_task_delay = (int32_t (*)(uint32_t))delay;
    g_translate = (uint64_t (*)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t))translate;

    /* Phase-A synchronous barrier: map trampoline page, initialize stub, and commit
     * all 36 camera.nor.redirect spans BEFORE Create2nd returns and LiveView starts. */
    if (!open_binding("core.memory", &g_mem_h)) {
        (void)fail_at(ST_BIND_MEMORY, FX_CAPABILITY);
    } else if (!open_binding("rtos.mappings", &g_map_h)) {
        (void)fail_at(ST_BIND_MAPPINGS, FX_CAPABILITY);
    } else if (!open_binding("core.machine", &g_mach_h)) {
        (void)fail_at(ST_BIND_MACHINE, FX_CAPABILITY);
    } else if (!open_binding("camera.nor.redirect", &g_nor_h)) {
        (void)fail_at(ST_BIND_NOR, FX_CAPABILITY);
    } else if (install_tramp_page() == FX_OK) {
        ZfStubState *stub = zf_stub_state();
        zero_b(stub, (uint32_t)sizeof(ZfStubState));
        stub->magic = ZF_STUB_MAGIC;
        stub->abi_version = ZF_STUB_ABI_VERSION;
        stub->flags = ZF_STUB_FLAG_LIVEVIEW | ZF_STUB_FLAG_MENU_ENABLED;
        stub->plugin_version = 886u;
        stub->plugin_ready = 0u;
        stub->mapped_ttbr0 = 0ull;
        stub->plugin_base = (uint8_t *)(uintptr_t)&zf_plugin_init;
        stub->exec_bytes = 0u;
        stub->str_chain_va = 0ull;
        cpy_str(stub->build_tag, (uint32_t)sizeof(stub->build_tag), "ZFLUT-V8.8.6-FEN");
        stub->load_attempted = 105u;
        if (commit_patch_batch(1) == FX_OK) {
            stub->load_attempted = 106u;
        }
    }

    static _Alignas(16) uint8_t s_task_stack[TASK_STACK_BYTES];
    FxRtosNativeTask task = { 0u, 0u, 0u, (uintptr_t)&zf_photo_lut_task, TASK_PRIO, 0u,
                              TASK_STACK_BYTES, (uintptr_t)s_task_stack, 1u, UINT32_MAX };
    int32_t tid = g_task_create(&task);
    if (tid < 1) return FX_BUDGET;
    if (g_task_resume(tid) != 0) return FX_STATE;

    exports->abi = FX_RESIDENT_ABI;
    exports->bytes = (uint32_t)sizeof(FxNativeExports);
    exports->purpose = FX_MODULE_EXTENSION;
    exports->flags = 0u;
    exports->context = (void *)0;
    exports->notify = zf_fen_notify;
    return 0;
}
