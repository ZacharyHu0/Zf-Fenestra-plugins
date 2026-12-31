/* SPDX-License-Identifier: GPL-3.0-only
 * zf-filmsim-hdf (FilmSim HDF) — Fenestra v1.0 native resident plugin for Nikon Zf C3.01.
 *
 * Ported feature core from z8-extended modules/filmsim-hdf (Z8):
 *   - 3-style Optical HDF (Standard / Black Mist / White Mist; Weak/Medium/Strong)
 *   - Nikon Zf 18-level Film Grain (Intensity 1..6, Size Small/Medium/Large,
 *     Zf Exact / Sharp blur), clean-room procedural maps by default with an
 *     optional A:\FENESTRA\ZF_GRAIN.BIN override.
 *
 * Fenestra v1.0 side:
 *   - native EL1 v4 module (entry_abi == 2), built for zf-c301;
 *   - installs atomic pointer hooks on the Zf C3.01 still-image action slots
 *     (verified slot table from the Zf spectral-film plugin, same firmware);
 *   - edits the main still JPEG YCbCr 4:2:2 planes in place before the stock
 *     encoder runs, then cleans D-cache;
 *   - settings persisted to A:\FENESTRA\FILMHDF.CFG (slot 0 card);
 *   - own small settings page under Fenestra WonderLantern module pages.
 *
 * The main still image gets HDF + Grain; the three embedded preview planes
 * (S+0x20/+0x48/+0x70) are area-average downscales of that processed main
 * (v12: prepared at the main gate, with preview-gate snapshot/catch-up).
 * Video/RAW sensor paths stay untouched. Default Enable is Off.
 */
#include "fenestra.h"
#include "fenestra_native_sdk.h"
#include "fenestra_platform.h"
#include "fenestra_sdk.h"
#include "fenestra_translation.h"

#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>

#include "filmhdf_core.h"
#include "filmhdf_neon.h"
#include "zf_hook_slots.h"

/* ------------------------------------------------------------------ */
/* Verified Zf C3.01 target identity + stock helper addresses          */
/* ------------------------------------------------------------------ */
static const uint8_t k_target_sha256[32] = {
    0x68, 0x91, 0xed, 0xd2, 0x2d, 0x9a, 0x40, 0x04,
    0x2e, 0x47, 0x18, 0x48, 0x0d, 0x29, 0x08, 0x26,
    0x82, 0xbb, 0xd1, 0x2a, 0xea, 0x17, 0x2c, 0x51,
    0xf4, 0xf1, 0x64, 0xb9, 0x7f, 0x74, 0xfe, 0x08
};

/* Stock Zf C3.01 functions used on the still path. These addresses are
 * independently verified in plugin/zf-spectral-filmsim (docs/12, native_payload.c):
 *   0x41146ec4 = DMA address -> CPU alias converter
 *   0x40d30e58 = D-cache clean by address range (for the stock JPEG/DMA encoder)
 */
#define ZF_CPU_ALIAS_FN UINT64_C(0x41146ec4)
#define ZF_DCACHE_CLEAN_FN UINT64_C(0x40d30e58)

/* ------------------------------------------------------------------ */
/* RTOS / card call prototypes (from Fenestra target zf-c301 profile)  */
/* ------------------------------------------------------------------ */
typedef void *(*alloc_fn)(uint32_t bytes, uint32_t mode);
typedef void (*free_fn)(void *ptr);
typedef int32_t (*task_create_fn)(const void *task);
typedef int32_t (*task_resume_fn)(int32_t id);
typedef int32_t (*task_delay_fn)(uint32_t ms);
typedef int32_t (*card_open_fn)(const char *path, uint32_t flags, uint32_t attrs);
typedef uint32_t (*card_read_fn)(int32_t fd, void *buf, uint32_t bytes, uint32_t *done);
typedef uint32_t (*card_write_fn)(int32_t fd, const void *buf, uint32_t bytes, uint32_t *done, void *ctx);
typedef int32_t (*card_close_fn)(int32_t fd);
typedef uint64_t (*translate_fn)(uint64_t address, uint64_t access, uint64_t a2, uint64_t a3,
                                 uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7);
typedef uint64_t (*alias_fn)(uint64_t dma);
typedef void (*cache_clean_fn)(uintptr_t address, uint32_t bytes);

typedef struct {
    uint32_t attributes, reserved;
    uintptr_t context, entry;
    uint32_t priority, reserved2;
    uint64_t stack_bytes;
    uintptr_t stack;
    uint32_t processor, affinity;
} zf_task_create_record;
_Static_assert(sizeof(zf_task_create_record) == 56u, "EXPEED 7 task record size");

typedef struct {
    uint32_t f0, f1;
    uint16_t pitch[2], bw, bh, w, h, x, y;
    uint64_t dma[2];
} zf_image_desc;
_Static_assert(sizeof(zf_image_desc) == 40u, "Zf image descriptor ABI");
_Static_assert(offsetof(zf_image_desc, bw) == 12u &&
               offsetof(zf_image_desc, w) == 16u &&
               offsetof(zf_image_desc, x) == 20u &&
               offsetof(zf_image_desc, dma) == 24u,
               "Zf image descriptor offsets");

/* ------------------------------------------------------------------ */
/* Static module state                                                 */
/* ------------------------------------------------------------------ */
static const FxNativeBootstrap *g_api;

static alloc_fn g_alloc;
static free_fn g_free;
static task_create_fn g_task_create;
static task_resume_fn g_task_resume;
static task_delay_fn g_task_delay;
static card_open_fn g_card_open;
static card_read_fn g_card_read;
static card_write_fn g_card_write;
static card_close_fn g_card_close;
static translate_fn g_translate;
static alias_fn g_cpu_alias;
static cache_clean_fn g_cache_clean;

static _Atomic uint32_t g_enabled = 0u;
static _Atomic uint32_t g_hdf_level = 0u;
static _Atomic uint32_t g_hdf_style = 0u;
static _Atomic uint32_t g_grain_intensity = 0u;
static _Atomic uint32_t g_grain_size = 2u;
static _Atomic uint32_t g_grain_blur = 1u;
static _Atomic uint32_t g_user_changed = 0u;
static _Atomic uint32_t g_cfg_seq = 0u;
static _Atomic uint32_t g_stopping = 0u;
static _Atomic uint32_t g_ui_dirty = 1u;
static _Atomic uint32_t g_busy = 0u;

static _Atomic uint32_t g_stat_entered = 0u;
static _Atomic uint32_t g_stat_main = 0u;
static _Atomic uint32_t g_stat_applied = 0u;
static _Atomic int32_t g_stat_reason = 0;
static _Atomic uint32_t g_stat_pv_applied = 0u;
static _Atomic int32_t g_stat_pv_reason = 0;
static _Atomic uint32_t g_pv_pending = 1u;
static _Atomic uint32_t g_pv_guard_ready = 0u;
static _Atomic uint64_t g_pv_guard_s;
static _Atomic uint64_t g_pv_guard_dma[6];
static _Atomic uint64_t g_pv_guard_fp[3];
static _Atomic uint32_t g_pv_guard_sig;

typedef struct {
    zf_image_desc im;
    uint64_t spans[2];
    uint64_t fp;
} main_done_info;
static main_done_info g_main_done;
static _Atomic uint32_t g_main_done_valid = 0u;
/* v12: 1 while the main gate has written preview bytes for the current shot
 * and the preview gate has not re-validated them yet. */
static _Atomic uint32_t g_pv_prepped = 0u;
/* v12: descriptor + pre-processing fingerprint of the last main-gate attempt;
 * used to refuse preview-gate catch-up if that attempt failed after writing. */
static _Atomic uint32_t g_main_attempt_valid = 0u;
static zf_image_desc g_main_attempt_im;
static uint64_t g_main_attempt_pre_fp = 0u;
static _Atomic uint32_t g_stat_hooks = 0u;
static _Atomic uint32_t g_stat_hooks_main = 0u;
static _Atomic uint32_t g_stat_hooks_main_total = 0u;
static _Atomic uint32_t g_stat_slots_match = 0u;
static _Atomic uint32_t g_stat_slots_rd = 0u;
static _Atomic uint32_t g_stat_slots_wr = 0u;
static _Atomic uint64_t g_shot_seq = 0u;

static _Atomic uint32_t g_maps_ready = 0u;
static _Atomic uint32_t g_maps_from_card = 0u;
static z8_zf_grain_maps g_grain_maps;
static _Alignas(16) uint8_t g_grain_raw[Z8_ZF_GRAIN_FILE_BYTES];
static _Alignas(16) uint8_t g_grain_tmp[Z8_ZF_GRAIN_FILE_BYTES];

/* Workspace owned only while g_busy is held. */
static uintptr_t g_ws_base;
static uintptr_t g_ws_ptr;
static uint32_t g_ws_bytes;

/* UI task stack and record (must stay valid for module lifetime). */
static _Alignas(16) uint8_t g_ui_stack[32768];
static zf_task_create_record g_ui_task;
static int32_t g_ui_task_id;

/* EL1 FP/SIMD access check for the optional NEON kernels. FPEN field is
 * CPACR_EL1[21:20]: 01 permits EL1 only, 11 permits EL0+EL1. */
static int cpacr_neon_ok(void)
{
#if defined(__aarch64__)
    uint64_t v = 0u;
    unsigned fpen;
    __asm__ volatile("mrs %0, cpacr_el1" : "=r"(v));
    fpen = (unsigned)((v >> 20u) & 3u);
    return (fpen == 1u || fpen == 3u) ? 1 : 0;
#else
    return 0;
#endif
}

static const char k_cfg_path[] = "A:\\FENESTRA\\FILMHDF.CFG";
static const char k_grain_path[] = "A:\\FENESTRA\\ZF_GRAIN.BIN";

/* UI control ids: root 1, rows 2..9 (published ids echoed by FxUiEvent.control). */
enum {
    CTL_ROOT = 1u,
    CTL_ENABLE = 2u,
    CTL_HDF = 3u,
    CTL_HDF_STYLE = 4u,
    CTL_GRAIN = 5u,
    CTL_SIZE = 6u,
    CTL_BLUR = 7u,
    CTL_DIAG = 8u,
    CTL_HOOKS = 9u,
    CTL_SCAN = 10u,
    CTL_LAST = CTL_SCAN
};

