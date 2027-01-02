/* SPDX-License-Identifier: GPL-3.0-only
 * zf-dx-fx — Fenestra v1.0 native resident plugin for Nikon Zf C3.01.
 *
 * Feature adapted from z8-extended modules/dx-fx ("FX Area with DX Lens"):
 * when enabled, keep the FX image area usable while a DX lens is attached.
 * The Zf C3.01 implementation uses the stock property pair that the Z8 module
 * also relies on:
 *   0x04002b0c  DX lens attribute (DX-lens predicate input)
 *   0x04002b13  FX-area exemption flag (read as 0 on a DX lens)
 * Stock guards evaluate (attr != 0 && exempt == 0) as "DX restriction".
 * v2 (real-camera feedback): v1's exemption-cell write changed menus/icons
 * but the live-view crop stayed DX. While enabled, v2 forces the exemption
 * cell to 1 pre-emptively (also before a lens is attached) and additionally
 * overrides the effective-image-area property 0x1f24 cell when it still holds
 * the DX value for the current mode (photo 1->0, video 5->4; see geometry
 * table of 0x4102c31c and mode key 0x1f8c). Disabling restores the exemption
 * cell to 0 on a DX lens and restores the effective-area cell to its DX value.
 * The DX-lens attribute cell (0x04002b0c) is never modified.
 *
 * Offline-only build; no camera connection or flash operation is performed.
 */
#include "fenestra.h"
#include "fenestra_native_sdk.h"
#include "fenestra_platform.h"
#include "dxfx_logic.h"

#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>

/* ------------------------------------------------------------------ */
/* Target identity + verified stock addresses (Zf C3.01 EG)            */
/* ------------------------------------------------------------------ */
static const uint8_t k_target_identity[32] = {
    0x68, 0x91, 0xed, 0xd2, 0x2d, 0x9a, 0x40, 0x04,
    0x2e, 0x47, 0x18, 0x48, 0x0d, 0x29, 0x08, 0x26,
    0x82, 0xbb, 0xd1, 0x2a, 0xea, 0x17, 0x2c, 0x51,
    0xf4, 0xf1, 0x64, 0xb9, 0x7f, 0x74, 0xfe, 0x08
};

#define ZF_PROP_GET_FN        UINT64_C(0x410a1d54) /* u32 get(u32 key) */
#define ZF_PROP_SET_FN        UINT64_C(0x410a205c) /* u32 set(u32 key, u32 value) */

/* Zf C3.01 stock property descriptors (called by 0x40fdbc88). */
#define ZF_DESC_GROUP_FLAG    UINT64_C(0x43ddd7c0) /* u32 present, stride 0x30 */
#define ZF_DESC_GROUP_BASE    UINT64_C(0x43ddd7d8) /* u16 first index, stride 0x30 */
#define ZF_DESC_ENTRY_TYPE    UINT64_C(0x43dc37c8) /* u32 type, stride 0x18 */
#define ZF_DESC_ENTRY_PTR     UINT64_C(0x43dc37d0) /* u64 value cell, stride 0x18 */

#define ZF_KEY_DX_ATTR        UINT32_C(0x04002b0c)
#define ZF_KEY_DX_EXEMPT      UINT32_C(0x04002b13)
#define ZF_KEY_LV_MODE        UINT32_C(0x00001f8c)
#define ZF_KEY_EFFECTIVE_AREA UINT32_C(0x00001f24)
#define ZF_KEY_PHOTO_AREA     UINT32_C(0x07000500)
#define ZF_KEY_VIDEO_AREA     UINT32_C(0x07000f00)

#define ZF_DX_ATTR_CELL       UINT64_C(0xa03e5cf88)
#define ZF_DX_EXEMPT_CELL     UINT64_C(0xa03e5cfa8)
#define ZF_EFFECTIVE_AREA_CELL UINT64_C(0xa03e5c248)

