/* SPDX-License-Identifier: GPL-3.0-only
 * zf-ai-af - Fenestra v1.0 native resident plugin for Nikon Zf C3.01.
 *
 * Ports the portable core of z8-extended modules/ai-af (Nikon Z8) "AF
 * Strategy" feature to Fenestra v1.0:
 *   - AFOPT0/1.CFG dual-slot CRC32 settings codec ('ZAF1' v1, 64 B)
 *   - Scene Preset / AF Style / feature-mask semantics of ext_cfg.c/ext_menu_ui.c
 *   - retained pure AI-AF algorithm cores (SubjectPolicy v2, Hook B1/L4
 *     AF-ROI, CVT1 thresholds, face geometry/gallery, IPU snapshot probe) are
 *     compiled into the module and host-tested; see PROGRESS.md for what is
 *     wired in this version.
 *
 * v12 abandons the Wave 2 AI Eye producer/endpoint and Core 2 HD Sub-NPU
 * feature stack: their UI rows, menu actions, module-bus code and Core 2 /
 * FaceNP / HD-crop / M1 / Auto-HD / hot-loader units are removed from the
 * build (vendored upstream files stay byte-identical but are not compiled).
 *
 * Fenestra v1.0 side:
 *   - native EL1 v4 module (entry_abi == 2), built for zf-c301;
 *   - settings page under WonderLantern module pages;
 *   - settings persisted to A:\FENESTRA\AFOPT0.CFG / AFOPT1.CFG;
 *   - optional L4 writeback preference persisted to A:\FENESTRA\AIAF_L4.CFG
 *     (16 B 'ZFL1' v1, separate from the frozen 64 B AFOPT ABI).
 *
 * The Zf C3.01 bridge installs commit + B1 RAM-slot hooks and optional L4
 * post-copy hook. Failure is fail-closed; no NOR/NVM is written.
 */
#include "fenestra.h"
#include "fenestra_native_sdk.h"
#include "fenestra_platform.h"
#include "fenestra_sdk.h"

#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "aiaf_port_config.h"
#include "aiaf_core.h"
#include "zf_bridge.h"

/* Verified Zf C3.01 application identity (targets/zf-c301.json). */
static const uint8_t k_target_sha256[32] = {
    0x68, 0x91, 0xed, 0xd2, 0x2d, 0x9a, 0x40, 0x04,
    0x2e, 0x47, 0x18, 0x48, 0x0d, 0x29, 0x08, 0x26,
    0x82, 0xbb, 0xd1, 0x2a, 0xea, 0x17, 0x2c, 0x51,
    0xf4, 0xf1, 0x64, 0xb9, 0x7f, 0x74, 0xfe, 0x08
};

/* ------------------------------------------------------------------ */
/* Zf profile binding prototypes (Fenestra target zf-c301)              */
/* ------------------------------------------------------------------ */
typedef int32_t (*task_create_fn)(const void *task);
typedef int32_t (*task_resume_fn)(int32_t id);
typedef int32_t (*task_delay_fn)(uint32_t ms);
typedef int32_t (*card_open_fn)(const char *path, uint32_t flags, uint32_t attrs);
typedef uint32_t (*card_read_fn)(int32_t fd, void *buf, uint32_t bytes, uint32_t *done);
typedef uint32_t (*card_write_fn)(int32_t fd, const void *buf, uint32_t bytes, uint32_t *done,
                                  void *ctx);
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

/* ------------------------------------------------------------------ */
/* Static module state                                                 */
/* ------------------------------------------------------------------ */
static const FxNativeBootstrap *g_api;
static task_create_fn g_task_create;
static task_resume_fn g_task_resume;
static task_delay_fn g_task_delay;
static card_open_fn g_card_open;
static card_read_fn g_card_read;
static card_write_fn g_card_write;
static card_close_fn g_card_close;

static _Atomic uint32_t g_stopping = 0u;
static _Atomic uint32_t g_ui_dirty = 1u;
static _Atomic uint32_t g_user_changed = 0u;
static _Atomic uint32_t g_cfg_seq = 0u;
static _Atomic uint32_t g_cfg_slot = 0u;
static _Atomic uint32_t g_cfg_slot_valid = 0u;
static _Atomic uint32_t g_bridge_attempts = 0u;