enum {
    REASON_OK = 0,
    REASON_CTX_UNMAPPED = 1,
    REASON_DESC_REJECT = 2,
    REASON_PLANES_UNMAPPED = 3,
    REASON_WORKSPACE = 4,
    REASON_PIPELINE = 5,
    REASON_FRAME_UNMAPPED = 6,
    REASON_PREVIEW_SKIP = 7,
    REASON_BUSY = 8,
    REASON_MAPS_MISSING = 9,
    REASON_DORMANT = 10
};

/* v8 preview bundle result codes: descriptor-specific = base + index (1..3);
 * index 1 = S+0x20, 2 = S+0x48, 3 = S+0x70. */
enum {
    PV_REASON_OK = 0,
    PV_REASON_S_UNMAPPED = 11,
    PV_REASON_DESC_UNMAPPED = 20,
    PV_REASON_FIELDS = 30,
    PV_REASON_OFFSET = 40,
    PV_REASON_PLANES = 50,
    PV_REASON_PREP = 60,
    PV_REASON_OVERLAP = 61,
    PV_REASON_MAIN_OVERLAP = 62,
    PV_REASON_MAIN_SOURCE = 63,
    PV_REASON_MAIN_SNAP = 64,
    PV_REASON_MAIN_CHANGED = 65,
    PV_REASON_MAIN_APPLY = 66,
    PV_REASON_MAPS = 70,
    PV_REASON_BUSY = 80,
    PV_REASON_PIPELINE = 90,
    PV_REASON_DORMANT = 100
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

static void bytes_copy(void *dst, const void *src, size_t n)
{
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    size_t i;
    for (i = 0u; i < n; ++i) {
        d[i] = s[i];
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

static uint64_t read64_unaligned(uint64_t address)
{
    uint64_t value = 0u;
    const volatile uint8_t *p = (const volatile uint8_t *)(uintptr_t)address;
    uint8_t *d = (uint8_t *)&value;
    uint32_t i;
    for (i = 0u; i < 8u; ++i) {
        d[i] = p[i];
    }
    return value;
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

static void text_i32(char *dst, uint32_t cap, int32_t value)
{
    if (value < 0) {
        text_append(dst, cap, "-");
        text_u32(dst, cap, (uint32_t)(-(value + 1)) + 1u);
    } else {
        text_u32(dst, cap, (uint32_t)value);
    }
}

/* ------------------------------------------------------------------ */
/* Binding resolution + settings                                       */
/* ------------------------------------------------------------------ */
static int resolve_fn(const char *name, uintptr_t *out)
{
    FxBindingInfo info;
    FxResult r;
    if (!g_api || !name || !out) {
        return 0;
    }
    *out = 0u;
    bytes_zero(&info, sizeof(info));
    r = g_api->resolve(g_api->context, name, 1u, &info);
    if (r != FX_OK || info.kind != FX_BIND_FUNCTION || info.address == 0u) {
        return 0;
    }
    *out = (uintptr_t)info.address;
    return 1;
}

static void load_settings(FilmHdfSettings *s)
{
    bytes_zero(s, sizeof(*s));
    s->enabled = (uint8_t)atomic_load_explicit(&g_enabled, memory_order_acquire);
    s->hdf_level = (uint8_t)atomic_load_explicit(&g_hdf_level, memory_order_acquire);
    s->hdf_style = (uint8_t)atomic_load_explicit(&g_hdf_style, memory_order_acquire);
    s->grain_intensity = (uint8_t)atomic_load_explicit(&g_grain_intensity, memory_order_acquire);
    s->grain_size = (uint8_t)atomic_load_explicit(&g_grain_size, memory_order_acquire);
    s->grain_blur = (uint8_t)atomic_load_explicit(&g_grain_blur, memory_order_acquire);
}

static void store_settings(const FilmHdfSettings *s)
{
    atomic_store_explicit(&g_enabled, s->enabled, memory_order_release);
    atomic_store_explicit(&g_hdf_level, s->hdf_level, memory_order_release);
    atomic_store_explicit(&g_hdf_style, s->hdf_style, memory_order_release);
    atomic_store_explicit(&g_grain_intensity, s->grain_intensity, memory_order_release);
    atomic_store_explicit(&g_grain_size, s->grain_size, memory_order_release);
    atomic_store_explicit(&g_grain_blur, s->grain_blur, memory_order_release);
}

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

static void save_settings_file(const FilmHdfSettings *s)
{
    FilmHdfFile f;
    uint32_t seq = atomic_fetch_add_explicit(&g_cfg_seq, 1u, memory_order_relaxed) + 1u;
    filmhdf_file_finalize(&f, s, seq);
    (void)card_write_exact(k_cfg_path, &f, (uint32_t)sizeof(f));
}

/* ------------------------------------------------------------------ */
/* UI controls                                                         */
/* ------------------------------------------------------------------ */
static void build_root_text(char *out, uint32_t cap, const FilmHdfSettings *s)
{
    static const char *const hdf_names[4] = {"Off", "Weak", "Medium", "Strong"};
    static const char *const style_names[3] = {"Standard", "Black Mist", "White Mist"};
    if (!s->enabled) {
        text_set(out, cap, "Disabled (stock untouched)");
        return;
    }
    text_set(out, cap, "HDF ");
    text_append(out, cap, hdf_names[s->hdf_level & 3u]);
    text_append(out, cap, "/");
    text_append(out, cap, style_names[s->hdf_style % 3u]);
    text_append(out, cap, "  Grain ");
    if (s->grain_intensity == 0u) {
        text_append(out, cap, "Off");
    } else {
        text_u32(out, cap, s->grain_intensity);
        text_append(out, cap, "/6");
    }
}

static void emit_short(char *out, uint32_t cap, const char *scratch)
{
    if (text_len(scratch) > 30u) {
        text_set(out, cap, "ovf");
    } else {
        text_set(out, cap, scratch);
    }
}

static void build_row_text(uint32_t id, char *out, uint32_t cap, const FilmHdfSettings *s)
{
    static const char *const hdf_names[4] = {"Off", "Weak", "Medium", "Strong"};
    static const char *const style_names[3] = {"Standard", "Black Mist", "White Mist"};
    static const char *const size_names[3] = {"Small", "Medium", "Large"};
    switch (id) {
    case CTL_ENABLE:
        text_set(out, cap, s->enabled ? "On" : "Off");
        break;
    case CTL_HDF:
        text_set(out, cap, hdf_names[s->hdf_level & 3u]);
        break;
    case CTL_HDF_STYLE:
        text_set(out, cap, style_names[s->hdf_style % 3u]);
        break;
    case CTL_GRAIN:
        if (s->grain_intensity == 0u) {
            text_set(out, cap, "Off");
        } else {
            text_set(out, cap, "Level ");
            text_u32(out, cap, s->grain_intensity);
            text_append(out, cap, " / 6");
        }
        break;
    case CTL_SIZE:
        text_set(out, cap, size_names[(s->grain_size - 1u) % 3u]);
        break;
    case CTL_BLUR:
        text_set(out, cap, s->grain_blur ? "Sharp" : "Zf Exact");
        break;
    case CTL_DIAG: {
        char scratch[FX_UI_TEXT];
        scratch[0] = '\0';
        text_set(scratch, (uint32_t)sizeof(scratch), "In");
        text_u32(scratch, (uint32_t)sizeof(scratch), atomic_load_explicit(&g_stat_entered, memory_order_relaxed));
        text_append(scratch, (uint32_t)sizeof(scratch), " M");
        text_u32(scratch, (uint32_t)sizeof(scratch), atomic_load_explicit(&g_stat_main, memory_order_relaxed));
        text_append(scratch, (uint32_t)sizeof(scratch), " App");
        text_u32(scratch, (uint32_t)sizeof(scratch), atomic_load_explicit(&g_stat_applied, memory_order_relaxed));
        text_append(scratch, (uint32_t)sizeof(scratch), " PV");
        text_u32(scratch, (uint32_t)sizeof(scratch), atomic_load_explicit(&g_stat_pv_applied, memory_order_relaxed));
        text_append(scratch, (uint32_t)sizeof(scratch), " E");
        text_i32(scratch, (uint32_t)sizeof(scratch), atomic_load_explicit(&g_stat_pv_reason, memory_order_relaxed));
        text_append(scratch, (uint32_t)sizeof(scratch), cpacr_neon_ok() ? " NEON" : " Scalar");
        emit_short(out, cap, scratch);
        break;
    }
    case CTL_HOOKS: {
        char scratch[FX_UI_TEXT];
        scratch[0] = '\0';
        text_set(scratch, (uint32_t)sizeof(scratch), "main ");
        text_u32(scratch, (uint32_t)sizeof(scratch), atomic_load_explicit(&g_stat_hooks_main, memory_order_relaxed));
        text_append(scratch, (uint32_t)sizeof(scratch), "/");
        text_u32(scratch, (uint32_t)sizeof(scratch), atomic_load_explicit(&g_stat_hooks_main_total, memory_order_relaxed));
        text_append(scratch, (uint32_t)sizeof(scratch), " act ");
        text_u32(scratch, (uint32_t)sizeof(scratch), atomic_load_explicit(&g_stat_hooks, memory_order_relaxed));
        text_append(scratch, (uint32_t)sizeof(scratch), "/58 map ");
        text_append(scratch, (uint32_t)sizeof(scratch), atomic_load_explicit(&g_maps_from_card, memory_order_relaxed) ? "C" : "D");
        emit_short(out, cap, scratch);
        break;
    }
    case CTL_SCAN: {
        char scratch[FX_UI_TEXT];
        scratch[0] = '\0';
        text_set(scratch, (uint32_t)sizeof(scratch), "rd ");
        text_u32(scratch, (uint32_t)sizeof(scratch), atomic_load_explicit(&g_stat_slots_rd, memory_order_relaxed));
        text_append(scratch, (uint32_t)sizeof(scratch), "/58 wr ");
        text_u32(scratch, (uint32_t)sizeof(scratch), atomic_load_explicit(&g_stat_slots_wr, memory_order_relaxed));
        text_append(scratch, (uint32_t)sizeof(scratch), "/58 mt ");
        text_u32(scratch, (uint32_t)sizeof(scratch), atomic_load_explicit(&g_stat_slots_match, memory_order_relaxed));
        text_append(scratch, (uint32_t)sizeof(scratch), "/58");
        emit_short(out, cap, scratch);
        break;
    }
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

static void put_all_controls(void)
{
    static const char *const labels[CTL_LAST] = {
        "", "Enable", "Optical HDF", "HDF Style", "Film Grain",
        "Grain Size", "Grain Blur", "Diagnostics", "Hooks / Maps", "Slot scan"
    };
    FilmHdfSettings s;
    char text[FX_UI_TEXT];
    uint32_t id;
    FxResult r;

    if (!g_api) {
        return;
    }
    load_settings(&s);
    build_root_text(text, (uint32_t)sizeof(text), &s);
    r = ui_put(CTL_ROOT, 0u, FX_UI_PAGE,
               FX_UI_ROOT | FX_UI_VISIBLE | FX_UI_ENABLED,
               "zf-filmsim-hdf", text);
    if (r != FX_OK) {
        atomic_store_explicit(&g_ui_dirty, 1u, memory_order_release);
        return;
    }
    for (id = CTL_ENABLE; id <= CTL_LAST; ++id) {
        build_row_text(id, text, (uint32_t)sizeof(text), &s);
        r = ui_put(id, CTL_ROOT, FX_UI_ACTION,
                   FX_UI_VISIBLE | FX_UI_ENABLED,
                   labels[id - 1u], text);
        if (r != FX_OK) {
            atomic_store_explicit(&g_ui_dirty, 1u, memory_order_release);
            return;
        }
    }
    atomic_store_explicit(&g_ui_dirty, 0u, memory_order_release);
}

/* ------------------------------------------------------------------ */
/* Still-image processing + hook gate                                  */
/* ------------------------------------------------------------------ */
static int expected_is_main(uintptr_t orig)
{
    uint64_t v = (uint64_t)orig;
    return v == UINT64_C(0x40e734c4) ||
           v == UINT64_C(0x40e73990) ||
           v == UINT64_C(0x40e739b4) ||
           v == UINT64_C(0x40e739c4) ||
           v == UINT64_C(0x40e77904);
}

static void record_reason(int32_t reason)
{
    atomic_store_explicit(&g_stat_reason, reason, memory_order_relaxed);
}

static int par_mapped(uint64_t par)
{
    return (par & 1u) == 0u;
}

static uint64_t par_physical(uint64_t par)
{
    /* Same 36-bit PA mask used by Fenestra's own PAR probes and by the
     * hardware-tested Zf aspect/desqueeze hook payloads. */
    return par & UINT64_C(0x0000fffffffff000);
}

/* Probe every 4 KiB page of [p, p+n) through Fenestra's core.translation
 * (raw PAR_EL1). This never does a data access itself. */
static int ram_mapped(uint64_t p, uint64_t n, uint32_t write)
{
    uint64_t end;
    uint64_t a;
    if (!g_translate || n == 0u || n > UINT64_C(0x40000000)) {
        return 0;
    }
    if (!((p >= UINT64_C(0x800000000) && p <= UINT64_C(0xa40000000) - n) ||
          (p >= UINT64_C(0xc00000000) && p <= UINT64_C(0xe40000000) - n))) {
        return 0;
    }
    end = (p + n - 1u) & ~UINT64_C(4095);
    for (a = p & ~UINT64_C(4095);; a += 4096u) {
        uint64_t par = g_translate(a, write ? 1u : 0u, 0u, 0u, 0u, 0u, 0u, 0u);
        uint64_t physical = par_physical(par);
        if (!par_mapped(par) ||
            physical < UINT64_C(0x800000000) ||
            physical >= UINT64_C(0xa40000000)) {
            return 0;
        }
        if (a == end) {
            break;
        }
    }
    return 1;
}

static void mark_workspace_dirty(uint8_t *p, uint64_t bytes)
{
    if (!p || !g_cache_clean) {
        return;
    }
    while (bytes > 0u) {
        uint32_t chunk = (bytes > UINT64_C(0x100000)) ? UINT32_C(0x100000) : (uint32_t)bytes;
        g_cache_clean((uintptr_t)p, chunk);
        p += chunk;
        bytes -= chunk;
    }
#if defined(__aarch64__)
    __asm__ volatile("dsb sy" ::: "memory");
#endif
}

static int ensure_workspace(uint32_t need)
{
    void *raw;
    uintptr_t aligned;
    uint32_t alloc_bytes;
    if (g_ws_ptr != 0u && g_ws_bytes >= need) {
        return 1;
    }
    if (!g_alloc || need == 0u) {
        return 0;
    }
    alloc_bytes = need + 64u;
    raw = g_alloc(alloc_bytes, 0u);
    if (!raw) {
        return 0;
    }
    aligned = ((uintptr_t)raw + 15u) & ~(uintptr_t)15u;
    if (g_ws_base != 0u && g_free) {
        g_free((void *)g_ws_base);
    }
    g_ws_base = (uintptr_t)raw;
    g_ws_ptr = aligned;
    g_ws_bytes = need;
    return 1;
}

static uint64_t main_fp_plane(uint64_t h, const uint8_t *base, uint32_t w, uint32_t hh, uint32_t stride)
{
    uint32_t gy, gx;
    for (gy = 0u; gy < 8u; ++gy) {
        uint32_t y = (uint32_t)(((uint64_t)(2u * gy + 1u) * (uint64_t)hh) >> 4);
        for (gx = 0u; gx < 8u; ++gx) {
            uint32_t x = (uint32_t)(((uint64_t)(2u * gx + 1u) * (uint64_t)w) >> 4);
            h ^= (uint64_t)base[(uint64_t)y * (uint64_t)stride + (uint64_t)x];
            h *= UINT64_C(0x100000001b3);
        }
    }
    return h;
}

static uint64_t main_fp_compute(const uint8_t *yp, const uint8_t *cp, const zf_image_desc *im)
{
    uint64_t h = UINT64_C(0xcbf29ce484222325);
    h = main_fp_plane(h, yp, im->w, im->h, im->pitch[0]);
    h = main_fp_plane(h, cp, im->w, im->h, im->pitch[1]);
    return h;
}

static void process_image(uint64_t descriptor)
{
    zf_image_desc im;
    uint64_t spans[2];
    uint64_t cpu[2];
    uint8_t *yp;
    uint8_t *cp;
    FilmHdfSettings s;
    Z8FilmSimConfig cfg;
    uint32_t cfg_seq;
    uint32_t stages = 0u;
    uint32_t p;
    uint32_t expected = 0u;
    uint32_t req;
    int rc;

    if (!ram_mapped(descriptor, (uint64_t)sizeof(im), 0u)) {
        record_reason(REASON_DESC_REJECT);
        return;
    }
    bytes_copy(&im, (const void *)(uintptr_t)descriptor, sizeof(im));
    if (im.f0 != 1u || im.f1 != 0u || im.x != 0u || im.y != 0u ||
        im.w == 0u || im.h == 0u || im.w > im.bw || im.h > im.bh ||
        im.bw > 8192u || im.bh > 8192u ||
        im.pitch[0] < im.bw || im.pitch[1] < im.bw ||
        (im.pitch[0] & 63u) != 0u || (im.pitch[1] & 63u) != 0u ||
        (im.w & 1u) != 0u) {
        record_reason(REASON_DESC_REJECT);
        return;
    }
    /* Only full-size still frames; skip boot/UI previews and thumbnails. */
    if (im.w < 2048u || im.h < 1024u) {
        record_reason(REASON_PREVIEW_SKIP);
        return;
    }
    if ((im.w & 3u) != 0u) {
        record_reason(REASON_DESC_REJECT);
        return;
    }
    for (p = 0u; p < 2u; ++p) {
        spans[p] = (uint64_t)(im.bh - 1u) * (uint64_t)im.pitch[p] + (uint64_t)im.bw;
        if ((im.dma[p] & 15u) != 0u || !ram_mapped(im.dma[p], spans[p], 0u)) {
            record_reason(REASON_PLANES_UNMAPPED);
            return;
        }
        cpu[p] = g_cpu_alias ? g_cpu_alias(im.dma[p]) : 0u;
        if (!cpu[p] || !ram_mapped(cpu[p], spans[p], 1u)) {
            record_reason(REASON_PLANES_UNMAPPED);
            return;
        }
    }
    if (im.dma[0] < im.dma[1] + spans[1] && im.dma[1] < im.dma[0] + spans[0]) {
        record_reason(REASON_PLANES_UNMAPPED);
        return;
    }
    yp = (uint8_t *)(uintptr_t)cpu[0];
    cp = (uint8_t *)(uintptr_t)cpu[1];

    if (!atomic_compare_exchange_strong_explicit(&g_busy, &expected, 1u,
                                                 memory_order_acq_rel, memory_order_acquire)) {
        record_reason(REASON_BUSY);
        return;
    }

    load_settings(&s);
    cfg_seq = atomic_fetch_add_explicit(&g_cfg_seq, 1u, memory_order_relaxed);
    if (!filmhdf_build_z8_config(&s, cfg_seq, &cfg)) {
        record_reason(REASON_DORMANT);
        atomic_store_explicit(&g_busy, 0u, memory_order_release);
        return;
    }
    if (z8_filmsim_cfg_needs_grain(&cfg) &&
        !atomic_load_explicit(&g_maps_ready, memory_order_acquire)) {
        record_reason(REASON_MAPS_MISSING);
        atomic_store_explicit(&g_busy, 0u, memory_order_release);
        return;
    }
    req = filmhdf_workspace_bytes(&s);
    if (req == 0u || !ensure_workspace(req)) {
        record_reason(REASON_WORKSPACE);
        atomic_store_explicit(&g_busy, 0u, memory_order_release);
        return;
    }

    {
        uint64_t shot_id = atomic_fetch_add_explicit(&g_shot_seq, 1u, memory_order_relaxed) + 1u;
        if (cpacr_neon_ok()) {
            rc = filmhdf_apply_nv16_neon(yp, cp, im.w, im.h, im.pitch[0], im.pitch[1],
                                         (size_t)spans[0], (size_t)spans[1],
                                         &s, shot_id, &g_grain_maps,
                                         (void *)g_ws_ptr, (size_t)g_ws_bytes, &stages);
        } else {
            rc = filmhdf_apply_nv16(yp, cp, im.w, im.h, im.pitch[0], im.pitch[1],
                                    (size_t)spans[0], (size_t)spans[1],
                                    &s, shot_id, &g_grain_maps,
                                    (void *)g_ws_ptr, (size_t)g_ws_bytes, &stages);
        }
    }
    if (rc == Z8_FS_OK) {
        mark_workspace_dirty(yp, spans[0]);
        mark_workspace_dirty(cp, spans[1]);
        atomic_store_explicit(&g_stat_reason, REASON_OK, memory_order_relaxed);
        atomic_fetch_add_explicit(&g_stat_applied, 1u, memory_order_relaxed);
        g_main_done.im = im;
        g_main_done.spans[0] = spans[0];
        g_main_done.spans[1] = spans[1];
        g_main_done.fp = main_fp_compute(yp, cp, &im);
        atomic_store_explicit(&g_main_done_valid, 1u, memory_order_release);
    } else if (rc == Z8_FS_BYPASS) {
        record_reason(REASON_DORMANT);
    } else {
        /* A stage may have committed before a later failure; push writes anyway. */
        mark_workspace_dirty(yp, spans[0]);
        mark_workspace_dirty(cp, spans[1]);
        {
            int32_t code = (rc < 0) ? (100 - rc) : (50 + rc);
            record_reason(code);
        }
        (void)stages;
    }
    atomic_store_explicit(&g_busy, 0u, memory_order_release);
}

typedef struct {
    zf_image_desc im;
    uint8_t *yp;
    uint8_t *cp;
    uint64_t spans[2];
} preview_desc;

static void preview_fail(int32_t code)
{
    atomic_store_explicit(&g_stat_pv_applied, 0u, memory_order_relaxed);
    atomic_store_explicit(&g_stat_pv_reason, code, memory_order_relaxed);
    atomic_store_explicit(&g_ui_dirty, 1u, memory_order_release);
}

/* Preview-gate failure after the main gate already wrote the three preview
 * buffers for this shot: keep the recorded applied count (3) and report the
 * later preview-gate anomaly in E only. */
static void preview_fail_after_prep(int32_t code)
{
    atomic_store_explicit(&g_stat_pv_reason, code, memory_order_relaxed);
    atomic_store_explicit(&g_ui_dirty, 1u, memory_order_release);
}

static void pv_gate_fail(int32_t code, int prepped)
{
    if (prepped) {
        preview_fail_after_prep(code);
    } else {
        preview_fail(code);
    }
}

static int ranges_overlap(uint64_t a_start, uint64_t a_span,
                          uint64_t b_start, uint64_t b_span)
{
    /* Spans are validated mapped ranges <= 0x40000000; end sums cannot wrap. */
    uint64_t a_end = a_start + a_span;
    uint64_t b_end = b_start + b_span;
    return a_start < b_end && b_start < a_end;
}

static uint32_t pv_settings_sig(const FilmHdfSettings *s)
{
    return (uint32_t)s->enabled |
           ((uint32_t)s->hdf_level << 1) |
           ((uint32_t)s->hdf_style << 4) |
           ((uint32_t)s->grain_intensity << 7) |
           ((uint32_t)s->grain_size << 11) |
           ((uint32_t)s->grain_blur << 14);
}

/* Sparse 32-byte content fingerprint (4x4 grid per plane). Used only to
 * recognize a re-entered preview gate on the same already-processed buffer:
 * consecutive shots re-render new pixels into reused buffers (fingerprint
 * changes, so they still process), while a same-shot duplicate gate sees
 * our output bytes unchanged and is skipped. */
static uint64_t pv_fingerprint(const preview_desc *d)
{
    uint64_t h = UINT64_C(0xcbf29ce484222325);
    uint32_t plane;
    for (plane = 0u; plane < 2u; ++plane) {
        const uint8_t *base = (plane == 0u) ? d->yp : d->cp;
        uint64_t pitch = (uint64_t)d->im.pitch[plane];
        uint32_t gy;
        for (gy = 0u; gy < 4u; ++gy) {
            uint32_t y = (uint32_t)(((uint64_t)(2u * gy + 1u) * (uint64_t)d->im.h) >> 3);
            uint32_t gx;
            for (gx = 0u; gx < 4u; ++gx) {
                uint32_t x = (uint32_t)(((uint64_t)(2u * gx + 1u) * (uint64_t)d->im.w) >> 3);
                uint64_t off = (uint64_t)y * pitch + (uint64_t)x;
                h ^= (uint64_t)base[off];
                h *= UINT64_C(0x100000001b3);
            }
        }
    }
    return h;
}

static int pv_guard_is_duplicate(uint64_t previews, const preview_desc *desc,
                                 const FilmHdfSettings *s)
{
    uint32_t k, p;
    if (!atomic_load_explicit(&g_pv_guard_ready, memory_order_acquire)) {
        return 0;
    }
    if (atomic_load_explicit(&g_pv_guard_s, memory_order_relaxed) != previews ||
        atomic_load_explicit(&g_pv_guard_sig, memory_order_relaxed) != pv_settings_sig(s)) {
        return 0;
    }
    for (k = 0u; k < 3u; ++k) {
        for (p = 0u; p < 2u; ++p) {
            if (atomic_load_explicit(&g_pv_guard_dma[k * 2u + p], memory_order_relaxed) !=
                desc[k].im.dma[p]) {
                return 0;
            }
        }
    }
    for (k = 0u; k < 3u; ++k) {
        if (pv_fingerprint(&desc[k]) !=
            atomic_load_explicit(&g_pv_guard_fp[k], memory_order_relaxed)) {
            return 0;
        }
    }
    return 1;
}

static void pv_guard_record(uint64_t previews, const preview_desc *desc,
                            const FilmHdfSettings *s)
{
    uint32_t k, p;
    atomic_store_explicit(&g_pv_guard_ready, 0u, memory_order_release);
    atomic_store_explicit(&g_pv_guard_s, previews, memory_order_relaxed);
    for (k = 0u; k < 3u; ++k) {
        for (p = 0u; p < 2u; ++p) {
            atomic_store_explicit(&g_pv_guard_dma[k * 2u + p], desc[k].im.dma[p],
                                  memory_order_relaxed);
        }
        atomic_store_explicit(&g_pv_guard_fp[k], pv_fingerprint(&desc[k]),
                              memory_order_relaxed);
    }
    atomic_store_explicit(&g_pv_guard_sig, pv_settings_sig(s), memory_order_relaxed);
    atomic_store_explicit(&g_pv_guard_ready, 1u, memory_order_release);
}

/* ------------------------------------------------------------------ */
/* v12: processed-main snapshot helpers + shared preview validation    */
/* ------------------------------------------------------------------ */

static int main_desc_fields_equal(const zf_image_desc *a, const zf_image_desc *b)
{
    return a->f0 == b->f0 && a->f1 == b->f1 &&
           a->x == b->x && a->y == b->y &&
           a->w == b->w && a->h == b->h &&
           a->bw == b->bw && a->bh == b->bh &&
           a->pitch[0] == b->pitch[0] && a->pitch[1] == b->pitch[1] &&
           a->dma[0] == b->dma[0] && a->dma[1] == b->dma[1];
}

/* Snapshot validation: 1 = usable read-only source, 0 = no snapshot yet,
 * -1 = snapshot present but fields/spans/aliases fail validation. */
static int snapshot_prepare(uint8_t **yp_out, uint8_t **cp_out, uint64_t spans_out[2])
{
    zf_image_desc im;
    uint64_t spans[2];
    uint64_t cpu[2];
    uint32_t p;

    if (atomic_load_explicit(&g_main_done_valid, memory_order_acquire) == 0u) {
        return 0;
    }
    bytes_copy(&im, &g_main_done.im, sizeof(im));
    if (im.f0 != 1u || im.f1 != 0u || im.x != 0u || im.y != 0u ||
        im.w == 0u || im.h == 0u || im.w > im.bw || im.h > im.bh ||
        im.bw == 0u || im.bh == 0u || im.bw > 8192u || im.bh > 8192u ||
        im.pitch[0] < im.bw || im.pitch[1] < im.bw ||
        (im.pitch[0] & 63u) != 0u || (im.pitch[1] & 63u) != 0u ||
        (im.w & 1u) != 0u) {
        return -1;
    }
    for (p = 0u; p < 2u; ++p) {
        if (im.dma[p] == 0u || (im.dma[p] & 15u) != 0u) {
            return -1;
        }
        spans[p] = (uint64_t)(im.bh - 1u) * (uint64_t)im.pitch[p] + (uint64_t)im.bw;
        if (spans[p] == 0u || spans[p] > UINT64_C(0x40000000) ||
            spans[p] != g_main_done.spans[p]) {
            return -1;
        }
        cpu[p] = g_cpu_alias ? g_cpu_alias(im.dma[p]) : 0u;
        if (cpu[p] == 0u || !ram_mapped(cpu[p], spans[p], 0u)) {
            return -1;
        }
    }
    if (im.dma[0] < im.dma[1] + spans[1] && im.dma[1] < im.dma[0] + spans[0]) {
        return -1;
    }
    *yp_out = (uint8_t *)(uintptr_t)cpu[0];
    *cp_out = (uint8_t *)(uintptr_t)cpu[1];
    spans_out[0] = spans[0];
    spans_out[1] = spans[1];
    return 1;
}

static int snapshot_fp_ok(const uint8_t *yp, const uint8_t *cp)
{
    return main_fp_compute(yp, cp, &g_main_done.im) == g_main_done.fp;
}

/* Compute the 8x8 Y/C sampled fingerprint for an arbitrary main-style
 * descriptor through read-only CPU aliases. 1 on success, 0 if invalid. */
static int desc_fp_compute(const zf_image_desc *im, uint64_t *fp_out)
{
    uint64_t spans[2];
    uint64_t cpu[2];
    uint32_t p;

    if (im->f0 != 1u || im->f1 != 0u || im->x != 0u || im->y != 0u ||
        im->w == 0u || im->h == 0u || im->w > im->bw || im->h > im->bh ||
        im->bw == 0u || im->bh == 0u || im->bw > 8192u || im->bh > 8192u ||
        im->pitch[0] < im->bw || im->pitch[1] < im->bw ||
        (im->pitch[0] & 63u) != 0u || (im->pitch[1] & 63u) != 0u ||
        (im->w & 1u) != 0u) {
        return 0;
    }
    for (p = 0u; p < 2u; ++p) {
        if (im->dma[p] == 0u || (im->dma[p] & 15u) != 0u) {
            return 0;
        }
        spans[p] = (uint64_t)(im->bh - 1u) * (uint64_t)im->pitch[p] + (uint64_t)im->bw;
        if (spans[p] == 0u || spans[p] > UINT64_C(0x40000000) ||
            !ram_mapped(im->dma[p], spans[p], 0u)) {
            return 0;
        }
        cpu[p] = g_cpu_alias ? g_cpu_alias(im->dma[p]) : 0u;
        if (cpu[p] == 0u || !ram_mapped(cpu[p], spans[p], 0u)) {
            return 0;
        }
    }
    if (im->dma[0] < im->dma[1] + spans[1] && im->dma[1] < im->dma[0] + spans[0]) {
        return 0;
    }
    *fp_out = main_fp_compute((const uint8_t *)(uintptr_t)cpu[0],
                              (const uint8_t *)(uintptr_t)cpu[1], im);
    return 1;
}

/* 1 when im equals the saved processed-main snapshot AND the saved CPU
 * aliases still hold the processed pixels (sampled fingerprint). */
static int main_desc_matches_snapshot(const zf_image_desc *im)
{
    uint8_t *yp = NULL;
    uint8_t *cp = NULL;
    uint64_t spans[2];
    if (!main_desc_fields_equal(im, &g_main_done.im)) {
        return 0;
    }
    if (snapshot_prepare(&yp, &cp, spans) != 1) {
        return 0;
    }
    return snapshot_fp_ok(yp, cp);
}

/* v8 validation factored for reuse by the main gate (pre-resample at main
 * time) and the preview gate. Returns 1 with desc/previews filled, or 0 with
 * *err_out set to the v8 bundle error code. Never writes image bytes. */
static int validate_preview_bundle(uint64_t frame, preview_desc desc[3],
                                   uint64_t *previews_out, int32_t *err_out)
{
    static const uint32_t offs[3] = {0x20u, 0x48u, 0x70u};
    uint64_t previews;
    uint32_t k, p;

    if (!ram_mapped(frame, UINT64_C(0x718), 0u)) {
        *err_out = PV_REASON_S_UNMAPPED;
        return 0;
    }
    previews = read64_unaligned(frame + UINT64_C(0x618));
    if (previews == 0u || !ram_mapped(previews, UINT64_C(0x98), 0u)) {
        *err_out = PV_REASON_S_UNMAPPED;
        return 0;
    }
    for (k = 0u; k < 3u; ++k) {
        uint64_t daddr = previews + (uint64_t)offs[k];
        zf_image_desc im;
        if (!ram_mapped(daddr, UINT64_C(40), 0u)) {
            *err_out = PV_REASON_DESC_UNMAPPED + (int32_t)k + 1;
            return 0;
        }
        bytes_copy(&im, (const void *)(uintptr_t)daddr, sizeof(im));
        if (im.f0 != 1u || im.f1 != 0u || im.w < 16u || im.h < 16u ||
            im.w > im.bw || im.h > im.bh ||
            im.bw == 0u || im.bh == 0u || im.bw > 8192u || im.bh > 8192u ||
            im.pitch[0] < im.bw || im.pitch[1] < im.bw ||
            (im.pitch[0] & 63u) != 0u || (im.pitch[1] & 63u) != 0u ||
            (im.w & 3u) != 0u || (im.h & 1u) != 0u) {
            *err_out = PV_REASON_FIELDS + (int32_t)k + 1;
            return 0;
        }
        if (im.x != 0u || im.y != 0u) {
            *err_out = PV_REASON_OFFSET + (int32_t)k + 1;
            return 0;
        }
        desc[k].im = im;
        desc[k].yp = NULL;
        desc[k].cp = NULL;
        for (p = 0u; p < 2u; ++p) {
            uint64_t span;
            uint64_t cpu;
            if (im.dma[p] == 0u || (im.dma[p] & 15u) != 0u) {
                *err_out = PV_REASON_PLANES + (int32_t)k + 1;
                return 0;
            }
            span = (uint64_t)(im.bh - 1u) * (uint64_t)im.pitch[p] + (uint64_t)im.bw;
            if (span == 0u || span > UINT64_C(0x40000000) ||
                !ram_mapped(im.dma[p], span, 0u)) {
                *err_out = PV_REASON_PLANES + (int32_t)k + 1;
                return 0;
            }
            cpu = g_cpu_alias ? g_cpu_alias(im.dma[p]) : 0u;
            if (cpu == 0u || !ram_mapped(cpu, span, 1u)) {
                *err_out = PV_REASON_PLANES + (int32_t)k + 1;
                return 0;
            }
            desc[k].spans[p] = span;
            if (p == 0u) {
                desc[k].yp = (uint8_t *)(uintptr_t)cpu;
            } else {
                desc[k].cp = (uint8_t *)(uintptr_t)cpu;
            }
        }
        if (im.dma[0] < im.dma[1] + desc[k].spans[1] &&
            im.dma[1] < im.dma[0] + desc[k].spans[0]) {
            *err_out = PV_REASON_PLANES + (int32_t)k + 1;
            return 0;
        }
    }
    /* reject any overlap among the six preview planes across all three
     * descriptors (15 pairs, Y-vs-C included) before any pixel write. */
    {
        uint64_t pstart[6];
        uint64_t pspan[6];
        uint32_t a, b;
        for (k = 0u; k < 3u; ++k) {
            pstart[k * 2u] = desc[k].im.dma[0];
            pspan[k * 2u] = desc[k].spans[0];
            pstart[k * 2u + 1u] = desc[k].im.dma[1];
            pspan[k * 2u + 1u] = desc[k].spans[1];
        }
        for (a = 0u; a < 6u; ++a) {
            for (b = a + 1u; b < 6u; ++b) {
                if (ranges_overlap(pstart[a], pspan[a], pstart[b], pspan[b])) {
                    *err_out = PV_REASON_OVERLAP;
                    return 0;
                }
            }
        }
    }
    /* Best-effort overlap check against the current main-image descriptor.
     * frame+0x600 may be cleared after the main JPEG action; when unreadable
     * or invalid the check is skipped and never gates preview preparation. */
    {
        uint64_t image = read64_unaligned(frame + UINT64_C(0x600));
        if (image != 0u && ram_mapped(image, UINT64_C(0x58), 0u)) {
            zf_image_desc mim;
            bytes_copy(&mim, (const void *)(uintptr_t)(image + UINT64_C(0x30)), sizeof(mim));
            if (mim.f0 == 1u && mim.f1 == 0u) {
                uint32_t mp;
                for (mp = 0u; mp < 2u; ++mp) {
                    uint64_t mspan;
                    uint32_t a, b;
                    if (mim.dma[mp] == 0u || (mim.dma[mp] & 15u) != 0u ||
                        mim.bw == 0u || mim.bh == 0u ||
                        mim.bw > 8192u || mim.bh > 8192u ||
                        mim.pitch[mp] < mim.bw) {
                        continue;
                    }
                    mspan = (uint64_t)(mim.bh - 1u) * (uint64_t)mim.pitch[mp] +
                            (uint64_t)mim.bw;
                    if (mspan == 0u || mspan > UINT64_C(0x40000000) ||
                        !ram_mapped(mim.dma[mp], mspan, 0u)) {
                        continue;
                    }
                    for (a = 0u; a < 3u; ++a) {
                        for (b = 0u; b < 2u; ++b) {
                            if (ranges_overlap(mim.dma[mp], mspan,
                                               desc[a].im.dma[b], desc[a].spans[b])) {
                                *err_out = PV_REASON_MAIN_OVERLAP;
                                return 0;
                            }
                        }
                    }
                }
            }
        }
    }
    *previews_out = previews;
    return 1;
}

static void finish_preview_bundle(uint64_t previews, const preview_desc desc[3],
                                  const FilmHdfSettings *s,
                                  uint32_t applied, int32_t err)
{
    atomic_store_explicit(&g_pv_prepped, 0u, memory_order_release);
    pv_guard_record(previews, desc, s);
    atomic_store_explicit(&g_stat_pv_applied, applied, memory_order_relaxed);
    atomic_store_explicit(&g_stat_pv_reason, err, memory_order_relaxed);
    atomic_store_explicit(&g_ui_dirty, 1u, memory_order_release);
}

/* Area-average downscale of the processed main NV16 planes into all three
 * preview descriptors, followed by cache clean. Caller holds g_busy. */
static uint32_t write_previews_from_main(const preview_desc desc[3],
                                         const uint8_t *myp, const uint8_t *mcp,
                                         const uint64_t mspans[2], int32_t *err)
{
    uint32_t k, applied = 0u;
    *err = 0;
    for (k = 0u; k < 3u; ++k) {
        uint32_t cw = desc[k].im.w;
        uint32_t ch = desc[k].im.h;
        uint32_t oy = 0u;
        int rrc;
        if (desc[k].im.w == 160u && desc[k].im.h == 120u) {
            /* Stock IFD1 160x120 layout: 160x106 content at y=7 (7-row bars). */
            cw = 160u;
            ch = 106u;
            oy = 7u;
        }
        rrc = filmhdf_resample_nv16(desc[k].yp, desc[k].cp,
                                    desc[k].im.w, desc[k].im.h, oy,
                                    cw, ch,
                                    desc[k].im.pitch[0], desc[k].im.pitch[1],
                                    (size_t)desc[k].spans[0], (size_t)desc[k].spans[1],
                                    myp, mcp, g_main_done.im.w, g_main_done.im.h,
                                    g_main_done.im.pitch[0], g_main_done.im.pitch[1],
                                    (size_t)mspans[0], (size_t)mspans[1]);
        if (rrc != 0) {
            *err = PV_REASON_PIPELINE;
            break;
        }
        mark_workspace_dirty(desc[k].yp, desc[k].spans[0]);
        mark_workspace_dirty(desc[k].cp, desc[k].spans[1]);
        ++applied;
    }
    return applied;
}

/* v12: run right after the main gate has processed the main still plane,
 * while the main descriptor and both planes are guaranteed alive, before the
 * stock main JPEG action can release frame+0x600. Resamples the three preview
 * planes from the processed main and records the duplicate guard so the later
 * preview gate recognizes the buffers as already prepared. Failures here are
 * non-fatal: the preview gate can still resample from the snapshot if the main
 * buffer survived. */
static void prepare_previews_after_main(uint64_t frame)
{
    preview_desc desc[3];
    uint64_t previews = 0u;
    int32_t err = 0;
    FilmHdfSettings s;
    uint8_t *myp = NULL;
    uint8_t *mcp = NULL;
    uint64_t mspans[2];
    uint32_t expected = 0u;
    uint32_t applied;

    if (snapshot_prepare(&myp, &mcp, mspans) != 1 || !snapshot_fp_ok(myp, mcp)) {
        return;
    }
    if (!validate_preview_bundle(frame, desc, &previews, &err)) {
        return;
    }
    load_settings(&s);
    if (!atomic_compare_exchange_strong_explicit(&g_busy, &expected, 1u,
                                                 memory_order_acq_rel, memory_order_acquire)) {
        return;
    }
    if (snapshot_prepare(&myp, &mcp, mspans) != 1 || !snapshot_fp_ok(myp, mcp)) {
        atomic_store_explicit(&g_busy, 0u, memory_order_release);
        return;
    }
    applied = write_previews_from_main(desc, myp, mcp, mspans, &err);
    finish_preview_bundle(previews, desc, &s, applied, err);
    if (err == 0 && applied > 0u) {
        atomic_store_explicit(&g_pv_prepped, 1u, memory_order_release);
    }
    atomic_store_explicit(&g_busy, 0u, memory_order_release);
}

/* v12: the preview gate resamples the three preview/thumbnail planes from the
 * processed-main snapshot. Usually the main gate already prepared the preview
 * buffers (guard matches -> early return). Otherwise the snapshot is verified
 * (descriptor fields + spans + CPU alias mapping + 8x8 Y/C fingerprint); if
 * the snapshot is stale and frame+0x600 still names an unsubmitted main image
 * (job+0x18 == 0, preview-before-main order), the main image is processed here
 * once and the later main gate skips the duplicate. Any failure leaves all
 * preview bytes untouched and clears PV. */
static void process_preview_bundle(uint64_t ctx)
{
    uint64_t frame;
    uint64_t previews = 0u;
    preview_desc desc[3];
    FilmHdfSettings s;
    Z8FilmSimConfig cfg;
    uint8_t *myp = NULL;
    uint8_t *mcp = NULL;
    uint64_t mspans[2];
    uint32_t cfg_seq, expected = 0u;
    uint32_t applied;
    int32_t err = 0;
    int snap;
    int prepped;

    if (!atomic_exchange_explicit(&g_pv_pending, 0u, memory_order_acq_rel)) {
        return;
    }
    prepped = (atomic_load_explicit(&g_pv_prepped, memory_order_acquire) != 0u) ? 1 : 0;
    if (!ram_mapped(ctx, UINT64_C(0xc0), 0u)) {
        pv_gate_fail(PV_REASON_S_UNMAPPED, prepped);
        return;
    }
    frame = read64_unaligned(ctx + UINT64_C(0x18));
    if (!validate_preview_bundle(frame, desc, &previews, &err)) {
        pv_gate_fail(err, prepped);
        return;
    }
    load_settings(&s);
    if (pv_guard_is_duplicate(previews, desc, &s)) {
        /* Prepared by the main gate (or a re-entered preview gate) for this
         * same shot; pixels already match the processed main. */
        return;
    }
    cfg_seq = atomic_fetch_add_explicit(&g_cfg_seq, 1u, memory_order_relaxed);
    if (!filmhdf_build_z8_config(&s, cfg_seq, &cfg)) {
        pv_gate_fail(PV_REASON_DORMANT, prepped);
        return;
    }
    snap = snapshot_prepare(&myp, &mcp, mspans);
    if (snap == 1 && !snapshot_fp_ok(myp, mcp)) {
        snap = 2; /* snapshot exists but its pixels changed (stale/reused) */
    }
    if (snap != 1) {
        int fb = 0;
        uint64_t image = read64_unaligned(frame + UINT64_C(0x600));
        uint64_t job = read64_unaligned(frame + UINT64_C(0x620));
        if (image != 0u && ram_mapped(image, UINT64_C(0x58), 0u) &&
            job != 0u && ram_mapped(job, UINT64_C(0x9a8), 0u) &&
            *(const volatile uint8_t *)(uintptr_t)(job + UINT64_C(0x18)) == 0u) {
            /* Preview gate runs before the main action for this job: process
             * the still main image now; the main gate will see the snapshot
             * match and skip re-applying the pipeline. Refuse if an earlier
             * main-gate attempt on this descriptor changed the buffer. */
            int blocked = 0;
            if (atomic_load_explicit(&g_main_attempt_valid, memory_order_acquire) != 0u) {
                zf_image_desc cur_im;
                uint64_t cur_fp = 0u;
                bytes_copy(&cur_im, (const void *)(uintptr_t)(image + UINT64_C(0x30)),
                           sizeof(cur_im));
                if (main_desc_fields_equal(&cur_im, &g_main_attempt_im) &&
                    desc_fp_compute(&cur_im, &cur_fp) &&
                    cur_fp != g_main_attempt_pre_fp) {
                    blocked = 1;
                }
            }
            if (blocked) {
                fb = 3;
            } else {
                atomic_store_explicit(&g_main_done_valid, 0u, memory_order_release);
                process_image(image + UINT64_C(0x30));
                if (atomic_load_explicit(&g_main_done_valid, memory_order_acquire) != 0u) {
                    if (snapshot_prepare(&myp, &mcp, mspans) == 1 &&
                        snapshot_fp_ok(myp, mcp)) {
                        snap = 1;
                    } else {
                        fb = 2;
                    }
                } else {
                    fb = 1;
                }
            }
        }
        atomic_store_explicit(&g_main_attempt_valid, 0u, memory_order_release);
        if (snap != 1) {
            if (fb == 1 || fb == 3) {
                pv_gate_fail(PV_REASON_MAIN_APPLY, prepped);
            } else if (fb == 2) {
                pv_gate_fail(PV_REASON_MAIN_SNAP, prepped);
            } else if (snap == 2) {
                pv_gate_fail(PV_REASON_MAIN_CHANGED, prepped);
            } else if (snap == -1) {
                pv_gate_fail(PV_REASON_MAIN_SNAP, prepped);
            } else {
                pv_gate_fail(PV_REASON_MAIN_SOURCE, prepped);
            }
            return;
        }
    }
    if (!atomic_compare_exchange_strong_explicit(&g_busy, &expected, 1u,
                                                 memory_order_acq_rel, memory_order_acquire)) {
        pv_gate_fail(PV_REASON_BUSY, prepped);
        return;
    }
    if (snapshot_prepare(&myp, &mcp, mspans) != 1 || !snapshot_fp_ok(myp, mcp)) {
        atomic_store_explicit(&g_busy, 0u, memory_order_release);
        pv_gate_fail(PV_REASON_MAIN_CHANGED, prepped);
        return;
    }
    applied = write_previews_from_main(desc, myp, mcp, mspans, &err);
    finish_preview_bundle(previews, desc, &s, applied, err);
    atomic_store_explicit(&g_busy, 0u, memory_order_release);
}

static uint64_t film_hook_gate(uint64_t ctx, uintptr_t orig_addr)
{
    uint64_t (*orig)(uint64_t) = (uint64_t (*)(uint64_t))orig_addr;
    uint64_t frame;
    uint64_t job;
    uint64_t image;
    int conditional;

    atomic_fetch_add_explicit(&g_stat_entered, 1u, memory_order_relaxed);
    if (expected_is_main(orig_addr)) {
        atomic_fetch_add_explicit(&g_stat_main, 1u, memory_order_relaxed);
    }
    if (atomic_load_explicit(&g_stopping, memory_order_acquire) || !g_api) {
        return orig(ctx);
    }
    if (!atomic_load_explicit(&g_enabled, memory_order_acquire)) {
        return orig(ctx);
    }
    if (!ram_mapped(ctx, UINT64_C(0xc0), 0u)) {
        record_reason(REASON_CTX_UNMAPPED);
        return orig(ctx);
    }
    if (*(const volatile uint8_t *)(uintptr_t)(ctx + 4u) != 0u) {
        return orig(ctx);
    }
    conditional = (*(const volatile uint8_t *)(uintptr_t)(ctx + 0xb8u) != 0u) &&
                  ((*(const volatile uint8_t *)(uintptr_t)ctx & 1u) != 0u);
    if (((orig_addr == (uintptr_t)UINT64_C(0x40e73990) ||
          orig_addr == (uintptr_t)UINT64_C(0x40e740bc) ||
          orig_addr == (uintptr_t)UINT64_C(0x40e7432c) ||
          orig_addr == (uintptr_t)UINT64_C(0x40e74e60)) && conditional) ||
        ((orig_addr == (uintptr_t)UINT64_C(0x40e739b4) ||
          orig_addr == (uintptr_t)UINT64_C(0x40e740e0) ||
          orig_addr == (uintptr_t)UINT64_C(0x40e74350) ||
          orig_addr == (uintptr_t)UINT64_C(0x40e74e84)) && !conditional)) {
        return orig(ctx);
    }
    if (!expected_is_main(orig_addr)) {
        if (orig_addr == (uintptr_t)UINT64_C(0x40e74e60) ||
            orig_addr == (uintptr_t)UINT64_C(0x40e74e84) ||
            orig_addr == (uintptr_t)UINT64_C(0x40e7461c)) {
            process_preview_bundle(ctx);
        }
        return orig(ctx);
    }
    frame = read64_unaligned(ctx + UINT64_C(0x18));
    if (!ram_mapped(frame, UINT64_C(0x718), 0u)) {
        record_reason(REASON_FRAME_UNMAPPED);
        return orig(ctx);
    }
    job = read64_unaligned(frame + UINT64_C(0x620));
    if (!ram_mapped(job, UINT64_C(0x9a8), 0u)) {
        record_reason(REASON_FRAME_UNMAPPED);
        return orig(ctx);
    }
    image = read64_unaligned(frame + UINT64_C(0x600));
    if (!ram_mapped(image, UINT64_C(0x58), 0u)) {
        record_reason(REASON_FRAME_UNMAPPED);
        return orig(ctx);
    }
    if (*(const volatile uint8_t *)(uintptr_t)(job + UINT64_C(0x18)) != 0u) {
        return orig(ctx);
    }
    {
        zf_image_desc cur_im;
        uint64_t pre_fp = 0u;
        bytes_copy(&cur_im, (const void *)(uintptr_t)(image + UINT64_C(0x30)), sizeof(cur_im));
        if (main_desc_matches_snapshot(&cur_im)) {
            /* Already processed by the preview-gate catch-up for this shot
             * (preview-before-main order). Keep the snapshot; keep the token
             * armed for the next shot. */
            atomic_store_explicit(&g_pv_pending, 1u, memory_order_release);
            return orig(ctx);
        }
        atomic_store_explicit(&g_pv_prepped, 0u, memory_order_release);
        if (desc_fp_compute(&cur_im, &pre_fp)) {
            g_main_attempt_im = cur_im;
            g_main_attempt_pre_fp = pre_fp;
            atomic_store_explicit(&g_main_attempt_valid, 1u, memory_order_release);
        } else {
            atomic_store_explicit(&g_main_attempt_valid, 0u, memory_order_release);
        }
    }
    atomic_store_explicit(&g_main_done_valid, 0u, memory_order_release);
    atomic_store_explicit(&g_pv_pending, 1u, memory_order_release);
    process_image(image + UINT64_C(0x30));
    if (atomic_load_explicit(&g_main_done_valid, memory_order_acquire) != 0u) {
        prepare_previews_after_main(frame);
        atomic_store_explicit(&g_main_attempt_valid, 0u, memory_order_release);
    }
    return orig(ctx);
}


/* One gate per distinct stock slot target (11 observed on Zf C3.01). */
static uint64_t hook_40e734c4(uint64_t ctx) { return film_hook_gate(ctx, (uintptr_t)UINT64_C(0x40e734c4)); }
static uint64_t hook_40e73990(uint64_t ctx) { return film_hook_gate(ctx, (uintptr_t)UINT64_C(0x40e73990)); }
static uint64_t hook_40e739b4(uint64_t ctx) { return film_hook_gate(ctx, (uintptr_t)UINT64_C(0x40e739b4)); }
static uint64_t hook_40e739c4(uint64_t ctx) { return film_hook_gate(ctx, (uintptr_t)UINT64_C(0x40e739c4)); }
static uint64_t hook_40e77904(uint64_t ctx) { return film_hook_gate(ctx, (uintptr_t)UINT64_C(0x40e77904)); }
static uint64_t hook_40e740bc(uint64_t ctx) { return film_hook_gate(ctx, (uintptr_t)UINT64_C(0x40e740bc)); }
static uint64_t hook_40e740e0(uint64_t ctx) { return film_hook_gate(ctx, (uintptr_t)UINT64_C(0x40e740e0)); }
static uint64_t hook_40e7432c(uint64_t ctx) { return film_hook_gate(ctx, (uintptr_t)UINT64_C(0x40e7432c)); }
static uint64_t hook_40e74350(uint64_t ctx) { return film_hook_gate(ctx, (uintptr_t)UINT64_C(0x40e74350)); }
static uint64_t hook_40e74e60(uint64_t ctx) { return film_hook_gate(ctx, (uintptr_t)UINT64_C(0x40e74e60)); }
static uint64_t hook_40e73e18(uint64_t ctx) { return film_hook_gate(ctx, (uintptr_t)UINT64_C(0x40e73e18)); }
static uint64_t hook_40e7461c(uint64_t ctx) { return film_hook_gate(ctx, (uintptr_t)UINT64_C(0x40e7461c)); }
static uint64_t hook_40e74e84(uint64_t ctx) { return film_hook_gate(ctx, (uintptr_t)UINT64_C(0x40e74e84)); }

static uintptr_t hook_for_expected(uintptr_t orig)
{
    switch ((uint64_t)orig) {
    case UINT64_C(0x40e734c4): return (uintptr_t)(uint64_t (*)(uint64_t))hook_40e734c4;
    case UINT64_C(0x40e73990): return (uintptr_t)(uint64_t (*)(uint64_t))hook_40e73990;
    case UINT64_C(0x40e739b4): return (uintptr_t)(uint64_t (*)(uint64_t))hook_40e739b4;
    case UINT64_C(0x40e739c4): return (uintptr_t)(uint64_t (*)(uint64_t))hook_40e739c4;
    case UINT64_C(0x40e77904): return (uintptr_t)(uint64_t (*)(uint64_t))hook_40e77904;
    case UINT64_C(0x40e740bc): return (uintptr_t)(uint64_t (*)(uint64_t))hook_40e740bc;
    case UINT64_C(0x40e740e0): return (uintptr_t)(uint64_t (*)(uint64_t))hook_40e740e0;
    case UINT64_C(0x40e7432c): return (uintptr_t)(uint64_t (*)(uint64_t))hook_40e7432c;
    case UINT64_C(0x40e74350): return (uintptr_t)(uint64_t (*)(uint64_t))hook_40e74350;
    case UINT64_C(0x40e74e60): return (uintptr_t)(uint64_t (*)(uint64_t))hook_40e74e60;
    case UINT64_C(0x40e73e18): return (uintptr_t)(uint64_t (*)(uint64_t))hook_40e73e18;
    case UINT64_C(0x40e7461c): return (uintptr_t)(uint64_t (*)(uint64_t))hook_40e7461c;
    case UINT64_C(0x40e74e84): return (uintptr_t)(uint64_t (*)(uint64_t))hook_40e74e84;
    default: return 0u;
    }
}

/* Idempotent hook scan. Native v4 modules enter early in boot, so the Zf
 * pipeline pointer tables may not be populated yet. This runs once in entry
 * and then every UI-task tick: read/write mapping and preimage counts are
 * always refreshed for diagnostics; when Enable is On and a slot holds its
 * verified stock value it is atomically swapped to our gate. Slots already
 * owned by another module are left untouched. */
static void refresh_hooks(void)
{
    uint32_t i;
    uint32_t active = 0u;
    uint32_t active_main = 0u;
    uint32_t total_main = 0u;
    uint32_t matched = 0u;
    uint32_t rd = 0u;
    uint32_t wr = 0u;
    int enabled = atomic_load_explicit(&g_enabled, memory_order_acquire) != 0u;
    uint32_t old_active = atomic_load_explicit(&g_stat_hooks, memory_order_relaxed);
    uint32_t old_main = atomic_load_explicit(&g_stat_hooks_main, memory_order_relaxed);
    uint32_t old_match = atomic_load_explicit(&g_stat_slots_match, memory_order_relaxed);
    uint32_t old_rd = atomic_load_explicit(&g_stat_slots_rd, memory_order_relaxed);
    uint32_t old_wr = atomic_load_explicit(&g_stat_slots_wr, memory_order_relaxed);

    for (i = 0u; i < FILM_HDF_GATES; ++i) {
        uintptr_t exp = (uintptr_t)film_hdf_expected[i];
        uintptr_t repl = hook_for_expected(exp);
        int is_main = expected_is_main(exp);
        _Atomic uintptr_t *slot = (_Atomic uintptr_t *)(uintptr_t)film_hdf_slots[i];
        uintptr_t current;
        int writable;
        if (is_main) {
            ++total_main;
        }
        if (repl == 0u) {
            continue;
        }
        if (!ram_mapped((uint64_t)(uintptr_t)slot, UINT64_C(8), 0u)) {
            continue;
        }
        ++rd;
        writable = ram_mapped((uint64_t)(uintptr_t)slot, UINT64_C(8), 1u);
        if (writable) {
            ++wr;
        }
        current = atomic_load_explicit(slot, memory_order_acquire);
        if (current == exp) {
            ++matched;
            if (enabled && writable) {
                uintptr_t wanted = exp;
                if (atomic_compare_exchange_strong_explicit(slot, &wanted, repl,
                                                            memory_order_acq_rel, memory_order_acquire)) {
                    current = repl;
                } else {
                    current = wanted;
                }
            }
        } else if (current == repl) {
            ++matched;
        }
        if (current == repl) {
            ++active;
            if (is_main) {
                ++active_main;
            }
        }
    }
    if (active != old_active || active_main != old_main ||
        matched != old_match || rd != old_rd || wr != old_wr) {
        atomic_store_explicit(&g_ui_dirty, 1u, memory_order_release);
    }
    atomic_store_explicit(&g_stat_hooks, active, memory_order_release);
    atomic_store_explicit(&g_stat_hooks_main, active_main, memory_order_release);
    atomic_store_explicit(&g_stat_hooks_main_total, total_main, memory_order_release);
    atomic_store_explicit(&g_stat_slots_match, matched, memory_order_release);
    atomic_store_explicit(&g_stat_slots_rd, rd, memory_order_release);
    atomic_store_explicit(&g_stat_slots_wr, wr, memory_order_release);
}

static void commit_settings(const FilmHdfSettings *s)
{
    FilmHdfSettings copy = *s;
    if (!filmhdf_settings_valid(&copy)) {
        return;
    }
    atomic_store_explicit(&g_user_changed, 1u, memory_order_release);
    store_settings(&copy);
    save_settings_file(&copy);
    atomic_store_explicit(&g_ui_dirty, 1u, memory_order_release);
}

static void handle_ui_event(const FxUiEvent *e)
{
    FilmHdfSettings s;
    int activate;
    int change;
    int changed = 0;

    if (!e) {
        return;
    }
    activate = (e->event == FX_INPUT_ACTIVATE) ? 1 : 0;
    change = (e->event == FX_INPUT_CHANGE) ? 1 : 0;
    if (!activate && !change) {
        return;
    }
    load_settings(&s);
    switch (e->control) {
    case CTL_ENABLE:
        if (change && e->value <= 1u) {
            s.enabled = (uint8_t)e->value;
        } else {
            s.enabled = s.enabled ? 0u : 1u;
        }
        changed = 1;
        break;
    case CTL_HDF:
        if (change && e->value <= (uint32_t)Z8_HDF_STRONG) {
            s.hdf_level = (uint8_t)e->value;
        } else {
            s.hdf_level = (uint8_t)((s.hdf_level + 1u) % 4u);
        }
        changed = 1;
        break;
    case CTL_HDF_STYLE:
        if (change && e->value <= (uint32_t)Z8_HDF_STYLE_MAX) {
            s.hdf_style = (uint8_t)e->value;
        } else {
            s.hdf_style = (uint8_t)((s.hdf_style + 1u) % 3u);
        }
        changed = 1;
        break;
    case CTL_GRAIN:
        if (change && e->value <= (uint32_t)Z8_ZF_INTENSITY_MAX) {
            s.grain_intensity = (uint8_t)e->value;
        } else {
            s.grain_intensity = (uint8_t)((s.grain_intensity + 1u) % 7u);
        }
        changed = 1;
        break;
    case CTL_SIZE:
        if (change && e->value < 3u) {
            s.grain_size = (uint8_t)(e->value + 1u);
        } else {
            s.grain_size = (uint8_t)((s.grain_size % 3u) + 1u);
        }
        changed = 1;
        break;
    case CTL_BLUR:
        if (change && e->value <= 1u) {
            s.grain_blur = (uint8_t)e->value;
        } else {
            s.grain_blur = (uint8_t)(s.grain_blur ? 0u : 1u);
        }
        changed = 1;
        break;
    case CTL_DIAG:
    case CTL_HOOKS:
    default:
        break;
    }
    if (changed) {
        commit_settings(&s);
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
        if (r == FX_EMPTY) {
            break;
        }
        if (r != FX_OK && r != FX_BUSY) {
            break;
        }
        if (r == FX_BUSY) {
            break;
        }
        if (rep.bytes < sizeof(FxUiEvent)) {
            break;
        }
        bytes_copy(&e, rep.data, sizeof(e));
        handle_ui_event(&e);
    }
}

static void ui_task_main(void *arg)
{
    uint32_t tick = 0u;
    uint32_t cfg_attempts = 0u;
    uint32_t maps_attempts = 0u;
    uint32_t seen_in = 0u;
    uint32_t seen_main = 0u;
    uint32_t seen_app = 0u;
    int32_t seen_r = 0;
    int cfg_done = 0;
    int maps_done = 0;
    (void)arg;

    (void)g_task_delay(300u);
    for (;;) {
        if (!atomic_load_explicit(&g_stopping, memory_order_acquire)) {
            refresh_hooks();
            {
                uint32_t now_in = atomic_load_explicit(&g_stat_entered, memory_order_relaxed);
                uint32_t now_main = atomic_load_explicit(&g_stat_main, memory_order_relaxed);
                uint32_t now_app = atomic_load_explicit(&g_stat_applied, memory_order_relaxed);
                int32_t now_r = atomic_load_explicit(&g_stat_reason, memory_order_relaxed);
                if (now_in != seen_in || now_main != seen_main || now_app != seen_app || now_r != seen_r) {
                    seen_in = now_in;
                    seen_main = now_main;
                    seen_app = now_app;
                    seen_r = now_r;
                    atomic_store_explicit(&g_ui_dirty, 1u, memory_order_release);
                }
            }
            if (atomic_load_explicit(&g_ui_dirty, memory_order_acquire)) {
                put_all_controls();
            }
            poll_ui_events();

            ++tick;
            if (tick >= 50u && !cfg_done) {
                if (atomic_load_explicit(&g_user_changed, memory_order_acquire)) {
                    cfg_done = 1;
                } else {
                    FilmHdfFile f;
                    int rc = card_read_exact(k_cfg_path, &f, (uint32_t)sizeof(f));
                    if (rc == 0) {
                        FilmHdfSettings loaded;
                        if (filmhdf_file_parse(&f, &loaded) &&
                            !atomic_load_explicit(&g_user_changed, memory_order_acquire)) {
                            store_settings(&loaded);
                            atomic_store_explicit(&g_cfg_seq, f.seq, memory_order_release);
                            atomic_store_explicit(&g_ui_dirty, 1u, memory_order_release);
                        }
                        cfg_done = 1;
                    } else if (rc == 1) {
                        cfg_done = 1;
                    } else {
                        ++cfg_attempts;
                        if (cfg_attempts >= 8u) {
                            cfg_done = 1;
                        }
                    }
                }
            }
            if (tick >= 55u && cfg_done && !maps_done) {
                int rc = card_read_exact(k_grain_path, g_grain_tmp, (uint32_t)sizeof(g_grain_tmp));
                if (rc == 0) {
                    z8_zf_grain_maps m;
                    int handled = 0;
                    if (z8_zf_grain_validate_bin(g_grain_tmp, sizeof(g_grain_tmp), &m) == Z8_ZF_GRAIN_OK) {
                        uint32_t expected = 0u;
                        if (atomic_compare_exchange_strong_explicit(&g_busy, &expected, 1u,
                                                                     memory_order_acq_rel, memory_order_acquire)) {
                            z8_zf_grain_maps m2;
                            bytes_copy(g_grain_raw, g_grain_tmp, sizeof(g_grain_raw));
                            if (z8_zf_grain_validate_bin(g_grain_raw, sizeof(g_grain_raw), &m2) == Z8_ZF_GRAIN_OK) {
                                g_grain_maps.map0 = m2.map0;
                                g_grain_maps.map1 = m2.map1;
                                atomic_store_explicit(&g_maps_ready, 1u, memory_order_release);
                                atomic_store_explicit(&g_maps_from_card, 1u, memory_order_release);
                            }
                            atomic_store_explicit(&g_busy, 0u, memory_order_release);
                            handled = 1;
                        }
                    } else {
                        handled = 1; /* invalid override: keep built-in maps */
                    }
                    if (handled) {
                        maps_done = 1;
                        atomic_store_explicit(&g_ui_dirty, 1u, memory_order_release);
                    }
                } else if (rc == 1) {
                    maps_done = 1;
                } else {
                    ++maps_attempts;
                    if (maps_attempts >= 8u) {
                        maps_done = 1;
                    }
                }
            }
        }
        (void)g_task_delay(100u);
    }
}

static FxResult filmhdf_notify(void *context, uint32_t event)
{
    (void)context;
    (void)event;
    atomic_store_explicit(&g_stopping, 1u, memory_order_release);
    return FX_OK;
}

int fenestra_native_entry(const FxNativeBootstrap *api, FxNativeExports *exports)
{
    uintptr_t addr;
    z8_zf_grain_maps maps;
    int32_t tid;
    int32_t started;

    if (!api || !exports || api->abi != FX_RESIDENT_ABI || api->bytes < sizeof(*api) ||
        exports->bytes < FX_NATIVE_EXPORTS_V1_BYTES ||
        !bytes_equal(api->target, k_target_sha256, sizeof(k_target_sha256))) {
        return FX_CAPABILITY;
    }
    g_api = api;

    if (!resolve_fn("core.translation", &addr)) {
        return FX_CAPABILITY;
    }
    g_translate = (translate_fn)addr;
    if (!resolve_fn("rtos.memory.allocate", &addr)) {
        return FX_CAPABILITY;
    }
    g_alloc = (alloc_fn)addr;
    if (!resolve_fn("rtos.memory.release", &addr)) {
        return FX_CAPABILITY;
    }
    g_free = (free_fn)addr;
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

    /* Card helpers are optional: without them the plugin still works with
     * RAM defaults and the synthesized grain maps. */
    (void)resolve_fn("camera.card.open", &addr);
    g_card_open = (card_open_fn)addr;
    (void)resolve_fn("camera.card.read", &addr);
    g_card_read = (card_read_fn)addr;
    (void)resolve_fn("camera.card.write", &addr);
    g_card_write = (card_write_fn)addr;
    (void)resolve_fn("camera.card.close", &addr);
    g_card_close = (card_close_fn)addr;

    g_cpu_alias = (alias_fn)(uintptr_t)ZF_CPU_ALIAS_FN;
    g_cache_clean = (cache_clean_fn)(uintptr_t)ZF_DCACHE_CLEAN_FN;

    if (z8_zf_grain_synth_default_bin(g_grain_raw, sizeof(g_grain_raw), &maps) != Z8_ZF_GRAIN_OK) {
        return FX_INTEGRITY;
    }
    g_grain_maps.map0 = maps.map0;
    g_grain_maps.map1 = maps.map1;
    atomic_store_explicit(&g_maps_ready, 1u, memory_order_release);

    bytes_zero(&g_ui_task, sizeof(g_ui_task));
    g_ui_task.context = 0u;
    g_ui_task.entry = (uintptr_t)(void (*)(void *))ui_task_main;
    g_ui_task.priority = 28u;
    g_ui_task.stack_bytes = (uint64_t)sizeof(g_ui_stack);
    g_ui_task.stack = (uintptr_t)g_ui_stack;
    g_ui_task.processor = 1u;
    g_ui_task.affinity = UINT32_MAX;
    tid = g_task_create(&g_ui_task);
    if (tid < 1) {
        return FX_IO;
    }
    started = g_task_resume(tid);
    if (started != 0) {
        return FX_IO;
    }
    g_ui_task_id = tid;

    refresh_hooks();

    exports->abi = FX_RESIDENT_ABI;
    exports->bytes = (uint32_t)sizeof(*exports);
    exports->purpose = FX_MODULE_EXTENSION;
    exports->flags = 0u;
    exports->context = NULL;
    exports->notify = filmhdf_notify;
    return 0;
}