static const uint32_t k_get_preimage[4] = {
    0xa9bf7bf3u, 0x2a0003f3u, 0x97ffffecu, 0x36000120u
};
static const uint32_t k_set_preimage[4] = {
    0xf81d0ff6u, 0xa90153f5u, 0xa9027bf3u, 0xd2985916u
};

/* ------------------------------------------------------------------ */
/* RTOS / card helper prototypes from the Zf target profile             */
/* ------------------------------------------------------------------ */
typedef int32_t (*task_create_fn)(const void *task);
typedef int32_t (*task_resume_fn)(int32_t id);
typedef int32_t (*task_delay_fn)(uint32_t ms);
typedef int32_t (*card_open_fn)(const char *path, uint32_t flags, uint32_t attrs);
typedef uint32_t (*card_read_fn)(int32_t fd, void *buf, uint32_t bytes, uint32_t *done);
typedef uint32_t (*card_write_fn)(int32_t fd, const void *buf, uint32_t bytes, uint32_t *done, void *ctx);
typedef int32_t (*card_close_fn)(int32_t fd);

typedef struct {
    uint32_t attributes, reserved;
    uintptr_t context, entry;
    uint32_t priority, reserved2;
    uint64_t stack_bytes;
    uintptr_t stack;
    uint32_t processor, affinity;
} zf_task_create_record;
_Static_assert(sizeof(zf_task_create_record) == 56u, "EXPEED 7 task record size");

typedef uint32_t (*prop_get_fn)(uint32_t key);
typedef uint32_t (*prop_set_fn)(uint32_t key, uint32_t value);

/* ------------------------------------------------------------------ */
/* Static state                                                        */
/* ------------------------------------------------------------------ */
static const FxNativeBootstrap *g_api;
static task_create_fn g_task_create;
static task_resume_fn g_task_resume;
static task_delay_fn g_task_delay;
static card_open_fn g_card_open;
static card_read_fn g_card_read;
static card_write_fn g_card_write;
static card_close_fn g_card_close;
static prop_get_fn g_prop_get;
static prop_set_fn g_prop_set;

static volatile uint32_t *g_exempt_cell;
static volatile uint32_t *g_area_cell;

static _Atomic uint32_t g_enabled = 0u;
static _Atomic uint32_t g_user_changed = 0u;
static _Atomic uint32_t g_cfg_seq = 0u;
static _Atomic uint32_t g_stopping = 0u;
static _Atomic uint32_t g_ui_dirty = 1u;

static uint32_t g_overridden;
static uint32_t g_restored_on_stop;
static uint32_t g_area_overridden;
static uint32_t g_area_mode;

static uint32_t g_stat_attr, g_stat_exempt;
static uint32_t g_stat_mode, g_stat_area;
static uint32_t g_stat_photo, g_stat_video;
static uint32_t g_stat_fixed, g_stat_restored, g_stat_area_fix;
static uint32_t g_err;

static _Alignas(16) uint8_t g_task_stack[32768];
static zf_task_create_record g_task;
static int32_t g_task_id;

static const char k_cfg_path[] = "A:\\FENESTRA\\DXFX.CFG";

enum { CTL_ROOT = 1u, CTL_ENABLE = 2u, CTL_STATUS = 3u, CTL_DIAG = 4u, CTL_LAST = CTL_DIAG };

/* ------------------------------------------------------------------ */
/* Small helpers                                                       */
/* ------------------------------------------------------------------ */
static uint32_t rd32(uintptr_t address)
{
    return *(volatile uint32_t *)address;
}
static uint16_t rd16(uintptr_t address)
{
    return *(volatile uint16_t *)address;
}
static uint64_t rd64(uintptr_t address)
{
    return *(volatile uint64_t *)address;
}