/* Task-thread-owned state (entry publishes the task before touching it). */
static ExtAfOptCfg g_cfg;
static _Alignas(16) uint8_t g_cfg_raw[64];

/* UI task stack and record (must stay valid for module lifetime). */
static _Alignas(16) uint8_t g_task_stack[32768];
static zf_task_create_record g_task;
static int32_t g_task_id;

extern void aiaf_core_link_anchor(void);

static const char k_cfg_path0[] = "A:\\FENESTRA\\AFOPT0.CFG";
static const char k_cfg_path1[] = "A:\\FENESTRA\\AFOPT1.CFG";
static const char k_l4_cfg_path[] = "A:\\FENESTRA\\AIAF_L4.CFG";

/* UI control ids: root 1, rows 2..11 (published ids echoed by FxUiEvent.control). */
enum {
    CTL_ROOT = 1u,
    CTL_MASTER = 2u,
    CTL_PRESET = 3u,
    CTL_STYLE = 4u,
    CTL_STICKY = 5u,
    CTL_COAST = 6u,
    CTL_PART = 7u,
    CTL_DEPTH = 8u,
    CTL_L4 = 9u,
    CTL_STATUS = 10u,
    CTL_BRIDGE = 11u,
    CTL_LAST = CTL_BRIDGE
};

/* ------------------------------------------------------------------ */
/* Small local helpers (no libc)                                       */
/* ------------------------------------------------------------------ */
static void bytes_zero(void *dst, size_t n)
{
    uint8_t *p = (uint8_t *)dst;
    size_t i;
    for (i = 0u; i < n; ++i) {
        p[i] = 0u;
    }
}

static int bytes_equal(const void *a, const void *b, size_t n)
{
    const uint8_t *x = (const uint8_t *)a;
    const uint8_t *y = (const uint8_t *)b;
    size_t i;
    uint8_t diff = 0u;
    for (i = 0u; i < n; ++i) {
        diff |= (uint8_t)(x[i] ^ y[i]);
    }
    return diff == 0u;
}

static void text_set(char *dst, uint32_t cap, const char *src)
{
    uint32_t i = 0u;
    if (!dst || cap == 0u) {
        return;
    }
    if (src) {
        while (i + 1u < cap && src[i] != '\0') {
            dst[i] = src[i];
            ++i;
        }
    }
    dst[i] = '\0';
}

static uint32_t text_len(const char *s)
{
    uint32_t n = 0u;
    if (!s) {
        return 0u;
    }
    while (s[n] != '\0') {
        ++n;
    }
    return n;
}

static void text_append(char *dst, uint32_t cap, const char *src)
{
    uint32_t n;
    if (!dst || cap == 0u || !src) {
        return;
    }
    n = text_len(dst);
    if (n >= cap) {
        return;
    }
    text_set(dst + n, cap - n, src);
}

static void text_u32(char *dst, uint32_t cap, uint32_t value)
{
    char tmp[16];
    uint32_t n = 0u;
    if (!dst || cap == 0u) {
        return;
    }
    if (value == 0u) {
        text_append(dst, cap, "0");
        return;
    }
    while (value > 0u && n < sizeof(tmp)) {
        tmp[n++] = (char)('0' + (value % 10u));
        value /= 10u;
    }
    while (n > 0u) {
        char one[2];
        one[0] = tmp[--n];
        one[1] = '\0';
        text_append(dst, cap, one);
    }
}

/* ------------------------------------------------------------------ */
/* Binding resolution + card helpers                                   */
/* ------------------------------------------------------------------ */
static int resolve_fn(const char *name, uintptr_t *out)
{
    FxBindingInfo info;
    FxResult r;
    if (!g_api || !name || !out) {
        return 0;
    }
    bytes_zero(&info, sizeof(info));
    r = g_api->resolve(g_api->context, name, 1u, &info);
    if (r != FX_OK || info.kind != FX_BIND_FUNCTION || info.address == 0u) {
        return 0;
    }
    *out = (uintptr_t)info.address;
    return 1;
}

static int card_errno_is_missing(uint32_t err)
{
    return err == UINT32_C(0x80000010) || err == UINT32_C(0x80001001);
}