static void text_set(char *dst, uint32_t cap, const char *src)
{
    uint32_t i = 0u;
    if (!dst || cap == 0u)
        return;
    while (i + 1u < cap && src && src[i]) {
        dst[i] = src[i];
        ++i;
    }
    dst[i] = 0;
}
static void text_append(char *dst, uint32_t cap, const char *src)
{
    uint32_t n = 0u;
    if (!dst || cap == 0u)
        return;
    while (n + 1u < cap && dst[n])
        ++n;
    if (n + 1u < cap)
        text_set(dst + n, cap - n, src);
}
static void text_u32(char *dst, uint32_t cap, uint32_t value)
{
    char tmp[12];
    uint32_t n = 0u;
    if (!dst || cap == 0u)
        return;
    if (value == 0u) {
        tmp[n++] = '0';
    } else {
        char rev[12];
        uint32_t r = 0u;
        while (value && r < 10u) {
            rev[r++] = (char)('0' + (value % 10u));
            value /= 10u;
        }
        while (r)
            tmp[n++] = rev[--r];
    }
    tmp[n] = 0;
    text_set(dst, cap, tmp);
}
static void text_hex4(char *dst, uint32_t cap, uint32_t value)
{
    static const char h[] = "0123456789abcdef";
    char tmp[5];
    tmp[0] = h[(value >> 12) & 15u];
    tmp[1] = h[(value >> 8) & 15u];
    tmp[2] = h[(value >> 4) & 15u];
    tmp[3] = h[value & 15u];
    tmp[4] = 0;
    text_set(dst, cap, tmp);
}

static int resolve_fn(const char *name, uintptr_t *out)
{
    FxBindingInfo info;
    FxResult r;
    if (!g_api || !name || !out)
        return 0;
    for (uint32_t i = 0u; i < (uint32_t)sizeof(info); ++i)
        ((uint8_t *)&info)[i] = 0u;
    r = g_api->resolve(g_api->context, name, 1u, &info);
    if (r != FX_OK || info.kind != FX_BIND_FUNCTION || info.address == 0u)
        return 0;
    *out = (uintptr_t)info.address;
    return 1;
}

static uint32_t prop_get(uint32_t key)
{
    return g_prop_get ? g_prop_get(key) : 0u;
}

/* Try the stock settings setter first (may refresh derived state and fire
 * notifications), then fall back to the descriptor value cell. */
static int set_effective_area(uint32_t fx, uint32_t *readback)
{
    uint32_t v;
    if (g_prop_set)
        (void)g_prop_set(ZF_KEY_EFFECTIVE_AREA, fx);
    v = prop_get(ZF_KEY_EFFECTIVE_AREA);
    if (v != fx) {
        __atomic_store_n(g_area_cell, fx, __ATOMIC_RELEASE);
        __asm__ volatile("dsb ishst" ::: "memory");
        v = prop_get(ZF_KEY_EFFECTIVE_AREA);
    }
    if (readback)
        *readback = v;
    return v == fx ? 1 : 0;
}

/* Validate the Zf C3.01 descriptor table entries and stock preimages. */
static int validate_stock_layout(void)
{
    const uint32_t group = 0x2bu;
    uint32_t flag;
    uint16_t base, count;
    uint32_t l;
    uintptr_t p;
    for (uint32_t i = 0u; i < 4u; ++i) {
        if (rd32((uintptr_t)(ZF_PROP_GET_FN + (uint64_t)i * 4u)) != k_get_preimage[i])
            return 0;
        if (rd32((uintptr_t)(ZF_PROP_SET_FN + (uint64_t)i * 4u)) != k_set_preimage[i])
            return 0;
    }
    flag = rd32((uintptr_t)(ZF_DESC_GROUP_FLAG + (uint64_t)group * 0x30u));
    base = rd16((uintptr_t)(ZF_DESC_GROUP_BASE + (uint64_t)group * 0x30u));
    count = rd16((uintptr_t)(ZF_DESC_GROUP_BASE + 2u + (uint64_t)group * 0x30u));
    if (!flag || count <= 0x13u)
        return 0;
    l = (uint32_t)base + 0x13u;
    if (rd32((uintptr_t)(ZF_DESC_ENTRY_TYPE + (uint64_t)l * 0x18u)) != 9u)
        return 0;
    p = (uintptr_t)rd64((uintptr_t)(ZF_DESC_ENTRY_PTR + (uint64_t)l * 0x18u));
    if (p != (uintptr_t)ZF_DX_EXEMPT_CELL)
        return 0;
    l = (uint32_t)base + 0x0cu;
    if (rd32((uintptr_t)(ZF_DESC_ENTRY_TYPE + (uint64_t)l * 0x18u)) != 9u)
        return 0;
    p = (uintptr_t)rd64((uintptr_t)(ZF_DESC_ENTRY_PTR + (uint64_t)l * 0x18u));
    if (p != (uintptr_t)ZF_DX_ATTR_CELL)
        return 0;
    /* Effective-image-area property 0x1f24 (group 0x1f, idx 0x24). */
    {
        const uint32_t g2 = 0x1fu;
        flag = rd32((uintptr_t)(ZF_DESC_GROUP_FLAG + (uint64_t)g2 * 0x30u));
        base = rd16((uintptr_t)(ZF_DESC_GROUP_BASE + (uint64_t)g2 * 0x30u));
        count = rd16((uintptr_t)(ZF_DESC_GROUP_BASE + 2u + (uint64_t)g2 * 0x30u));
        if (!flag || count <= 0x24u)
            return 0;
        l = (uint32_t)base + 0x24u;
        if (rd32((uintptr_t)(ZF_DESC_ENTRY_TYPE + (uint64_t)l * 0x18u)) != 9u)
            return 0;
        p = (uintptr_t)rd64((uintptr_t)(ZF_DESC_ENTRY_PTR + (uint64_t)l * 0x18u));
        if (p != (uintptr_t)ZF_EFFECTIVE_AREA_CELL)
            return 0;
    }
    g_exempt_cell = (volatile uint32_t *)ZF_DX_EXEMPT_CELL;
    g_area_cell = (volatile uint32_t *)ZF_EFFECTIVE_AREA_CELL;
    return 1;
}

/* ------------------------------------------------------------------ */
/* Card config                                                         */
/* ------------------------------------------------------------------ */
static int card_read_exact(const char *path, void *dst, uint32_t bytes)
{
    int32_t fd;
    uint32_t total = 0u;
    uint8_t *p = (uint8_t *)dst;
    if (!g_card_open || !g_card_read || !g_card_close || !path || !dst || bytes == 0u)
        return -1;
    fd = g_card_open(path, 0u, 0u);
    if (fd < 0) {
        uint32_t err = (uint32_t)fd;
        return (err == UINT32_C(0x80000010) || err == UINT32_C(0x80001001)) ? 1 : -1;
    }
    while (total < bytes) {
        uint32_t got = 0u;
        uint32_t rc = g_card_read(fd, p + total, bytes - total, &got);
        if (rc != 0u || got == 0u || got > bytes - total) {
            (void)g_card_close(fd);
            return -1;
        }
        total += got;
    }
    if (g_card_close(fd) != 0)
        return -1;
    return 0;
}

static int card_write_exact(const char *path, const void *src, uint32_t bytes)
{
    int32_t fd;
    uint32_t done = 0u;
    uint32_t rc;
    int32_t closed;
    if (!g_card_open || !g_card_write || !g_card_close || !path || !src || bytes == 0u)
        return 0;
    fd = g_card_open(path, UINT32_C(0x301), 0u);
    if (fd < 0)
        return 0;
    rc = g_card_write(fd, src, bytes, &done, NULL);
    closed = g_card_close(fd);
    return (rc == 0u && done == bytes && closed == 0) ? 1 : 0;
}

static void save_config(uint32_t enabled)
{
    DxfxConfig f;
    uint32_t seq = atomic_fetch_add_explicit(&g_cfg_seq, 1u, memory_order_relaxed) + 1u;
    dxfx_config_finalize(&f, enabled, seq);
    (void)card_write_exact(k_cfg_path, &f, (uint32_t)sizeof(f));
}