/* Returns 0 = read exactly, 1 = file missing, -1 = I/O error. */
static int card_read_exact(const char *path, void *dst, uint32_t bytes)
{
    int32_t fd;
    uint32_t total = 0u;
    uint8_t *p = (uint8_t *)dst;
    if (!g_card_open || !g_card_read || !g_card_close || !path || !dst || bytes == 0u) {
        return -1;
    }
    fd = g_card_open(path, 0u, 0u);
    if (fd < 0) {
        return card_errno_is_missing((uint32_t)fd) ? 1 : -1;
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
    if (g_card_close(fd) != 0) {
        return -1;
    }
    return 0;
}

static int card_write_exact(const char *path, const void *src, uint32_t bytes)
{
    int32_t fd;
    uint32_t done = 0u;
    uint32_t rc;
    int32_t closed;
    if (!g_card_open || !g_card_write || !g_card_close || !path || !src || bytes == 0u) {
        return 0;
    }
    fd = g_card_open(path, UINT32_C(0x301), 0u);
    if (fd < 0) {
        return 0;
    }
    rc = g_card_write(fd, src, bytes, &done, NULL);
    closed = g_card_close(fd);
    return (rc == 0u && done == bytes && closed == 0) ? 1 : 0;
}

/* ------------------------------------------------------------------ */
/* Settings load/save (dual-slot AFOPT0/1.CFG)                         */
/* ------------------------------------------------------------------ */
static int load_cfg_from_card(int *have_cfg)
{
    ExtAfOptCfg c0, c1, picked;
    int have0 = 0, have1 = 0;
    uint32_t slot = 0u;
    int r0, r1;

    if (have_cfg) {
        *have_cfg = 0;
    }
    r0 = card_read_exact(k_cfg_path0, g_cfg_raw, (uint32_t)sizeof(g_cfg_raw));
    if (r0 < 0) {
        return -1;
    }
    if (r0 == 0 && aiaf_cfg_parse(&c0, g_cfg_raw)) {
        have0 = 1;
    }
    r1 = card_read_exact(k_cfg_path1, g_cfg_raw, (uint32_t)sizeof(g_cfg_raw));
    if (r1 < 0) {
        return -1;
    }
    if (r1 == 0 && aiaf_cfg_parse(&c1, g_cfg_raw)) {
        have1 = 1;
    }
    if (aiaf_cfg_pick(have0 ? &c0 : NULL, have1 ? &c1 : NULL, &picked, &slot)) {
        g_cfg = picked;
        if (have_cfg) {
            *have_cfg = 1;
        }
        atomic_store_explicit(&g_cfg_slot, slot, memory_order_release);
        atomic_store_explicit(&g_cfg_slot_valid, 1u, memory_order_release);
        atomic_store_explicit(&g_cfg_seq, g_cfg.seq, memory_order_release);
    } else {
        aiaf_cfg_default(&g_cfg);
        atomic_store_explicit(&g_cfg_slot, 0u, memory_order_release);
        atomic_store_explicit(&g_cfg_slot_valid, 0u, memory_order_release);
        atomic_store_explicit(&g_cfg_seq, 0u, memory_order_release);
    }
    atomic_store_explicit(&g_ui_dirty, 1u, memory_order_release);
    return 0;
}

static int save_cfg_to_card(uint32_t seq)
{
    ExtAfOptCfg out;
    uint32_t slot;
    int ok;
    out = g_cfg;
    aiaf_cfg_finalize(&out, seq);
    slot = aiaf_cfg_write_slot(
        atomic_load_explicit(&g_cfg_slot_valid, memory_order_acquire),
        atomic_load_explicit(&g_cfg_slot, memory_order_acquire));
    ok = card_write_exact(slot == 0u ? k_cfg_path0 : k_cfg_path1, &out,
                          (uint32_t)sizeof(out));
    if (ok) {
        g_cfg = out;
        atomic_store_explicit(&g_cfg_slot, slot, memory_order_release);
        atomic_store_explicit(&g_cfg_slot_valid, 1u, memory_order_release);
        atomic_store_explicit(&g_cfg_seq, seq, memory_order_release);
    }
    return ok;
}

static int load_l4_cfg_from_card(void)
{
    uint8_t raw[AIAF_L4_CFG_BYTES];
    int on = 0;
    if (card_read_exact(k_l4_cfg_path, raw, (uint32_t)sizeof(raw)) == 0) {
        if (!aiaf_l4_cfg_parse(raw, &on)) {
            on = 0;
        }
    }
    return on;
}

static int save_l4_cfg_to_card(int on)
{
    uint8_t raw[AIAF_L4_CFG_BYTES];
    if (!aiaf_l4_cfg_encode(raw, on ? 1 : 0)) {
        return 0;
    }
    return card_write_exact(k_l4_cfg_path, raw, (uint32_t)sizeof(raw));
}

static void commit_cfg(void)
{
    uint32_t seq = atomic_fetch_add_explicit(&g_cfg_seq, 1u, memory_order_acq_rel) + 1u;
    atomic_store_explicit(&g_user_changed, 1u, memory_order_release);
    if (save_cfg_to_card(seq)) {
        /* Keep the standalone L4 preference file in sync when AFOPT is saved so
         * a stale file from a deleted/reset AFOPT cannot reappear after a later
         * save. */
        (void)save_l4_cfg_to_card(zf_bridge_l4_requested() ? 1 : 0);
    }
    zf_bridge_apply_cfg(&g_cfg);
    atomic_store_explicit(&g_ui_dirty, 1u, memory_order_release);
}

/* Persist the L4 toggle only when BOTH the main AFOPT and the standalone L4
 * file were written. This prevents a fresh-card / failed-AFOPT case from
 * showing On now and silently reverting to Off after the next boot. */
static int commit_l4_toggle(int on)
{
    uint32_t seq = atomic_fetch_add_explicit(&g_cfg_seq, 1u, memory_order_acq_rel) + 1u;
    if (!save_cfg_to_card(seq)) {
        return 0;
    }
    if (!save_l4_cfg_to_card(on)) {
        return 0;
    }
    atomic_store_explicit(&g_user_changed, 1u, memory_order_release);
    zf_bridge_set_l4_writeback(on);
    zf_bridge_apply_cfg(&g_cfg);
    atomic_store_explicit(&g_ui_dirty, 1u, memory_order_release);
    return 1;
}

/* ------------------------------------------------------------------ */
/* UI controls                                                         */
/* ------------------------------------------------------------------ */
static const char *preset_name(uint32_t p)
{
    static const char *const names[Z8_AF_PRESET_COUNT] = {
        "Wildlife", "Portrait & Event", "Sports & Action", "Motorsport & Air", "Custom CFG"
    };
    return names[(p < Z8_AF_PRESET_COUNT) ? p : 0u];
}

static const char *style_name(uint32_t s)
{
    static const char *const names[4] = {"Standard", "Panasonic style", "Sony style", "Hybrid"};
    return names[s & 3u];
}

static const char *onoff(int on)
{
    return on ? "On" : "Off";
}

static void build_root_text(char *out, uint32_t cap)
{
    text_set(out, cap, "Master ");
    text_append(out, cap, onoff(aiaf_feature_on(&g_cfg, AIAF_ACT_MASTER)));
    text_append(out, cap, " | ");
    text_append(out, cap, preset_name(g_cfg.preset));
    text_append(out, cap, " | ");
    if (zf_bridge_installed() && zf_bridge_b1_installed()) {
        text_append(out, cap, zf_bridge_enabled() ? "hooks OK" : "hooks OK (bypass)");
    } else if (zf_bridge_installed()) {
        text_append(out, cap, "SP OK; B1 ");
        if (zf_bridge_b1_last_error() == ZF_BRIDGE_ERR_STATE) {
            text_append(out, cap, "pending");
        } else {
            text_append(out, cap, "ERR ");
            text_u32(out, cap, (uint32_t)(-zf_bridge_b1_last_error()));
        }
    } else if (zf_bridge_last_error() == ZF_BRIDGE_ERR_STATE) {
        text_append(out, cap, "hook pending");
    } else {
        text_append(out, cap, "hook ERR ");
        text_u32(out, cap, (uint32_t)(-zf_bridge_last_error()));
    }
}

static void build_row_text(uint32_t id, char *out, uint32_t cap)
{
    switch (id) {
    case CTL_MASTER:
        text_set(out, cap, onoff(aiaf_feature_on(&g_cfg, AIAF_ACT_MASTER)));
        break;
    case CTL_PRESET:
        text_set(out, cap, preset_name(g_cfg.preset));
        break;
    case CTL_STYLE:
        text_set(out, cap, style_name(aiaf_style_get(&g_cfg)));
        break;
    case CTL_STICKY:
        text_set(out, cap, onoff(aiaf_feature_on(&g_cfg, AIAF_ACT_STICKY)));
        break;
    case CTL_COAST:
        text_set(out, cap, onoff(aiaf_feature_on(&g_cfg, AIAF_ACT_COAST)));
        break;
    case CTL_PART:
        text_set(out, cap, onoff(aiaf_feature_on(&g_cfg, AIAF_ACT_PART)));
        break;
    case CTL_DEPTH:
        text_set(out, cap, onoff(aiaf_feature_on(&g_cfg, AIAF_ACT_DEPTH)));
        break;
    case CTL_L4:
        if (!zf_bridge_l4_requested()) {
            text_set(out, cap, "Off");
        } else if (zf_bridge_l4_active()) {
            text_set(out, cap, "On");
        } else if (zf_bridge_l4_installed()) {
            text_set(out, cap, "Installed");
        } else if (zf_bridge_l4_last_error() == ZF_BRIDGE_ERR_STATE) {
            text_set(out, cap, "On (pending)");
        } else {
            text_set(out, cap, "ERR ");
            text_u32(out, cap, (uint32_t)(-zf_bridge_l4_last_error()));
        }
        break;
    case CTL_STATUS:
        /* P / B1 = SubjectPolicy / Hook B1 packet-gate call counters. */
        text_set(out, cap, "P ");
        text_u32(out, cap, zf_bridge_policy_calls());
        text_append(out, cap, " B1 ");
        text_u32(out, cap, zf_bridge_b1_gate_calls());
        if (zf_bridge_l4_requested()) {
            text_append(out, cap, " L4 ");
            text_u32(out, cap, zf_bridge_l4_sync_hits());
        }
        break;
    case CTL_BRIDGE:
        if (zf_bridge_installed() && zf_bridge_b1_installed()) {
            text_set(out, cap, zf_bridge_l4_active() ? "Hooks OK SP+B1+L4"
                                                     : "Hooks OK SP+B1");
        } else if (zf_bridge_installed()) {
            text_set(out, cap, "SP OK B1 ");
            if (zf_bridge_b1_last_error() == ZF_BRIDGE_ERR_STATE) {
                text_append(out, cap, "pend");
            } else {
                text_append(out, cap, "ERR ");
                text_u32(out, cap, (uint32_t)(-zf_bridge_b1_last_error()));
            }
        } else if (zf_bridge_last_error() == ZF_BRIDGE_ERR_STATE) {
            text_set(out, cap, "Hook pending");
        } else {
            text_set(out, cap, "Hook ERR ");
            text_u32(out, cap, (uint32_t)(-zf_bridge_last_error()));
        }
        break;
    default:
        text_set(out, cap, "");
        break;
    }
}

static FxResult ui_put(uint32_t id, uint32_t parent, uint32_t kind, uint32_t flags,
                       const char *label, const char *text)
{
    FxUiControl c;
    bytes_zero(&c, sizeof(c));
    c.abi = FX_UI_CONTROL_ABI;
    c.bytes = (uint32_t)sizeof(c);
    c.id = id;
    c.parent = parent;
    c.kind = kind;
    c.flags = flags;
    text_set(c.label, (uint32_t)sizeof(c.label), label);
    text_set(c.text, (uint32_t)sizeof(c.text), text);
    return fx_native_ui_put(g_api, &c);
}

static int control_to_action(uint32_t id, uint32_t *action)
{
    switch (id) {
    case CTL_MASTER: *action = AIAF_ACT_MASTER; return 1;
    case CTL_PRESET: *action = AIAF_ACT_PRESET; return 1;
    case CTL_STYLE:  *action = AIAF_ACT_STYLE;  return 1;
    case CTL_STICKY: *action = AIAF_ACT_STICKY; return 1;
    case CTL_COAST:  *action = AIAF_ACT_COAST;  return 1;
    case CTL_PART:   *action = AIAF_ACT_PART;   return 1;
    case CTL_DEPTH:  *action = AIAF_ACT_DEPTH;  return 1;
    default:         return 0;
    }
}

static const char *const k_row_labels[CTL_LAST] = {
    "",
    "AI AF Enhancement",
    "Scene Preset",
    "AF Style",
    "Anti-Decoy Lock",
    "Occlusion Coast",
    "Part Stability",
    "AF Depth Shrink",
    "Sync AI AF to AF Box",
    "Status",
    "Firmware bridge"
};

static FxResult ui_put_row(uint32_t id)
{
    static const char *const preset_names[Z8_AF_PRESET_COUNT] = {
        "Wildlife", "Portrait & Event", "Sports & Action", "Motorsport & Air", "Custom CFG"
    };
    static const char *const style_names[4] = {
        "Standard", "Panasonic style", "Sony style", "Hybrid"
    };
    FxUiControl c;
    char text[FX_UI_TEXT];
    uint32_t action = 0u;
    uint32_t i;

    if (!g_api) {
        return FX_STATE;
    }
    bytes_zero(&c, sizeof(c));
    c.abi = FX_UI_CONTROL_ABI;
    c.bytes = (uint32_t)sizeof(c);
    c.id = id;
    c.parent = CTL_ROOT;
    c.kind = FX_UI_ACTION;
    c.flags = FX_UI_VISIBLE;
    build_row_text(id, text, (uint32_t)sizeof(text));
    if (id == CTL_PRESET) {
        c.kind = FX_UI_CHOICE;
        c.flags = FX_UI_VISIBLE | FX_UI_ENABLED;
        c.value = (uint32_t)g_cfg.preset % Z8_AF_PRESET_COUNT;
        c.option_count = Z8_AF_PRESET_COUNT;
        for (i = 0u; i < Z8_AF_PRESET_COUNT; ++i) {
            text_set(c.options[i], (uint32_t)sizeof(c.options[i]), preset_names[i]);
        }
        text_set(text, (uint32_t)sizeof(text), preset_names[c.value]);
    } else if (id == CTL_STYLE) {
        c.kind = FX_UI_CHOICE;
        c.flags = FX_UI_VISIBLE | FX_UI_ENABLED;
        c.value = aiaf_style_get(&g_cfg) & 3u;
        c.option_count = 4u;
        for (i = 0u; i < 4u; ++i) {
            text_set(c.options[i], (uint32_t)sizeof(c.options[i]), style_names[i]);
        }
        text_set(text, (uint32_t)sizeof(text), style_names[c.value]);
    } else if (id == CTL_STATUS || id == CTL_BRIDGE || id == CTL_L4) {
        c.flags = FX_UI_VISIBLE | FX_UI_ENABLED;
    } else if (control_to_action(id, &action)) {
        if (!aiaf_row_locked_by_preset(&g_cfg, action)) {
            c.flags |= FX_UI_ENABLED;
        }
    }
    text_set(c.label, (uint32_t)sizeof(c.label), k_row_labels[id - 1u]);
    text_set(c.text, (uint32_t)sizeof(c.text), text);
    return fx_native_ui_put(g_api, &c);
}

static void refresh_status_rows(void)
{
    if (!g_api) {
        return;
    }
    if (ui_put_row(CTL_STATUS) != FX_OK || ui_put_row(CTL_BRIDGE) != FX_OK ||
        ui_put_row(CTL_L4) != FX_OK) {
        atomic_store_explicit(&g_ui_dirty, 1u, memory_order_release);
    }
}

static void put_all_controls(void)
{
    char text[FX_UI_TEXT];
    uint32_t id;
    FxResult r;

    if (!g_api) {
        return;
    }
    build_root_text(text, (uint32_t)sizeof(text));
    r = ui_put(CTL_ROOT, 0u, FX_UI_PAGE, FX_UI_ROOT | FX_UI_VISIBLE | FX_UI_ENABLED,
               "AI AF Strategy v1", text);
    if (r != FX_OK) {
        atomic_store_explicit(&g_ui_dirty, 1u, memory_order_release);
        return;
    }
    for (id = CTL_MASTER; id <= CTL_LAST; ++id) {
        r = ui_put_row(id);
        if (r != FX_OK) {
            atomic_store_explicit(&g_ui_dirty, 1u, memory_order_release);
            return;
        }
    }
    atomic_store_explicit(&g_ui_dirty, 0u, memory_order_release);
}

static void handle_ui_event(const FxUiEvent *e)
{
    int activate;
    int change;
    uint32_t action = 0u;
    int changed = 0;

    if (!e) {
        return;
    }
    activate = (e->event == FX_INPUT_ACTIVATE) ? 1 : 0;
    change = (e->event == FX_INPUT_CHANGE) ? 1 : 0;
    if (!activate && !change) {
        return;
    }
    if (e->control == CTL_STATUS || e->control == CTL_BRIDGE) {
        refresh_status_rows();
        return;
    }
    if (e->control == CTL_L4) {
        int current = zf_bridge_l4_requested() ? 1 : 0;
        int on = current;
        if (activate) {
            on = on ? 0 : 1;
        } else if (change) {
            if (e->value > 1u) {
                return;
            }
            on = (int)e->value;
        } else {
            return;
        }
        if (on != current) {
            (void)commit_l4_toggle(on);
        }
        atomic_store_explicit(&g_ui_dirty, 1u, memory_order_release);
        return;
    }
    if (!control_to_action(e->control, &action)) {
        return;
    }
    if (action == AIAF_ACT_PRESET || action == AIAF_ACT_STYLE) {
        if (!change) {
            return;
        }
        if (action == AIAF_ACT_PRESET) {
            if (e->value >= Z8_AF_PRESET_COUNT) {
                return;
            }
            aiaf_set_preset(&g_cfg, e->value);
        } else {
            if (e->value >= 4u) {
                return;
            }
            aiaf_set_style(&g_cfg, e->value);
        }
        changed = 1;
    } else {
        if (aiaf_row_locked_by_preset(&g_cfg, action)) {
            return;
        }
        if (activate) {
            aiaf_apply_action(&g_cfg, action);
            changed = 1;
        } else if (change && e->value <= 1u) {
            if ((uint32_t)aiaf_feature_on(&g_cfg, action) != (e->value ? 1u : 0u)) {
                aiaf_apply_action(&g_cfg, action);
                changed = 1;
            }
        }
    }
    if (changed) {
        commit_cfg();
    }
    atomic_store_explicit(&g_ui_dirty, 1u, memory_order_release);
}

static void poll_ui_events(void)
{
    uint32_t n;
    if (!g_api) {
        return;
    }
    for (n = 0u; n < 16u; ++n) {
        const uint64_t args[4] = {FX_UI_POLL, 0u, 0u, 0u};
        FxServiceReply rep;
        FxResult r;
        FxUiEvent e;
        bytes_zero(&rep, sizeof(rep));
        r = fx_native_request(g_api, FX_S_UI, args, NULL, 0u, &rep);
        if (r == FX_EMPTY || r == FX_BUSY || r != FX_OK) {
            break;
        }
        if (rep.bytes < sizeof(FxUiEvent)) {
            break;
        }
        bytes_zero(&e, sizeof(e));
        memcpy(&e, rep.data, sizeof(e));
        handle_ui_event(&e);
    }
}

/* ------------------------------------------------------------------ */
/* Resident task loop                                                  */
/* ------------------------------------------------------------------ */
static void ui_task_main(void *arg)
{
    uint32_t tick = 0u;
    uint32_t cfg_attempts = 0u;
    uint32_t status_tick = 0u;
    int cfg_done = 0;
    (void)arg;

    (void)g_task_delay(300u);
    for (;;) {
        if (!atomic_load_explicit(&g_stopping, memory_order_acquire)) {
            ++tick;
            if (tick >= 50u &&
                atomic_load_explicit(&g_bridge_attempts, memory_order_relaxed) < 600u &&
                (!zf_bridge_installed() || !zf_bridge_b1_installed())) {
                int changed_hook = 0;
                if (!zf_bridge_installed()) {
                    if (zf_bridge_install() == ZF_BRIDGE_OK) {
                        changed_hook = 1;
                    }
                }
                if (zf_bridge_installed() && !zf_bridge_b1_installed()) {
                    if (zf_bridge_b1_install() == ZF_BRIDGE_OK) {
                        changed_hook = 1;
                    }
                }
                atomic_fetch_add_explicit(&g_bridge_attempts, 1u, memory_order_relaxed);
                zf_bridge_apply_cfg(&g_cfg);
                if (changed_hook) {
                    atomic_store_explicit(&g_ui_dirty, 1u, memory_order_release);
                }
            }
            if (tick >= 50u && zf_bridge_l4_requested() &&
                !zf_bridge_l4_installed() && !zf_bridge_l4_attempted() &&
                zf_bridge_installed() && zf_bridge_b1_installed()) {
                (void)zf_bridge_l4_install();
                atomic_store_explicit(&g_ui_dirty, 1u, memory_order_release);
            }
            if (tick >= 50u && !cfg_done) {
                if (atomic_load_explicit(&g_user_changed, memory_order_acquire)) {
                    cfg_done = 1;
                    zf_bridge_apply_cfg(&g_cfg);
                } else {
                    int have_cfg = 0;
                    if (load_cfg_from_card(&have_cfg) == 0) {
                        cfg_done = 1;
                        zf_bridge_apply_cfg(&g_cfg);
                        zf_bridge_set_l4_writeback(have_cfg ? load_l4_cfg_from_card() : 0);
                    } else {
                        ++cfg_attempts;
                        if (cfg_attempts >= 8u) {
                            aiaf_cfg_default(&g_cfg);
                            cfg_done = 1;
                            zf_bridge_apply_cfg(&g_cfg);
                            zf_bridge_set_l4_writeback(0);
                            atomic_store_explicit(&g_ui_dirty, 1u, memory_order_release);
                        }
                    }
                }
            }
            if (atomic_load_explicit(&g_ui_dirty, memory_order_acquire)) {
                put_all_controls();
            }
            poll_ui_events();
            if (++status_tick >= 10u) {
                status_tick = 0u;
                if (!atomic_load_explicit(&g_ui_dirty, memory_order_acquire)) {
                    refresh_status_rows();
                }
            }
        }
        (void)g_task_delay(100u);
    }
}

static FxResult aiaf_notify(void *context, uint32_t event)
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
        exports->bytes < FX_NATIVE_EXPORTS_V1_BYTES ||
        !bytes_equal(api->target, k_target_sha256, sizeof(k_target_sha256))) {
        return FX_CAPABILITY;
    }
    g_api = api;

    if (!resolve_fn("rtos.task.create", &addr)) {
        return FX_CAPABILITY;
    }
    g_task_create = (task_create_fn)addr;
    if (!resolve_fn("rtos.task.resume", &addr)) {
        return FX_CAPABILITY;
    }
    g_task_resume = (task_resume_fn)addr;
    if (!resolve_fn("rtos.task.delay", &addr)) {
        return FX_CAPABILITY;
    }
    g_task_delay = (task_delay_fn)addr;

    /* Card helpers are optional: without them the UI still works with RAM defaults. */
    (void)resolve_fn("camera.card.open", &addr);
    g_card_open = (card_open_fn)addr;
    (void)resolve_fn("camera.card.read", &addr);
    g_card_read = (card_read_fn)addr;
    (void)resolve_fn("camera.card.write", &addr);
    g_card_write = (card_write_fn)addr;
    (void)resolve_fn("camera.card.close", &addr);
    g_card_close = (card_close_fn)addr;

    aiaf_core_link_anchor();
    zf_bridge_reset();
    aiaf_cfg_default(&g_cfg);
    atomic_store_explicit(&g_cfg_slot, 0u, memory_order_relaxed);
    atomic_store_explicit(&g_cfg_slot_valid, 0u, memory_order_relaxed);

    bytes_zero(&g_task, sizeof(g_task));
    g_task.context = 0u;
    g_task.entry = (uintptr_t)(void (*)(void *))ui_task_main;
    g_task.priority = 28u;
    g_task.stack_bytes = (uint64_t)sizeof(g_task_stack);
    g_task.stack = (uintptr_t)g_task_stack;
    g_task.processor = 1u;
    g_task.affinity = UINT32_MAX;
    tid = g_task_create(&g_task);
    if (tid < 1) {
        return FX_IO;
    }
    started = g_task_resume(tid);
    if (started != 0) {
        return FX_IO;
    }
    g_task_id = tid;

    exports->abi = FX_RESIDENT_ABI;
    exports->bytes = (uint32_t)sizeof(*exports);
    exports->purpose = FX_MODULE_APP;
    exports->flags = 0u;
    exports->context = NULL;
    exports->notify = aiaf_notify;
    return 0;
}