/* ------------------------------------------------------------------ */
/* UI                                                                  */
/* ------------------------------------------------------------------ */
static void build_texts(char *root, char *status, char *diag, uint32_t cap)
{
    uint32_t en = atomic_load_explicit(&g_enabled, memory_order_acquire);
    text_set(root, cap, en ? "On: FX area allowed with DX lens" : "Off: stock (DX lens forces DX)");

    text_set(status, cap, "attr=");
    text_u32(status, cap, g_stat_attr);
    text_append(status, cap, " ex=");
    text_u32(status, cap, g_stat_exempt);
    text_append(status, cap, " m=");
    text_u32(status, cap, g_stat_mode);
    text_append(status, cap, " a=");
    text_u32(status, cap, g_stat_area);
    text_append(status, cap, " p=");
    text_u32(status, cap, g_stat_photo);
    text_append(status, cap, " v=");
    text_u32(status, cap, g_stat_video);

    text_set(diag, cap, "fix=");
    text_u32(diag, cap, g_stat_fixed);
    text_append(diag, cap, " afix=");
    text_u32(diag, cap, g_stat_area_fix);
    text_append(diag, cap, " rs=");
    text_u32(diag, cap, g_stat_restored);
    text_append(diag, cap, " err=0x");
    text_hex4(diag, cap, g_err);
}

static int text_same(const char *a, const char *b, uint32_t cap)
{
    for (uint32_t i = 0u; i < cap; ++i) {
        if (a[i] != b[i])
            return 0;
        if (!a[i])
            return 1;
    }
    return 1;
}

static FxResult ui_put(uint32_t id, uint32_t parent, uint32_t kind, uint32_t flags,
                       uint32_t value, const char *label, const char *text)
{
    FxUiControl c;
    for (uint32_t i = 0u; i < (uint32_t)sizeof(c); ++i)
        ((uint8_t *)&c)[i] = 0u;
    c.abi = FX_UI_CONTROL_ABI;
    c.bytes = (uint32_t)sizeof(c);
    c.id = id;
    c.parent = parent;
    c.kind = kind;
    c.flags = flags;
    c.value = value;
    text_set(c.label, (uint32_t)sizeof(c.label), label);
    text_set(c.text, (uint32_t)sizeof(c.text), text);
    return fx_native_ui_put(g_api, &c);
}

static char last_root[FX_UI_TEXT], last_status[FX_UI_TEXT], last_diag[FX_UI_TEXT];

static void put_all_controls(void)
{
    char root[FX_UI_TEXT], status[FX_UI_TEXT], diag[FX_UI_TEXT];
    uint32_t en;
    FxResult r;
    if (!g_api)
        return;
    en = atomic_load_explicit(&g_enabled, memory_order_acquire);
    build_texts(root, status, diag, (uint32_t)sizeof(root));
    r = ui_put(CTL_ROOT, 0u, FX_UI_PAGE, FX_UI_ROOT | FX_UI_VISIBLE | FX_UI_ENABLED, 0u,
               "FX Area with DX Lens", root);
    if (r != FX_OK) {
        atomic_store_explicit(&g_ui_dirty, 1u, memory_order_release);
        return;
    }
    r = ui_put(CTL_ENABLE, CTL_ROOT, FX_UI_SWITCH, FX_UI_VISIBLE | FX_UI_ENABLED, en,
               "Enable", "");
    if (r != FX_OK) {
        atomic_store_explicit(&g_ui_dirty, 1u, memory_order_release);
        return;
    }
    r = ui_put(CTL_STATUS, CTL_ROOT, FX_UI_ACTION, FX_UI_VISIBLE | FX_UI_ENABLED, 0u,
               "Status", status);
    if (r != FX_OK) {
        atomic_store_explicit(&g_ui_dirty, 1u, memory_order_release);
        return;
    }
    r = ui_put(CTL_DIAG, CTL_ROOT, FX_UI_ACTION, FX_UI_VISIBLE | FX_UI_ENABLED, 0u,
               "Diagnostics", diag);
    if (r != FX_OK) {
        atomic_store_explicit(&g_ui_dirty, 1u, memory_order_release);
        return;
    }
    text_set(last_root, (uint32_t)sizeof(last_root), root);
    text_set(last_status, (uint32_t)sizeof(last_status), status);
    text_set(last_diag, (uint32_t)sizeof(last_diag), diag);
    atomic_store_explicit(&g_ui_dirty, 0u, memory_order_release);
}

static void refresh_texts_if_changed(void)
{
    char root[FX_UI_TEXT], status[FX_UI_TEXT], diag[FX_UI_TEXT];
    build_texts(root, status, diag, (uint32_t)sizeof(root));
    if (!text_same(root, last_root, (uint32_t)sizeof(root)) ||
        !text_same(status, last_status, (uint32_t)sizeof(status)) ||
        !text_same(diag, last_diag, (uint32_t)sizeof(diag)))
        atomic_store_explicit(&g_ui_dirty, 1u, memory_order_release);
}

static void commit_enabled(uint32_t enabled)
{
    enabled = enabled ? 1u : 0u;
    atomic_store_explicit(&g_user_changed, 1u, memory_order_release);
    atomic_store_explicit(&g_enabled, enabled, memory_order_release);
    save_config(enabled);
    atomic_store_explicit(&g_ui_dirty, 1u, memory_order_release);
}

static void handle_ui_event(const FxUiEvent *e)
{
    if (!e)
        return;
    if (e->control != CTL_ENABLE)
        return;
    /* SWITCH rows use the picker: option 0 = Off, option 1 = On; selecting
     * an option routes exactly one FX_INPUT_CHANGE event with value 0/1.
     * Do not also handle ACTIVATE here (avoids double commit if a host emits
     * both events for one press). */
    if (e->event == FX_INPUT_CHANGE && e->value <= 1u)
        commit_enabled(e->value);
}

static void poll_ui_events(void)
{
    if (!g_api)
        return;
    for (uint32_t n = 0u; n < 16u; ++n) {
        const uint64_t args[4] = {FX_UI_POLL, 0u, 0u, 0u};
        FxServiceReply rep;
        FxUiEvent e;
        FxResult r;
        for (uint32_t i = 0u; i < (uint32_t)sizeof(rep); ++i)
            ((uint8_t *)&rep)[i] = 0u;
        r = fx_native_request(g_api, FX_S_UI, args, NULL, 0u, &rep);
        if (r == FX_EMPTY || r == FX_BUSY || r != FX_OK)
            break;
        if (rep.bytes < sizeof(FxUiEvent))
            break;
        for (uint32_t i = 0u; i < (uint32_t)sizeof(e); ++i)
            ((uint8_t *)&e)[i] = ((const uint8_t *)rep.data)[i];
        handle_ui_event(&e);
    }
}

/* ------------------------------------------------------------------ */
/* Gate: DX-lens exemption cell                                        */
/* ------------------------------------------------------------------ */
static void gate_step(void)
{
    uint32_t enabled = atomic_load_explicit(&g_enabled, memory_order_acquire);
    uint32_t attr = prop_get(ZF_KEY_DX_ATTR);
    uint32_t exempt = prop_get(ZF_KEY_DX_EXEMPT);
    uint32_t mode = prop_get(ZF_KEY_LV_MODE);
    uint32_t area = prop_get(ZF_KEY_EFFECTIVE_AREA);
    uint32_t step = dxfx_gate_decision(enabled, attr, exempt, g_overridden);

    if (step == DXFX_STEP_FORCE_EXEMPT) {
        __atomic_store_n(g_exempt_cell, 1u, __ATOMIC_RELEASE);
        __asm__ volatile("dsb ishst" ::: "memory");
        g_overridden = 1u;
        if (prop_get(ZF_KEY_DX_EXEMPT) != 0u) {
            ++g_stat_fixed;
            g_err = 0u;
        } else {
            g_err = 0x21u;
        }
    } else if (step == DXFX_STEP_RESTORE_EXEMPT) {
        __atomic_store_n(g_exempt_cell, 0u, __ATOMIC_RELEASE);
        __asm__ volatile("dsb ishst" ::: "memory");
        if (prop_get(ZF_KEY_DX_EXEMPT) == 0u) {
            ++g_stat_restored;
            g_err = 0u;
        } else {
            g_err = 0x22u;
        }
        g_overridden = 0u;
    }
    g_overridden = dxfx_gate_next_overridden(enabled, step, g_overridden);

    /* Effective-image-area property 0x1f24: undo the DX value while a DX
     * lens is attached and the plugin is enabled; restore on disable. */
    if (dxfx_area_should_fix(enabled, attr, mode, area)) {
        uint32_t fx = dxfx_area_fx_value(mode);
        if (set_effective_area(fx, NULL)) {
            ++g_stat_area_fix;
            g_area_overridden = 1u;
            g_area_mode = mode;
            g_err = 0u;
        } else {
            g_err = 0x31u;
        }
    } else if (!enabled && g_area_overridden) {
        if (attr != 0u && mode == g_area_mode && area == dxfx_area_fx_value(g_area_mode)) {
            uint32_t dx = dxfx_area_dx_value(g_area_mode);
            if (!set_effective_area(dx, NULL))
                g_err = 0x32u;
        }
        g_area_overridden = 0u;
    } else if (enabled && attr == 0u) {
        g_area_overridden = 0u;
    }
    g_stat_attr = attr;
    g_stat_exempt = prop_get(ZF_KEY_DX_EXEMPT);
    g_stat_mode = prop_get(ZF_KEY_LV_MODE);
    g_stat_area = prop_get(ZF_KEY_EFFECTIVE_AREA);
    g_stat_photo = prop_get(ZF_KEY_PHOTO_AREA);
    g_stat_video = prop_get(ZF_KEY_VIDEO_AREA);
}

static void restore_on_stop(void)
{
    if (g_restored_on_stop)
        return;
    g_restored_on_stop = 1u;
    if (g_overridden && g_exempt_cell && prop_get(ZF_KEY_DX_ATTR) != 0u &&
        prop_get(ZF_KEY_DX_EXEMPT) != 0u) {
        __atomic_store_n(g_exempt_cell, 0u, __ATOMIC_RELEASE);
        __asm__ volatile("dsb ishst" ::: "memory");
    }
    if (g_area_overridden && g_area_cell && prop_get(ZF_KEY_DX_ATTR) != 0u &&
        prop_get(ZF_KEY_LV_MODE) == g_area_mode &&
        prop_get(ZF_KEY_EFFECTIVE_AREA) == dxfx_area_fx_value(g_area_mode)) {
        (void)set_effective_area(dxfx_area_dx_value(g_area_mode), NULL);
    }
    g_overridden = 0u;
    g_area_overridden = 0u;
}

/* ------------------------------------------------------------------ */
/* Module task                                                         */
/* ------------------------------------------------------------------ */
static void dxfx_task_main(void *arg)
{
    uint32_t tick = 0u;
    uint32_t cfg_attempts = 0u;
    int cfg_done = 0;
    (void)arg;

    (void)g_task_delay(300u);
    for (;;) {
        if (!atomic_load_explicit(&g_stopping, memory_order_acquire)) {
            poll_ui_events();
            gate_step();
            refresh_texts_if_changed();
            if (atomic_load_explicit(&g_ui_dirty, memory_order_acquire))
                put_all_controls();
            ++tick;
            if (tick >= 50u && !cfg_done) {
                if (atomic_load_explicit(&g_user_changed, memory_order_acquire)) {
                    cfg_done = 1;
                } else {
                    DxfxConfig f;
                    int rc = card_read_exact(k_cfg_path, &f, (uint32_t)sizeof(f));
                    if (rc == 0) {
                        if (dxfx_config_valid(&f) &&
                            !atomic_load_explicit(&g_user_changed, memory_order_acquire)) {
                            atomic_store_explicit(&g_cfg_seq, f.seq, memory_order_release);
                            if (f.enabled)
                                atomic_store_explicit(&g_enabled, 1u, memory_order_release);
                            atomic_store_explicit(&g_ui_dirty, 1u, memory_order_release);
                        }
                        cfg_done = 1;
                    } else if (rc == 1) {
                        cfg_done = 1;
                    } else {
                        ++cfg_attempts;
                        if (cfg_attempts >= 8u)
                            cfg_done = 1;
                    }
                }
            }
        } else {
            restore_on_stop();
        }
        (void)g_task_delay(100u);
    }
}

static FxResult dxfx_notify(void *context, uint32_t event)
{
    (void)context;
    (void)event;
    atomic_store_explicit(&g_stopping, 1u, memory_order_release);
    return FX_OK;
}

int fenestra_native_entry(const FxNativeBootstrap *api, FxNativeExports *exports)
{
    uintptr_t addr;
    int32_t tid;
    int32_t started;

    if (!api || !exports || api->abi != FX_RESIDENT_ABI || api->bytes < sizeof(*api) ||
        exports->bytes < FX_NATIVE_EXPORTS_V1_BYTES)
        return FX_CAPABILITY;
    for (uint32_t i = 0u; i < 32u; ++i) {
        if (api->target[i] != k_target_identity[i])
            return FX_CAPABILITY;
    }
    g_api = api;

    if (!resolve_fn("rtos.task.create", &addr))
        return FX_CAPABILITY;
    g_task_create = (task_create_fn)addr;
    if (!resolve_fn("rtos.task.resume", &addr))
        return FX_CAPABILITY;
    g_task_resume = (task_resume_fn)addr;
    if (!resolve_fn("rtos.task.delay", &addr))
        return FX_CAPABILITY;
    g_task_delay = (task_delay_fn)addr;

    addr = 0u;
    g_card_open = resolve_fn("camera.card.open", &addr) ? (card_open_fn)addr : NULL;
    addr = 0u;
    g_card_read = resolve_fn("camera.card.read", &addr) ? (card_read_fn)addr : NULL;
    addr = 0u;
    g_card_write = resolve_fn("camera.card.write", &addr) ? (card_write_fn)addr : NULL;
    addr = 0u;
    g_card_close = resolve_fn("camera.card.close", &addr) ? (card_close_fn)addr : NULL;

    if (!validate_stock_layout())
        return FX_INTEGRITY;
    g_prop_get = (prop_get_fn)(uintptr_t)ZF_PROP_GET_FN;
    g_prop_set = (prop_set_fn)(uintptr_t)ZF_PROP_SET_FN;

    for (uint32_t i = 0u; i < (uint32_t)sizeof(g_task); ++i)
        ((uint8_t *)&g_task)[i] = 0u;
    g_task.context = 0u;
    g_task.entry = (uintptr_t)(void (*)(void *))dxfx_task_main;
    g_task.priority = 28u;
    g_task.stack_bytes = (uint64_t)sizeof(g_task_stack);
    g_task.stack = (uintptr_t)g_task_stack;
    g_task.processor = 1u;
    g_task.affinity = UINT32_MAX;
    tid = g_task_create(&g_task);
    if (tid < 1)
        return FX_IO;
    started = g_task_resume(tid);
    if (started != 0)
        return FX_IO;
    g_task_id = tid;

    exports->abi = FX_RESIDENT_ABI;
    exports->bytes = (uint32_t)sizeof(*exports);
    exports->purpose = FX_MODULE_EXTENSION;
    exports->flags = 0u;
    exports->context = NULL;
    exports->notify = dxfx_notify;
    return 0;
}
