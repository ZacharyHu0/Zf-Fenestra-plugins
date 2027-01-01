/* SPDX-License-Identifier: GPL-3.0-only
 * Face Priority - Fenestra v1.0 native resident plugin for Nikon Zf C3.01.
 *
 * Ports the portable core of z8-extended modules/face-priority (Nikon Z8):
 *   - FACECFG0/1.CFG dual-slot CRC32 settings codec ('ZFP2' v2)
 *   - FACEGAL2.BIN gallery ('Z8F2' v2, 17,024 B, 64-D, primary slots 0..7)
 *   - v2.8 face assets per QHXWL/zf-mods face-priority.md:
 *       A:\NIKON\FACEID\ARCINT8.BIN  = Z8FA v2 (106,592 B) A1A embedder
 *       A:\NIKON\FACEID\L5NET.BIN   = Z8L5 v1  (29,984 B) 5-point aligner
 *     (plus legacy FACE_VIP/FENESTRA filenames) with full CRC validation.
 *   - v2.8 enrollment & REID work in the REID task: LAND5 align -> A1A 64-D
 *     embedding -> gallery slots 0..7 (EMA re-enroll), clear current/all,
 *     FACEGAL2.BIN + .BAK backup write with readback check; Registered VIP
 *     matching publishes the same zf_bridge mailbox as v2.6/v2.7.
 *
 * Fenestra v1.0 side:
 *   - native EL1 v4 module (entry_abi == 2), built for zf-c301;
 *   - settings page under WonderLantern module pages;
 *   - settings persisted to A:\FENESTRA\FACECFG0.CFG / FACECFG1.CFG.
 *
 * Bridge (v2.6): zf_bridge.c patches the 27 CV mode records' constructor
 * pointer (record+0x20, stock FUN_40faeb60) to a wrapper that calls the
 * original constructor and swaps [obj+0x40] (stock FUN_410b7910) to the
 * bridge hook synchronously at object creation (the heap cv_self slot
 * 0x0A03CDB330 is short-lived and not polled). The hook applies a safe
 * LEFTMOST/RIGHTMOST SelectionList rank swap after the SS callback fills the
 * list and before FUN_40fbe668 commits it. Manual L/R yield reads the
 * verified SS state fields (override==2 && reason==2, or switch cmd 2/3/6/9).
 * Default mode stays Off (no hook installed); Registered VIP (REID) promotes a
 * group_id from the seqlock mailbox (zf_bridge_reid_publish) once the frame
 * source + worker publish it; with no valid mailbox result it stays
 * pass-through. No Z8 firmware address is used.
 */
#include "fenestra.h"
#include "fenestra_native_sdk.h"
#include "fenestra_platform.h"
#include "fenestra_sdk.h"

#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "faceprio_port_config.h"
#include "faceprio_core.h"
#include "zf_bridge.h"
#include "zf_box.h"
#include "zf_box_io.h"
#include "zf_card_io.h"
#include "zf_face_engine.h"
#include "zf_face_gallery.h"
#include "zf_face_img.h"
#include "zf_face_view.h"
#include "zf_frame.h"
#include "zf_frame_io.h"
#include "zf_reid.h"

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
typedef uint64_t (*zf_translate_fn)(uint64_t address, uint64_t access);
static zf_translate_fn g_translate_fn;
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
static _Atomic uint32_t g_registered = 0u;
static _Atomic uint32_t g_slot_mask = 0u;
static _Atomic uint32_t g_slot = 0u;
static _Atomic uint32_t g_a1a_state = 0u;   /* 0 absent, 1 present invalid, 2 valid */
static _Atomic uint32_t g_land5_state = 0u; /* 0 absent, 1 present invalid, 2 valid */
static _Atomic uint32_t g_gal_state = 0u;   /* ZF_GAL_* */
static _Atomic uint32_t g_a1a_path = 0u;    /* winning candidate index */
static _Atomic uint32_t g_land5_path = 0u;
static _Atomic uint32_t g_enroll_arm = 0u;
static _Atomic uint32_t g_enroll_slot = 0u;   /* slot targeted by armed/last enrollment */
static _Atomic uint32_t g_enroll_status = 0u; /* ZF_ENROLL_* */
static _Atomic uint32_t g_clear_req = 0u;     /* 1 = slot g_clear_slot, 2 = all */
static _Atomic uint32_t g_clear_slot = 0u;    /* slot targeted by g_clear_req == 1 */
static _Atomic uint32_t g_clear_msg = 0u;     /* ZF_CLEAR_MSG_* */
static _Atomic uint32_t g_clear_msg_target = 0xFFFFFFFFu; /* slot or 0xFF = clear all */
static _Atomic uint32_t g_slot_save_req = 0u; /* persist selected slot into gallery header */
static _Atomic uint32_t g_face_img_mask = 0u; /* slots with a valid thumbnail in RAM/card */
static _Atomic uint32_t g_face_img_seq = 0u;  /* bumped on every thumbnail change */
static _Atomic uint32_t g_asset_reload_req = 0u;
static _Atomic uint32_t g_enroll_saved = 0u;
static _Atomic uint32_t g_model_load_ms = 0u;   /* A1A + L5 read/validate duration */
static _Atomic uint32_t g_model_load_done = 0u; /* 1 after first timing sample */
static _Atomic uint32_t g_face_view_state = 0u; /* 0 unknown, 1 ready, 2 unavailable */
static _Atomic uint32_t g_cmd_slot = 0u;        /* slot picked in the Priority slot list (UI) */
static _Atomic uint32_t g_cmd_slot_user = 0u;   /* 1 once the user picked a slot in the list */

/* UI task owns g_cfg; the REID task alone owns models/gallery after entry. */
static _Atomic uint32_t g_cfg_ready = 0u; /* UI finished its one-time cfg card read */
static ExtFacePrioCfg g_cfg;
static _Alignas(16) uint8_t g_cfg_raw[64];

/* REID-task-owned face assets (UI reads atomics only). */
static Z8FaceGalleryV2 g_gallery;
static Z8FaceGalleryV2 g_gallery_prev;
static _Alignas(16) uint8_t g_gallery_raw[sizeof(Z8FaceGalleryV2)];
/* Per-slot thumbnails (REID task fills/clears; UI task reads pixels only when
 * the matching g_face_img_mask bit is set). */
static _Alignas(16) zf_face_img_file_t g_face_img[ZF_FG_SLOTS];
static _Alignas(16) zf_face_img_file_t g_face_img_tmp;
static _Alignas(16) zf_face_img_file_t g_img_new; /* thumbnail staged before gallery save */
/* Per-slot thumbnail diagnostics shown as suffix on "No image":
 * enroll: 1 build failed, 2 card write failed, 3 readback failed, 4 readback mismatch;
 * load:   1 missing, 2 read error/short, 3 bad header/geom, 4 slot mismatch,
 *         5 valid==0 cleared marker, 6 CRC mismatch. */
static _Atomic uint32_t g_img_enroll_diag[ZF_FG_SLOTS];
static _Atomic uint32_t g_img_load_diag[ZF_FG_SLOTS];
static _Alignas(64) z8_a1a_model_t g_a1a_model;
static _Alignas(64) z8_land5_model_t g_land5_model;
static _Alignas(16) int8_t g_reid_ws[Z8_A1A_PIPELINE_WS_BYTES];

/* UI task stack and record (must stay valid for module lifetime). */
static _Alignas(16) uint8_t g_task_stack[32768];
static zf_task_create_record g_task;
static int32_t g_task_id;

/* REID worker task (v2.5): separate ~30 Hz task, own stack, static worker
 * scratch; the UI task keeps its 100 ms cadence. */
#define ZF_REID_TASK_PERIOD_MS 33u
#define ZF_REID_IDLE_PERIOD_MS 100u
#define ZF_REID_CV_FRAME_W     384
#define ZF_REID_CV_FRAME_H     256
/* First on-device bring-up uses the scalar inference path (host-tested end to
 * end); avoids EL1 FP/SIMD/context-switch unknowns. Upstream Z8 uses NEON. */
#define ZF_REID_USE_NEON       0
#define ZF_REID_TASK_PRIORITY  30u

/* Gallery/model states shared with the UI task via atomics. */
enum {
    ZF_GAL_NONE = 0u, /* no compatible gallery file / models unavailable */
    ZF_GAL_OK = 1u,   /* FACEGAL2.BIN loaded & bound to current A1A/L5 */
    ZF_GAL_OLD = 2u   /* file valid Z8F2 but bound to another model fp */
};
enum {
    ZF_ENROLL_IDLE = 0u,
    ZF_ENROLL_READY = 1u,
    ZF_ENROLL_SAVED = 2u,
    ZF_ENROLL_NOCARD = 3u,
    ZF_ENROLL_NOMODEL = 4u,
    ZF_ENROLL_BADGAL = 5u
};
enum {
    ZF_CLEAR_MSG_NONE = 0u,
    ZF_CLEAR_MSG_SLOT = 1u,
    ZF_CLEAR_MSG_ALL = 2u,
    ZF_CLEAR_MSG_FAIL = 3u,
    ZF_CLEAR_MSG_NOMODEL = 4u
};

static _Alignas(16) uint8_t g_reid_task_stack[32768];
static zf_task_create_record g_reid_task;
static int32_t g_reid_task_id;
static z8_faceprio_state_t g_reid_state;

static _Atomic uint32_t g_sens = 1u; /* Z8_FP_SENS_STANDARD mirror */
static _Atomic uint32_t g_reid_assets_ok = 0u;
static _Atomic uint32_t g_reid_task_started = 0u;
static _Atomic uint32_t g_reid_ticks = 0u;
static _Atomic uint32_t g_reid_matches = 0u;
static _Atomic int32_t g_reid_last_rc = 0;
static _Atomic uint32_t g_reid_frame_ok = 0u;
static _Atomic uint32_t g_reid_frame_err = 0u;
static _Atomic int32_t g_reid_last_frame_rc = 0;
static _Atomic uint32_t g_reid_io_err = 0u;
/* v2.14 pure diagnostics for the REID worker (reset whenever Mode changes):
 * faces attempted, strict-align box-crop fallbacks, align/crop/infer failures,
 * best gallery similarity q15 seen since mode change (-32768 = none). */
static _Atomic uint32_t g_reid_crops = 0u;
static _Atomic uint32_t g_reid_fallback = 0u;
static _Atomic uint32_t g_reid_align_fail = 0u;
static _Atomic int32_t  g_reid_best_q15 = -32768;

/* Blue box overlay task (v2.7): Fenestra camera.display.scene global layer. */
#define ZF_BOX_TASK_PERIOD_MS 100u
#define ZF_BOX_TASK_PRIORITY 32u
#define ZF_BOX_TASK_STACK_BYTES 32768u
#define ZF_SS_HELPER_BASE UINT64_C(0x0A04A14A38)
static _Alignas(16) uint8_t g_box_task_stack[ZF_BOX_TASK_STACK_BYTES];
static zf_task_create_record g_box_task;
static int32_t g_box_task_id;
static _Atomic uint32_t g_blue_box = 0u;
static _Alignas(16) zf_box_cmd_t g_box_cmds[ZF_BOX_MAX_CMDS];
static _Alignas(16) zf_box_cmd_t g_box_last_cmds[ZF_BOX_MAX_CMDS];

extern void faceprio_core_link_anchor(void);

static const char k_cfg_path0[] = "A:\\FENESTRA\\FACECFG0.CFG";
static const char k_cfg_path1[] = "A:\\FENESTRA\\FACECFG1.CFG";
static const char k_gallery_path[] = "A:\\FENESTRA\\FACEGAL2.BIN";
static const char k_gallery_bak_path[] = "A:\\FENESTRA\\FACEGAL2.BAK";
static const char k_face_img_prefix[] = "A:\\FENESTRA\\FACEIMG";
static const char k_face_img_suffix[] = ".BIN";

/* UI control ids (v2.12 flat 14-control view; NO Fenestra UI pager).
 *
 * v2.11 used 53 controls / 19 pages, which enabled Fenestra's UI pager
 * (threshold > FX_UI_CONTROLS = 16). The pager creates one FxNativeUi per
 * child page and grows the localized text bank to the far extra pool base
 * (mod_base + 512*(FX_NATIVE_UI_TEXTS+2) = 54,234 ids) for EVERY view. On Zf
 * (STOCK_LANGUAGE_COUNT = 29, 30 bytes/id) one grow allocates and retains a
 * ~1.63 MB bank; the 16 MiB FX_NATIVE_TEXT_BUDGET caps ~10 views and the very
 * first grow needs a 1.63 MB stock-heap block. Result on device: entering a
 * submenu (UI page build) failed and the core showed "UI unavailable; Retry".
 * This layout keeps total controls <= 16 so the pager is never enabled:
 *   root 1
 *     Mode 2 (CHOICE: Off / Registered VIP / Leftmost / Rightmost; picker list)
 *     Blue box 3 (ACTION)
 *     Sensitivity 4 (ACTION)
 *     Registered faces 5 (ACTION, info)
 *     Priority slot 6 (PAGE -> slot menu page; page slot = store index + 1)
 *     Clear all faces 9 (ACTION)
 *     Models 10 (ACTION, info)
 *     Firmware bridge 11 (ACTION, info)
 *   Priority slot page 6 children (page_count 6):
 *     Choose slot 101 (CHOICE: Slot 1..8 + status; picker list = 8-slot list)
 *     Select slot 102 (ACTION)
 *     Face registration 103 (ACTION)
 *     Clear face 104 (ACTION)
 *     View face 105 (PAGE -> nested image page; focus id 105)
 *     REID diag 106 (ACTION, v2.14 info: c/x/f/b worker counters)
 * Flat pages use page id = page_base + store_index + 1 and are built inside
 * the same FxNativeUi (no new view, no text-bank growth). */
enum {
    CTL_ROOT = 1u,
    CTL_MODE = 2u,
    CTL_BLUEBOX = 3u,
    CTL_SENS = 4u,
    CTL_REGISTERED = 5u,
    CTL_SLOT = 6u,
    CTL_CLEARALL = 9u,
    CTL_MODELS = 10u,
    CTL_BRIDGE = 11u,
    CTL_SLOT_CHOICE = 101u,
    CTL_SELECT = 102u,
    CTL_ENROLL = 103u,
    CTL_CLEAR = 104u,
    CTL_VIEW = 105u,
    CTL_REID_DIAG = 106u,
    CTL_INJ_DIAG = 107u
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

static void text_hex32(char *dst, uint32_t cap, uint32_t value)
{
    static const char digits[16] = "0123456789ABCDEF";
    char tmp[8];
    uint32_t n = 0u;
    if (!dst || cap == 0u) {
        return;
    }
    if (value == 0u) {
        text_append(dst, cap, "0");
        return;
    }
    while (value > 0u && n < sizeof(tmp)) {
        tmp[n++] = digits[value & 0xFu];
        value >>= 4;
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
    uint32_t mag;
    if (value < 0) {
        text_append(dst, cap, "-");
        mag = (uint32_t)(-(value + 1)) + 1u;
    } else {
        mag = (uint32_t)value;
    }
    text_u32(dst, cap, mag);
}

/* EL1 translation gate for SubjectDb (0x0A/0x0E DRAM windows): probe base and
 * last byte page with core.translation (AT S1E1R) and compare expected
 * physical pages. Preflight only proved the debug task could read the 0x0E
 * alias; this keeps poll/dispatch/REID from dereferencing an unmapped or
 * mismapped DB pointer in the module task context. */
static int db_ptr_translate_ok(uint64_t addr, uint64_t bytes)
{
    uint64_t par;

    if (!g_translate_fn || bytes == 0u) {
        return 0;
    }
    par = g_translate_fn(addr, 0u);
    if ((par & 1u) != 0u ||
        !zf_bridge_translated_page_ok(addr, par & UINT64_C(0x0000FFFFFFFFF000))) {
        return 0;
    }
    par = g_translate_fn(addr + bytes - 1u, 0u);
    if ((par & 1u) != 0u ||
        !zf_bridge_translated_page_ok(addr + bytes - 1u,
                                      par & UINT64_C(0x0000FFFFFFFFF000))) {
        return 0;
    }
    return 1;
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

static uint64_t zf_time_ticks(void)
{
#if defined(__aarch64__)
    uint64_t v;
    __asm__ volatile("isb; mrs %0, cntpct_el0" : "=r"(v));
    return v;
#else
    return 0u;
#endif
}

static uint32_t zf_ticks_to_ms(uint64_t delta)
{
#if defined(__aarch64__)
    uint64_t hz;
    __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(hz));
    if (hz == 0u) {
        return 0u;
    }
    {
        uint64_t ms = (delta / hz) * 1000u + ((delta % hz) * 1000u) / hz;
        return (ms > UINT64_C(0xFFFFFFFF)) ? UINT32_C(0xFFFFFFFF) : (uint32_t)ms;
    }
#else
    (void)delta;
    return 0u;
#endif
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
    uint32_t rc;
    int32_t closed;
    if (!g_card_open || !g_card_read || !g_card_close || !path || !dst || bytes == 0u) {
        return -1;
    }
    fd = g_card_open(path, 0u, 0u);
    if (fd < 0) {
        return card_errno_is_missing((uint32_t)fd) ? 1 : -1;
    }
    rc = zf_card_io_read_chunked(g_card_read, fd, dst, bytes, &total);
    closed = g_card_close(fd);
    if (rc != 0u || closed != 0 || total != bytes) {
        return -1;
    }
    return 0;
}

static int card_write_exact(const char *path, const void *src, uint32_t bytes)
{
    int32_t fd;
    uint32_t total = 0u;
    uint32_t rc;
    int32_t closed;
    if (!g_card_open || !g_card_write || !g_card_close || !path || !src || bytes == 0u) {
        return 0;
    }
    fd = g_card_open(path, UINT32_C(0x301), 0u);
    if (fd < 0) {
        return 0;
    }
    rc = zf_card_io_write_chunked(g_card_write, fd, src, bytes, &total);
    closed = g_card_close(fd);
    return (rc == 0u && total == bytes && closed == 0) ? 1 : 0;
}

static int text_equal(const char *a, const char *b)
{
    uint32_t i = 0u;
    if (!a || !b) {
        return 0;
    }
    while (a[i] != '\0' && b[i] != '\0') {
        if (a[i] != b[i]) {
            return 0;
        }
        ++i;
    }
    return a[i] == b[i];
}

static void face_img_path(uint32_t slot, char out[32])
{
    char digit[2];
    text_set(out, 32u, k_face_img_prefix);
    digit[0] = (char)('0' + (int)(slot & 7u));
    digit[1] = '\0';
    text_append(out, 32u, digit);
    text_append(out, 32u, k_face_img_suffix);
}

/* REID task only: overwrite a slot sidecar with a cleared (valid=0) marker and
 * drop the RAM image bit. A card write failure is ignored: the gallery slot is
 * already empty, the stale file is ignored at load and the next enrollment
 * overwrites it. */
static void face_img_clear_slot(uint32_t slot)
{
    char path[32];
    uint32_t bit = 1u << (slot & 7u);
    if ((atomic_load_explicit(&g_face_img_mask, memory_order_acquire) & bit) != 0u) {
        face_img_path(slot, path);
        zf_face_img_clear(&g_face_img_tmp, slot);
        (void)card_write_exact(path, &g_face_img_tmp, (uint32_t)sizeof(g_face_img_tmp));
    }
    atomic_store_explicit(&g_img_enroll_diag[slot & 7u], 0u, memory_order_release);
    atomic_store_explicit(&g_img_load_diag[slot & 7u], 0u, memory_order_release);
    atomic_fetch_and_explicit(&g_face_img_mask, ~bit, memory_order_release);
    atomic_fetch_add_explicit(&g_face_img_seq, 1u, memory_order_release);
}

static void face_img_clear_all(void)
{
    uint32_t mask = atomic_load_explicit(&g_face_img_mask, memory_order_acquire) & 0xFFu;
    uint32_t slot;
    atomic_store_explicit(&g_face_img_mask, 0u, memory_order_release);
    for (slot = 0u; slot < ZF_FG_SLOTS; ++slot) {
        if ((mask & (1u << slot)) != 0u) {
            char path[32];
            face_img_path(slot, path);
            zf_face_img_clear(&g_face_img_tmp, slot);
            (void)card_write_exact(path, &g_face_img_tmp, (uint32_t)sizeof(g_face_img_tmp));
        }
    }
    for (slot = 0u; slot < ZF_FG_SLOTS; ++slot) {
        atomic_store_explicit(&g_img_enroll_diag[slot], 0u, memory_order_release);
        atomic_store_explicit(&g_img_load_diag[slot], 0u, memory_order_release);
    }
    atomic_fetch_add_explicit(&g_face_img_seq, 1u, memory_order_release);
}

/* ------------------------------------------------------------------ */
/* Settings load/save (dual-slot FACECFG0/1.CFG)                       */
/* ------------------------------------------------------------------ */
static int load_cfg_from_card(void)
{
    ExtFacePrioCfg c0, c1, picked;
    int have0 = 0, have1 = 0;
    uint32_t slot = 0u;
    int r0, r1;

    r0 = card_read_exact(k_cfg_path0, g_cfg_raw, (uint32_t)sizeof(g_cfg_raw));
    if (r0 < 0) {
        return -1;
    }
    if (r0 == 0 && faceprio_cfg_parse(&c0, g_cfg_raw)) {
        have0 = 1;
    }
    r1 = card_read_exact(k_cfg_path1, g_cfg_raw, (uint32_t)sizeof(g_cfg_raw));
    if (r1 < 0) {
        return -1;
    }
    if (r1 == 0 && faceprio_cfg_parse(&c1, g_cfg_raw)) {
        have1 = 1;
    }
    if (faceprio_cfg_pick(have0 ? &c0 : NULL, have1 ? &c1 : NULL, &picked, &slot)) {
        g_cfg = picked;
        atomic_store_explicit(&g_cfg_slot, slot, memory_order_release);
        atomic_store_explicit(&g_cfg_slot_valid, 1u, memory_order_release);
        atomic_store_explicit(&g_cfg_seq, g_cfg.seq, memory_order_release);
    } else {
        faceprio_cfg_default(&g_cfg);
        atomic_store_explicit(&g_cfg_slot, 0u, memory_order_release);
        atomic_store_explicit(&g_cfg_slot_valid, 0u, memory_order_release);
        atomic_store_explicit(&g_cfg_seq, 0u, memory_order_release);
    }
    atomic_store_explicit(&g_ui_dirty, 1u, memory_order_release);
    return 0;
}

static void save_cfg_to_card(uint32_t seq)
{
    uint32_t slot;
    int ok;
    faceprio_cfg_finalize(&g_cfg, seq);
    slot = faceprio_cfg_write_slot(
        atomic_load_explicit(&g_cfg_slot_valid, memory_order_acquire),
        atomic_load_explicit(&g_cfg_slot, memory_order_acquire));
    ok = card_write_exact(slot == 0u ? k_cfg_path0 : k_cfg_path1, &g_cfg,
                          (uint32_t)sizeof(g_cfg));
    if (ok) {
        atomic_store_explicit(&g_cfg_slot, slot, memory_order_release);
        atomic_store_explicit(&g_cfg_slot_valid, 1u, memory_order_release);
        atomic_store_explicit(&g_cfg_seq, seq, memory_order_release);
    }
}

static void commit_cfg(void)
{
    uint32_t seq = atomic_fetch_add_explicit(&g_cfg_seq, 1u, memory_order_acq_rel) + 1u;
    atomic_store_explicit(&g_user_changed, 1u, memory_order_release);
    save_cfg_to_card(seq);
    atomic_store_explicit(&g_ui_dirty, 1u, memory_order_release);
}

/* ------------------------------------------------------------------ */
/* Face assets: A1A (Z8FA v2) + LAND5 (Z8L5) + FACEGAL2 gallery       */
/* All card I/O in this section runs only on the REID task.           */
/* ------------------------------------------------------------------ */

/* Read exactly expected bytes from path into dst for a model candidate via
 * <=511 B raw card reads (Zf partial-sector cached path).
 * Returns 0 = exact size read, 1 = missing, 2 = wrong size, -1 = read/close error.
 * Never aborts the candidate chain. */
static int card_read_model_candidate(const char *path, void *dst, uint32_t bytes)
{
    int32_t fd;
    uint32_t total = 0u;
    uint32_t rc;
    int32_t closed;
    if (!g_card_open || !g_card_read || !g_card_close || !path || !dst || bytes == 0u) {
        return -1;
    }
    fd = g_card_open(path, 0u, 0u);
    if (fd < 0) {
        return card_errno_is_missing((uint32_t)fd) ? 1 : -1;
    }
    rc = zf_card_io_read_chunked(g_card_read, fd, dst, bytes, &total);
    closed = g_card_close(fd);
    if (rc != 0u || closed != 0 || total > bytes) {
        return -1;
    }
    return total == bytes ? 0 : 2;
}

typedef int (*zf_model_valid_fn)(const void *blob, size_t bytes);

static int validate_a1a_blob(const void *blob, size_t bytes)
{
    return z8_a1a_validate_model((const z8_a1a_model_t *)blob, bytes) == 0 ? 1 : 0;
}

static int validate_land5_blob(const void *blob, size_t bytes)
{
    return z8_land5_validate_model((const z8_land5_model_t *)blob, bytes) == 0 ? 1 : 0;
}

static int load_model_chain(uint32_t kind, void *dst, uint32_t bytes, zf_model_valid_fn validate,
                            _Atomic uint32_t *state_out, _Atomic uint32_t *alt_out)
{
    uint32_t alt;
    int present = 0;
    int valid = 0;
    int ioerr = 0;
    uint32_t found_alt = 0u;

    bytes_zero(dst, bytes);
    for (alt = 0u; alt < FACEPRIO_MODEL_PATH_ALTS; ++alt) {
        const char *path = faceprio_model_path(kind, alt);
        int r;
        if (!path) {
            continue;
        }
        r = card_read_model_candidate(path, dst, bytes);
        if (r == -1) {
            ioerr = 1;
            continue; /* I/O error: try next candidate, tell caller to retry later */
        }
        if (r == 1) {
            continue; /* missing */
        }
        if (r == 2) {
            present = 1;
            bytes_zero(dst, bytes);
            continue; /* short/long file: invalid candidate */
        }
        present = 1;
        if (validate(dst, bytes)) {
            valid = 1;
            found_alt = alt;
            break;
        }
        bytes_zero(dst, bytes);
    }
    if (!valid) {
        bytes_zero(dst, bytes);
    }
    atomic_store_explicit(state_out, valid ? 2u : (present ? 1u : 0u), memory_order_release);
    atomic_store_explicit(alt_out, valid ? found_alt : 0xFFFFFFFFu, memory_order_release);
    return ioerr;
}

static int save_gallery_to_card(uint32_t slot)
{
    /* Backup first, then main; read main back and compare before claiming success. */
    zf_fg_slot_set(&g_gallery, slot);
    z8_face_gallery_v2_seal_crc(&g_gallery);
    if (!card_write_exact(k_gallery_bak_path, &g_gallery, (uint32_t)sizeof(g_gallery))) {
        return 0;
    }
    if (!card_write_exact(k_gallery_path, &g_gallery, (uint32_t)sizeof(g_gallery))) {
        return 0;
    }
    if (card_read_exact(k_gallery_path, g_gallery_raw, (uint32_t)sizeof(g_gallery_raw)) != 0) {
        return 0;
    }
    return bytes_equal(g_gallery_raw, &g_gallery, sizeof(g_gallery)) ? 1 : 0;
}

static void publish_gallery_state(uint32_t gal_state)
{
    uint32_t mask = zf_fg_slot_mask(&g_gallery);
    uint32_t count = zf_fg_count(&g_gallery);
    uint32_t a1a_state = atomic_load_explicit(&g_a1a_state, memory_order_acquire);
    uint32_t l5_state = atomic_load_explicit(&g_land5_state, memory_order_acquire);
    atomic_store_explicit(&g_slot_mask, mask, memory_order_release);
    atomic_store_explicit(&g_registered, count, memory_order_release);
    atomic_store_explicit(&g_gal_state, gal_state, memory_order_release);
    atomic_store_explicit(&g_reid_assets_ok,
                          (a1a_state == 2u && l5_state == 2u && gal_state == ZF_GAL_OK &&
                           count > 0u) ? 1u : 0u,
                          memory_order_release);
    atomic_store_explicit(&g_ui_dirty, 1u, memory_order_release);
}

/* Returns 0 when probing completed (missing/invalid files are a valid result),
 * -1 when at least one card read failed with an I/O error (caller retries). */
static int load_face_assets(void)
{
    uint32_t a1a_state;
    uint32_t l5_state;
    uint32_t a1a_fp;
    uint32_t l5_fp;
    uint32_t gal_state = ZF_GAL_NONE;
    uint32_t slot = 0u;
    int have_gal = 0;
    int ioerr = 0;
    int gr;
    uint64_t model_t0;

    atomic_store_explicit(&g_reid_assets_ok, 0u, memory_order_release);
    atomic_store_explicit(&g_face_img_mask, 0u, memory_order_release);
    atomic_store_explicit(&g_model_load_done, 0u, memory_order_release);
    {
        uint32_t di;
        for (di = 0u; di < ZF_FG_SLOTS; ++di) {
            atomic_store_explicit(&g_img_enroll_diag[di], 0u, memory_order_release);
            atomic_store_explicit(&g_img_load_diag[di], 0u, memory_order_release);
        }
    }
    model_t0 = zf_time_ticks();
    ioerr |= load_model_chain(FACEPRIO_MODEL_A1A, &g_a1a_model, (uint32_t)sizeof(g_a1a_model),
                              validate_a1a_blob, &g_a1a_state, &g_a1a_path);
    ioerr |= load_model_chain(FACEPRIO_MODEL_LAND5, &g_land5_model, (uint32_t)sizeof(g_land5_model),
                              validate_land5_blob, &g_land5_state, &g_land5_path);
    atomic_store_explicit(&g_model_load_ms, zf_ticks_to_ms(zf_time_ticks() - model_t0),
                          memory_order_release);
    atomic_store_explicit(&g_model_load_done, 1u, memory_order_release);
    a1a_state = atomic_load_explicit(&g_a1a_state, memory_order_acquire);
    l5_state = atomic_load_explicit(&g_land5_state, memory_order_acquire);
    a1a_fp = (a1a_state == 2u) ? g_a1a_model.model_fingerprint : 0u;
    l5_fp = (l5_state == 2u) ? g_land5_model.model_fingerprint : 0u;

    /* Main first, fall back to .BAK only if main is absent/wrong-size/CRC-bad.
     * Use container check (64-D or 128-D): a CRC-valid but incompatible layout
     * (e.g. 128-D or other model fingerprint) must be classified OLD below and
     * never treated as "no gallery" (which would let enrollment overwrite it
     * without an explicit Clear all). */
    gr = card_read_model_candidate(k_gallery_path, g_gallery_raw, (uint32_t)sizeof(g_gallery_raw));
    if (gr == -1) {
        ioerr = 1;
    }
    if (gr == 0) {
        memcpy(&g_gallery, g_gallery_raw, sizeof(g_gallery));
        if (zf_fg_container_ok(&g_gallery)) {
            have_gal = 1;
        }
    }
    if (!have_gal) {
        gr = card_read_model_candidate(k_gallery_bak_path, g_gallery_raw, (uint32_t)sizeof(g_gallery_raw));
        if (gr == -1) {
            ioerr = 1;
        }
        if (gr == 0) {
            memcpy(&g_gallery, g_gallery_raw, sizeof(g_gallery));
            if (zf_fg_container_ok(&g_gallery)) {
                have_gal = 1;
            }
        }
    }

    if (a1a_state == 2u && l5_state == 2u) {
        if (have_gal) {
            if (zf_fg_compatible(&g_gallery, a1a_fp, l5_fp)) {
                gal_state = ZF_GAL_OK;
                slot = zf_fg_slot_get(&g_gallery);
                atomic_store_explicit(&g_slot, slot, memory_order_release);
            } else {
                gal_state = ZF_GAL_OLD;
                zf_fg_init_empty(&g_gallery, a1a_fp, l5_fp, 0u);
                atomic_store_explicit(&g_slot, 0u, memory_order_release);
            }
        } else {
            zf_fg_init_empty(&g_gallery, a1a_fp, l5_fp, 0u);
            atomic_store_explicit(&g_slot, 0u, memory_order_release);
            gal_state = ZF_GAL_NONE;
        }
    } else {
        zf_fg_init_empty(&g_gallery, 0u, 0u, 0u);
        atomic_store_explicit(&g_slot, 0u, memory_order_release);
        gal_state = ZF_GAL_NONE;
    }
    /* Thumbnails are sidecar files (FACEIMG0..7.BIN) keyed to gallery slots that
     * hold a template. Missing/invalid sidecars simply mean no image (pre-v2.11
     * enrollments); sidecar read errors never fail asset loading. */
    if (gal_state == ZF_GAL_OK) {
        uint32_t gmask = zf_fg_slot_mask(&g_gallery);
        uint32_t imask = 0u;
        uint32_t s;
        for (s = 0u; s < ZF_FG_SLOTS; ++s) {
            char path[32];
            int rr;
            if ((gmask & (1u << s)) == 0u) {
                continue;
            }
            face_img_path(s, path);
            rr = card_read_exact(path, &g_face_img_tmp, (uint32_t)sizeof(g_face_img_tmp));
            if (rr == 0) {
                int chk = zf_face_img_check(&g_face_img_tmp, s);
                if (chk == 0) {
                    memcpy(&g_face_img[s], &g_face_img_tmp, sizeof(g_face_img_tmp));
                    imask |= 1u << s;
                } else {
                    uint32_t lc = (chk == 2 || chk == 3) ? 3u
                                : ((chk == 4) ? 4u : ((chk == 5) ? 5u : 6u));
                    atomic_store_explicit(&g_img_load_diag[s], lc, memory_order_release);
                }
            } else {
                atomic_store_explicit(&g_img_load_diag[s],
                                      (rr == 1) ? 1u : 2u, memory_order_release);
            }
        }
        atomic_fetch_add_explicit(&g_face_img_seq, 1u, memory_order_release);
        atomic_store_explicit(&g_face_img_mask, imask, memory_order_release);
    }
    publish_gallery_state(gal_state);
    zf_bridge_reid_clear(zf_bridge_global());
    return ioerr ? -1 : 0;
}
/* ------------------------------------------------------------------ */
/* UI controls                                                         */
/* ------------------------------------------------------------------ */
static const char *mode_name(uint32_t choice)
{
    static const char *const names[4] = {"Off", "Registered VIP", "Leftmost", "Rightmost"};
    return names[choice & 3u];
}

static const char *sens_name(uint32_t sens)
{
    static const char *const names[3] = {"Loose", "Standard", "Strict"};
    return names[sens % 3u];
}

static const char *state_sym(uint32_t state)
{
    return (state == 2u) ? "+" : ((state == 1u) ? "!" : "-");
}

/* Signed similarity in q15 -> percent with one decimal (e.g. 15073 -> 46.0). */
static void text_sim_pct(char *out, uint32_t cap, int32_t q15)
{
    int32_t t;
    if (q15 <= -32768) {
        text_append(out, cap, "--");
        return;
    }
    t = (int32_t)(((int64_t)q15 * 1000) / 32768);
    if (t < 0) {
        text_append(out, cap, "-");
        t = -t;
    }
    text_u32(out, cap, (uint32_t)(t / 10));
    text_append(out, cap, ".");
    text_u32(out, cap, (uint32_t)(t % 10));
}

/* Compact context suffix for the REQ_SELECT diagnostics (no spaces so the
 * whole string stays inside the value column). */
static void append_select_diag(char *out, uint32_t cap, const zf_bridge_select_diag_t *sd)
{
    if (!sd) {
        return;
    }
    if (sd->why == ZF_BR_WHY_NO_TARGET) {
        text_append(out, cap, "g");
        if (sd->gid < 0) {
            text_append(out, cap, "-");
        } else {
            text_u32(out, cap, (uint32_t)sd->gid);
        }
        text_append(out, cap, sd->target_state == 2u ? "+"
                              : ((sd->target_state == 1u) ? "z" : "-"));
        text_append(out, cap, "c");
        text_u32(out, cap, sd->sl_count);
    } else if (sd->why == ZF_BR_WHY_ALREADY_PRIMARY) {
        text_append(out, cap, "g");
        if (sd->gid < 0) {
            text_append(out, cap, "-");
        } else {
            text_u32(out, cap, (uint32_t)sd->gid);
        }
    } else if (sd->why == ZF_BR_WHY_MANUAL_YIELD) {
        text_append(out, cap, "o");
        text_u32(out, cap, sd->manual_flags & 0xFFu);
        text_append(out, cap, "r");
        text_u32(out, cap, (sd->manual_flags >> 8) & 0xFFu);
        text_append(out, cap, "k");
        text_u32(out, cap, (sd->manual_flags >> 16) & 0xFFFFu);
    } else if (sd->why == ZF_BR_WHY_REID_STALE || sd->why == ZF_BR_WHY_REID_DB) {
        text_append(out, cap, "e");
        text_i32(out, cap, sd->age);
    } else if (sd->why == ZF_BR_WHY_FOREIGN_CALLER) {
        text_append(out, cap, "c");
        text_u32(out, cap, sd->caller_tag);
    } else if (sd->why == ZF_BR_WHY_NOT_REFILLED) {
        text_append(out, cap, "c");
        text_u32(out, cap, sd->sl_count);
        text_append(out, cap, "p");
        text_u32(out, cap, sd->c0);
    } else if (sd->why == ZF_BR_WHY_BAD_LIST) {
        text_append(out, cap, "c");
        text_u32(out, cap, sd->sl_count);
    }
}

static void build_root_text(char *out, uint32_t cap)
{
    uint32_t choice = faceprio_mode_to_choice(g_cfg.mode);
    text_set(out, cap, "Mode ");
    text_append(out, cap, mode_name(choice));
    text_append(out, cap, " | VIP ");
    text_u32(out, cap, atomic_load_explicit(&g_registered, memory_order_relaxed));
    text_append(out, cap, "/8 | ");
    if (g_cfg.mode == (uint8_t)Z8_FP_MODE_OFF) {
        text_append(out, cap, "bridge off");
    } else if (atomic_load_explicit(&zf_bridge_global()->installed, memory_order_acquire)) {
        if (g_cfg.mode == (uint8_t)Z8_FP_MODE_REID) {
            text_append(out, cap, "REID hooked");
        } else {
            text_append(out, cap, g_cfg.mode == (uint8_t)Z8_FP_MODE_RIGHTMOST ? "hooked R" : "hooked L");
        }
    } else if (g_cfg.mode == (uint8_t)Z8_FP_MODE_REID) {
        text_append(out, cap, "REID pending");
    } else {
        text_append(out, cap, "arming");
    }
}

static const char *const k_mode_option_names[4] = {
    "Off", "Registered VIP", "Leftmost", "Rightmost"
};

static int slot_registered(uint32_t slot)
{
    return (atomic_load_explicit(&g_slot_mask, memory_order_relaxed) & (1u << (slot & 7u))) != 0u;
}

static int slot_has_image(uint32_t slot)
{
    uint32_t bit = 1u << (slot & 7u);
    return (atomic_load_explicit(&g_slot_mask, memory_order_relaxed) & bit) != 0u &&
           (atomic_load_explicit(&g_face_img_mask, memory_order_relaxed) & bit) != 0u;
}

/* Slot targeted by the Priority slot page actions: follows the persisted
 * priority slot until the user picks another slot in the 8-slot list. */
static uint32_t slot_cmd(void)
{
    if (atomic_load_explicit(&g_cmd_slot_user, memory_order_relaxed) == 0u) {
        return atomic_load_explicit(&g_slot, memory_order_relaxed) & 7u;
    }
    return atomic_load_explicit(&g_cmd_slot, memory_order_relaxed) & 7u;
}

static void build_slot_option(uint32_t slot, char *out, uint32_t cap)
{
    uint32_t sel = atomic_load_explicit(&g_slot, memory_order_relaxed) & 7u;
    text_set(out, cap, "Slot ");
    text_u32(out, cap, slot + 1u);
    if (slot == sel && slot_registered(slot)) {
        text_append(out, cap, "  Selected, registered");
    } else if (slot == sel) {
        text_append(out, cap, "  Selected");
    } else if (slot_registered(slot)) {
        text_append(out, cap, "  Registered");
    } else {
        text_append(out, cap, "  Empty");
    }
}

static void build_row_text(uint32_t id, char *out, uint32_t cap)
{
    switch (id) {
    case CTL_BLUEBOX:
        text_set(out, cap, g_cfg.blue_box_on ? "On" : "Off");
        break;
    case CTL_SENS:
        text_set(out, cap, sens_name(g_cfg.sensitivity));
        break;
    case CTL_REGISTERED: {
        uint32_t gs = atomic_load_explicit(&g_gal_state, memory_order_relaxed);
        text_set(out, cap, "");
        text_u32(out, cap, atomic_load_explicit(&g_registered, memory_order_relaxed));
        text_append(out, cap, "/8 (gallery ");
        text_append(out, cap, (gs == ZF_GAL_OK) ? "OK)" : ((gs == ZF_GAL_OLD) ? "old)" : "none)"));
        break;
    }
    case CTL_SLOT: {
        uint32_t slot = slot_cmd();
        text_set(out, cap, "Slot ");
        text_u32(out, cap, slot + 1u);
        if (slot_registered(slot)) {
            text_append(out, cap, " *");
        }
        break;
    }
    case CTL_CLEARALL: {
        uint32_t cm = atomic_load_explicit(&g_clear_msg, memory_order_relaxed);
        uint32_t ct = atomic_load_explicit(&g_clear_msg_target, memory_order_relaxed);
        if (ct == 0xFFFFFFFFu && cm == ZF_CLEAR_MSG_ALL) {
            text_set(out, cap, "Cleared");
        } else if (ct == 0xFFFFFFFFu && cm == ZF_CLEAR_MSG_FAIL) {
            text_set(out, cap, "Failed");
        } else if (ct == 0xFFFFFFFFu && cm == ZF_CLEAR_MSG_NOMODEL) {
            text_set(out, cap, "No model");
        } else {
            text_set(out, cap, "All 8");
        }
        break;
    }
    case CTL_MODELS: {
        uint32_t a1a = atomic_load_explicit(&g_a1a_state, memory_order_relaxed);
        uint32_t l5 = atomic_load_explicit(&g_land5_state, memory_order_relaxed);
        text_set(out, cap, "A1A");
        text_append(out, cap, state_sym(a1a));
        text_append(out, cap, " L5");
        text_append(out, cap, state_sym(l5));
        if (atomic_load_explicit(&g_model_load_done, memory_order_relaxed) != 0u) {
            text_append(out, cap, " ");
            text_u32(out, cap, atomic_load_explicit(&g_model_load_ms, memory_order_relaxed));
            text_append(out, cap, "ms");
        }
        break;
    }
    case CTL_BRIDGE: {
        uint32_t inst = 0u, ps = 0u, applied = 0u;
        zf_bridge_status(&inst, &ps, NULL, NULL, &applied, NULL);
        if (g_cfg.mode == (uint8_t)Z8_FP_MODE_OFF) {
            text_set(out, cap, "Off (no hook)");
        } else if (inst) {
            if (g_cfg.mode == (uint8_t)Z8_FP_MODE_REID) {
                uint32_t started = atomic_load_explicit(&g_reid_task_started, memory_order_acquire);
                uint32_t ready = atomic_load_explicit(&g_reid_assets_ok, memory_order_acquire);
                uint32_t ioerr = atomic_load_explicit(&g_reid_io_err, memory_order_relaxed);
                uint32_t ticks = atomic_load_explicit(&g_reid_ticks, memory_order_relaxed);
                uint32_t matches = atomic_load_explicit(&g_reid_matches, memory_order_relaxed);
                uint32_t ferr = atomic_load_explicit(&g_reid_frame_err, memory_order_relaxed);
                int32_t last_rc = atomic_load_explicit(&g_reid_last_rc, memory_order_relaxed);
                int32_t last_frc = atomic_load_explicit(&g_reid_last_frame_rc, memory_order_relaxed);
                if (!started) {
                    text_set(out, cap, "OK: worker fail");
                } else if (!ready) {
                    uint32_t a1a = atomic_load_explicit(&g_a1a_state, memory_order_relaxed);
                    uint32_t l5 = atomic_load_explicit(&g_land5_state, memory_order_relaxed);
                    uint32_t gs = atomic_load_explicit(&g_gal_state, memory_order_relaxed);
                    uint32_t reg = atomic_load_explicit(&g_registered, memory_order_relaxed);
                    if (a1a != 2u) {
                        text_set(out, cap, "OK: need A1A");
                    } else if (l5 != 2u) {
                        text_set(out, cap, "OK: need L5");
                    } else if (gs == ZF_GAL_OLD) {
                        text_set(out, cap, "OK: clear gal");
                    } else if (gs != ZF_GAL_OK) {
                        text_set(out, cap, "OK: no gallery");
                    } else if (reg == 0u) {
                        text_set(out, cap, "OK: no VIP");
                    } else {
                        text_set(out, cap, "OK: wait");
                    }
                } else if (ioerr) {
                    text_set(out, cap, "OK: mmio err");
                } else if (ticks == 0u) {
                    if (ferr != 0u && last_frc == ZF_DISP_BAD_FORMAT) {
                        /* Menu pages are not NV12 live-view frames; going back
                         * to live view clears this transient state. */
                        text_set(out, cap, "OK: wait LV");
                    } else if (ferr != 0u) {
                        text_set(out, cap, "OK: frame ");
                        text_i32(out, cap, last_frc);
                    } else {
                        text_set(out, cap, "OK: wait frame");
                    }
                } else {
                    zf_bridge_select_diag_t sd;
                    zf_bridge_select_status(zf_bridge_global(), &sd);
                    text_set(out, cap, "t");
                    text_u32(out, cap, ticks);
                    text_append(out, cap, "m");
                    text_u32(out, cap, matches);
                    if (last_rc < 0) {
                        text_append(out, cap, "r");
                        text_i32(out, cap, last_rc);
                    }
                    text_append(out, cap, "s");
                    text_u32(out, cap, sd.calls);
                    text_append(out, cap, "a");
                    text_u32(out, cap, applied);
                    text_append(out, cap, "w");
                    text_u32(out, cap, sd.why);
                    append_select_diag(out, cap, &sd);
                }
            } else {
                zf_bridge_select_diag_t sd;
                zf_bridge_select_status(zf_bridge_global(), &sd);
                text_set(out, cap, g_cfg.mode == (uint8_t)Z8_FP_MODE_RIGHTMOST
                                       ? "Hooked R" : "Hooked L");
                text_append(out, cap, " a");
                text_u32(out, cap, applied);
                text_append(out, cap, " s");
                text_u32(out, cap, sd.calls);
                if (sd.why != 0u) {
                    text_append(out, cap, " w");
                    text_u32(out, cap, sd.why);
                    append_select_diag(out, cap, &sd);
                }
            }
        } else {
            if (g_cfg.mode == (uint8_t)Z8_FP_MODE_REID) {
                text_set(out, cap, "Arming REID: ");
            } else {
                text_set(out, cap, "Arming: ");
            }
            if (ps == ZF_BR_POLL_WAIT_SELF) {
                text_append(out, cap, "wait");
            } else {
                text_append(out, cap, "error ");
                text_u32(out, cap, ps);
            }
        }
        break;
    }
    case CTL_SELECT: {
        uint32_t slot = slot_cmd();
        uint32_t sel = atomic_load_explicit(&g_slot, memory_order_relaxed) & 7u;
        text_set(out, cap, (slot == sel) ? "Selected" : "");
        break;
    }
    case CTL_ENROLL: {
        uint32_t slot = slot_cmd();
        uint32_t arm = atomic_load_explicit(&g_enroll_arm, memory_order_relaxed);
        uint32_t st = atomic_load_explicit(&g_enroll_status, memory_order_relaxed);
        uint32_t es = atomic_load_explicit(&g_enroll_slot, memory_order_relaxed) & 7u;
        if (es != slot) {
            text_set(out, cap, "Idle");
        } else if (arm != 0u) {
            text_set(out, cap, "Ready");
        } else {
            switch (st) {
            case ZF_ENROLL_SAVED: text_set(out, cap, "Saved"); break;
            case ZF_ENROLL_NOCARD: text_set(out, cap, "No card"); break;
            case ZF_ENROLL_NOMODEL: text_set(out, cap, "No model"); break;
            case ZF_ENROLL_BADGAL: text_set(out, cap, "Clear all"); break;
            default: text_set(out, cap, "Idle"); break;
            }
        }
        break;
    }
    case CTL_CLEAR: {
        uint32_t slot = slot_cmd();
        uint32_t cm = atomic_load_explicit(&g_clear_msg, memory_order_relaxed);
        uint32_t ct = atomic_load_explicit(&g_clear_msg_target, memory_order_relaxed);
        if (ct == slot && cm == ZF_CLEAR_MSG_SLOT) {
            text_set(out, cap, "Cleared");
        } else if (ct == slot && cm == ZF_CLEAR_MSG_FAIL) {
            text_set(out, cap, "Failed");
        } else if (ct == slot && cm == ZF_CLEAR_MSG_NOMODEL) {
            text_set(out, cap, "No model");
        } else {
            text_set(out, cap, slot_registered(slot) ? "Registered" : "Empty");
        }
        break;
    }
    case CTL_VIEW: {
        uint32_t slot = slot_cmd();
        uint32_t vs = atomic_load_explicit(&g_face_view_state, memory_order_relaxed);
        if (!slot_registered(slot)) {
            text_set(out, cap, "Empty");
        } else if (!slot_has_image(slot)) {
            uint32_t ec = atomic_load_explicit(&g_img_enroll_diag[slot & 7u],
                                               memory_order_relaxed);
            uint32_t lc = atomic_load_explicit(&g_img_load_diag[slot & 7u],
                                               memory_order_relaxed);
            text_set(out, cap, "No image");
            if (ec != 0u) {
                text_append(out, cap, " E");
                text_u32(out, cap, ec);
            } else if (lc != 0u) {
                text_append(out, cap, " L");
                text_u32(out, cap, lc);
            }
        } else if (vs == 2u) {
            text_set(out, cap, "No view");
        } else {
            text_set(out, cap, "Open");
        }
        break;
    }
    case CTL_REID_DIAG: {
        uint32_t c = atomic_load_explicit(&g_reid_crops, memory_order_relaxed);
        uint32_t x = atomic_load_explicit(&g_reid_fallback, memory_order_relaxed);
        uint32_t f = atomic_load_explicit(&g_reid_align_fail, memory_order_relaxed);
        int32_t bq = atomic_load_explicit(&g_reid_best_q15, memory_order_relaxed);
        text_set(out, cap, "c");
        text_u32(out, cap, c);
        text_append(out, cap, " x");
        text_u32(out, cap, x);
        text_append(out, cap, " f");
        text_u32(out, cap, f);
        text_append(out, cap, " b");
        text_sim_pct(out, cap, bq);
        break;
    }
    case CTL_INJ_DIAG: {
        zf_bridge_inj_diag_t idg;
        zf_bridge_inj_status(zf_bridge_global(), &idg);
        text_set(out, cap, "k");
        if (idg.last_cmd == ZF_BR_INJ_UNSET) {
            text_append(out, cap, "-");
        } else {
            text_u32(out, cap, idg.last_cmd);
        }
        text_append(out, cap, "i");
        text_u32(out, cap, idg.attempts);
        text_append(out, cap, "r");
        if (idg.last_reason == ZF_BR_INJ_UNSET) {
            text_append(out, cap, "-");
        } else {
            text_u32(out, cap, idg.last_reason);
        }
        text_append(out, cap, "x");
        text_hex32(out, cap, idg.cmd_mask);
        text_append(out, cap, "h");
        text_u32(out, cap, idg.rej_head);
        text_append(out, cap, "s");
        text_u32(out, cap, idg.rej_src_cmd);
        break;
    }
    default:
        text_set(out, cap, "");
        break;
    }
}

typedef struct ui_cache_entry {
    uint32_t valid;
    uint32_t parent;
    uint32_t kind;
    uint32_t flags;
    uint32_t value;
    uint32_t option_count;
    char text[FX_UI_TEXT];
    char options[FX_UI_OPTIONS][FX_UI_OPTION_TEXT];
} ui_cache_entry_t;

static ui_cache_entry_t g_ui_cache[32];

static int ui_cache_slot(uint32_t id)
{
    if (id >= 1u && id <= 11u) {
        return (int)id;
    }
    if (id >= CTL_SLOT_CHOICE && id <= CTL_INJ_DIAG) {
        return 12 + (int)(id - CTL_SLOT_CHOICE);
    }
    return -1;
}

static int ui_put_control(uint32_t id, uint32_t parent, uint32_t kind, uint32_t flags,
                          const char *label, const char *text,
                          uint32_t value, uint32_t option_count,
                          const char *const *options)
{
    int ci = ui_cache_slot(id);
    ui_cache_entry_t *ce;
    FxUiControl c;
    FxResult r;
    uint32_t i;
    int same;

    if (ci < 0) {
        return 0;
    }
    ce = &g_ui_cache[ci];
    same = (ce->valid != 0u && ce->parent == parent && ce->kind == kind && ce->flags == flags &&
            ce->value == value && ce->option_count == option_count &&
            text_equal(ce->text, text ? text : ""));
    if (same && option_count > 0u) {
        for (i = 0u; i < option_count && i < FX_UI_OPTIONS; ++i) {
            if (!text_equal(ce->options[i], (options && options[i]) ? options[i] : "")) {
                same = 0;
                break;
            }
        }
    }
    if (same) {
        return 1;
    }
    bytes_zero(&c, sizeof(c));
    c.abi = FX_UI_CONTROL_ABI;
    c.bytes = (uint32_t)sizeof(c);
    c.id = id;
    c.parent = parent;
    c.kind = kind;
    c.flags = flags;
    c.value = value;
    c.option_count = option_count;
    text_set(c.label, (uint32_t)sizeof(c.label), label);
    text_set(c.text, (uint32_t)sizeof(c.text), text ? text : "");
    for (i = 0u; i < option_count && i < FX_UI_OPTIONS; ++i) {
        text_set(c.options[i], (uint32_t)sizeof(c.options[i]),
                 (options && options[i]) ? options[i] : "");
    }
    r = fx_native_ui_put(g_api, &c);
    if (r != FX_OK) {
        return 0;
    }
    ce->valid = 1u;
    ce->parent = parent;
    ce->kind = kind;
    ce->flags = flags;
    ce->value = value;
    ce->option_count = option_count;
    text_set(ce->text, (uint32_t)sizeof(ce->text), text ? text : "");
    for (i = 0u; i < FX_UI_OPTIONS; ++i) {
        text_set(ce->options[i], (uint32_t)sizeof(ce->options[i]),
                 (i < option_count && options && options[i]) ? options[i] : "");
    }
    return 1;
}

static void put_all_controls(void)
{
    char text[FX_UI_TEXT];
    char opt[FX_UI_OPTIONS][FX_UI_OPTION_TEXT];
    const char *optp[FX_UI_OPTIONS];
    uint32_t slot;
    uint32_t view_flags;
    int ok = 1;

    if (!g_api) {
        return;
    }
    /* PUT order fixes store index -> flat page slot (page_base + index + 1):
     * 1 root, 2..6, 9..11 root children, 101..105 Priority slot page children. */
    build_root_text(text, (uint32_t)sizeof(text));
    ok = ok && ui_put_control(CTL_ROOT, 0u, FX_UI_PAGE,
                              FX_UI_ROOT | FX_UI_VISIBLE | FX_UI_ENABLED,
                              "Face Priority", text, 0u, 0u, NULL);
    optp[0] = k_mode_option_names[0];
    optp[1] = k_mode_option_names[1];
    optp[2] = k_mode_option_names[2];
    optp[3] = k_mode_option_names[3];
    ok = ok && ui_put_control(CTL_MODE, CTL_ROOT, FX_UI_CHOICE,
                              FX_UI_VISIBLE | FX_UI_ENABLED, "Mode", "",
                              faceprio_mode_to_choice(g_cfg.mode), 4u, optp);
    build_row_text(CTL_BLUEBOX, text, (uint32_t)sizeof(text));
    ok = ok && ui_put_control(CTL_BLUEBOX, CTL_ROOT, FX_UI_ACTION,
                              FX_UI_VISIBLE | FX_UI_ENABLED, "Blue box", text, 0u, 0u, NULL);
    build_row_text(CTL_SENS, text, (uint32_t)sizeof(text));
    ok = ok && ui_put_control(CTL_SENS, CTL_ROOT, FX_UI_ACTION,
                              FX_UI_VISIBLE | FX_UI_ENABLED, "Sensitivity", text, 0u, 0u, NULL);
    build_row_text(CTL_REGISTERED, text, (uint32_t)sizeof(text));
    ok = ok && ui_put_control(CTL_REGISTERED, CTL_ROOT, FX_UI_ACTION,
                              FX_UI_VISIBLE | FX_UI_ENABLED, "Registered faces", text, 0u, 0u, NULL);
    build_row_text(CTL_SLOT, text, (uint32_t)sizeof(text));
    ok = ok && ui_put_control(CTL_SLOT, CTL_ROOT, FX_UI_PAGE,
                              FX_UI_VISIBLE | FX_UI_ENABLED, "Priority slot", text, 0u, 0u, NULL);
    build_row_text(CTL_CLEARALL, text, (uint32_t)sizeof(text));
    ok = ok && ui_put_control(CTL_CLEARALL, CTL_ROOT, FX_UI_ACTION,
                              FX_UI_VISIBLE | FX_UI_ENABLED, "Clear all faces", text, 0u, 0u, NULL);
    build_row_text(CTL_MODELS, text, (uint32_t)sizeof(text));
    ok = ok && ui_put_control(CTL_MODELS, CTL_ROOT, FX_UI_ACTION,
                              FX_UI_VISIBLE | FX_UI_ENABLED, "Models", text, 0u, 0u, NULL);
    build_row_text(CTL_BRIDGE, text, (uint32_t)sizeof(text));
    ok = ok && ui_put_control(CTL_BRIDGE, CTL_ROOT, FX_UI_ACTION,
                              FX_UI_VISIBLE | FX_UI_ENABLED, "Firmware bridge", text, 0u, 0u, NULL);

    for (slot = 0u; slot < ZF_FG_SLOTS; ++slot) {
        build_slot_option(slot, opt[slot], (uint32_t)sizeof(opt[slot]));
        optp[slot] = opt[slot];
    }
    ok = ok && ui_put_control(CTL_SLOT_CHOICE, CTL_SLOT, FX_UI_CHOICE,
                              FX_UI_VISIBLE | FX_UI_ENABLED, "Choose slot", "",
                              slot_cmd(), (uint32_t)ZF_FG_SLOTS, optp);
    build_row_text(CTL_SELECT, text, (uint32_t)sizeof(text));
    ok = ok && ui_put_control(CTL_SELECT, CTL_SLOT, FX_UI_ACTION,
                              FX_UI_VISIBLE | FX_UI_ENABLED, "Select slot", text, 0u, 0u, NULL);
    build_row_text(CTL_ENROLL, text, (uint32_t)sizeof(text));
    ok = ok && ui_put_control(CTL_ENROLL, CTL_SLOT, FX_UI_ACTION,
                              FX_UI_VISIBLE | FX_UI_ENABLED, "Face registration", text, 0u, 0u, NULL);
    build_row_text(CTL_CLEAR, text, (uint32_t)sizeof(text));
    ok = ok && ui_put_control(CTL_CLEAR, CTL_SLOT, FX_UI_ACTION,
                              FX_UI_VISIBLE | FX_UI_ENABLED, "Clear face", text, 0u, 0u, NULL);
    view_flags = FX_UI_VISIBLE | (slot_has_image(slot_cmd()) ? FX_UI_ENABLED : 0u);
    build_row_text(CTL_VIEW, text, (uint32_t)sizeof(text));
    ok = ok && ui_put_control(CTL_VIEW, CTL_SLOT, FX_UI_PAGE, view_flags,
                              "View face", text, 0u, 0u, NULL);
    build_row_text(CTL_REID_DIAG, text, (uint32_t)sizeof(text));
    ok = ok && ui_put_control(CTL_REID_DIAG, CTL_SLOT, FX_UI_ACTION,
                              FX_UI_VISIBLE | FX_UI_ENABLED, "REID diag", text, 0u, 0u, NULL);
    build_row_text(CTL_INJ_DIAG, text, (uint32_t)sizeof(text));
    ok = ok && ui_put_control(CTL_INJ_DIAG, CTL_SLOT, FX_UI_ACTION,
                              FX_UI_VISIBLE | FX_UI_ENABLED, "INJ diag", text, 0u, 0u, NULL);

    atomic_store_explicit(&g_ui_dirty, ok ? 0u : 1u, memory_order_release);
}

static void handle_ui_event(const FxUiEvent *e)
{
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
    switch (e->control) {
    case CTL_MODE:
        if (change && e->value <= 3u) {
            g_cfg.mode = faceprio_mode_from_choice(e->value);
            changed = 1;
        }
        break;
    case CTL_BLUEBOX:
        if (change && e->value <= 1u) {
            g_cfg.blue_box_on = (uint8_t)e->value;
            changed = 1;
        } else if (activate) {
            g_cfg.blue_box_on = g_cfg.blue_box_on ? 0u : 1u;
            changed = 1;
        }
        break;
    case CTL_SENS:
        if (change && e->value < Z8_FP_SENS_COUNT) {
            g_cfg.sensitivity = (uint8_t)e->value;
            changed = 1;
        } else if (activate) {
            g_cfg.sensitivity = (uint8_t)((g_cfg.sensitivity + 1u) % Z8_FP_SENS_COUNT);
            changed = 1;
        }
        break;
    case CTL_SLOT_CHOICE:
        if (change && e->value < ZF_FG_SLOTS) {
            atomic_store_explicit(&g_cmd_slot, e->value & 7u, memory_order_release);
            atomic_store_explicit(&g_cmd_slot_user, 1u, memory_order_release);
            atomic_store_explicit(&g_clear_msg, ZF_CLEAR_MSG_NONE, memory_order_release);
            atomic_store_explicit(&g_clear_msg_target, 0xFFFFFFFFu, memory_order_release);
        }
        break;
    case CTL_SELECT:
        if (activate) {
            uint32_t slot = slot_cmd();
            atomic_store_explicit(&g_slot, slot, memory_order_release);
            atomic_store_explicit(&g_slot_save_req, 1u, memory_order_release);
            atomic_store_explicit(&g_clear_msg, ZF_CLEAR_MSG_NONE, memory_order_release);
        }
        break;
    case CTL_ENROLL:
        if (activate) {
            uint32_t slot = slot_cmd();
            uint32_t arm = atomic_load_explicit(&g_enroll_arm, memory_order_acquire);
            uint32_t cur = atomic_load_explicit(&g_enroll_slot, memory_order_relaxed) & 7u;
            atomic_store_explicit(&g_clear_msg, ZF_CLEAR_MSG_NONE, memory_order_release);
            if (arm != 0u && cur == slot) {
                /* Second click on the armed slot cancels the one-shot. */
                atomic_store_explicit(&g_enroll_arm, 0u, memory_order_release);
                atomic_store_explicit(&g_enroll_status, ZF_ENROLL_IDLE, memory_order_release);
            } else if (arm != 0u) {
                /* Switch the armed target to this slot. */
                atomic_store_explicit(&g_enroll_slot, slot, memory_order_release);
                atomic_store_explicit(&g_enroll_status, ZF_ENROLL_READY, memory_order_release);
            } else {
                uint32_t a1a = atomic_load_explicit(&g_a1a_state, memory_order_acquire);
                uint32_t l5 = atomic_load_explicit(&g_land5_state, memory_order_acquire);
                uint32_t gs = atomic_load_explicit(&g_gal_state, memory_order_acquire);
                atomic_store_explicit(&g_enroll_slot, slot, memory_order_release);
                if (a1a != 2u || l5 != 2u) {
                    atomic_store_explicit(&g_enroll_status, ZF_ENROLL_NOMODEL, memory_order_release);
                    atomic_store_explicit(&g_asset_reload_req, 1u, memory_order_release);
                } else if (gs == ZF_GAL_OLD) {
                    atomic_store_explicit(&g_enroll_status, ZF_ENROLL_BADGAL, memory_order_release);
                } else {
                    atomic_store_explicit(&g_enroll_status, ZF_ENROLL_READY, memory_order_release);
                    atomic_store_explicit(&g_enroll_arm, 1u, memory_order_release);
                }
            }
        }
        break;
    case CTL_CLEAR:
        if (activate) {
            uint32_t slot = slot_cmd();
            uint32_t a1a = atomic_load_explicit(&g_a1a_state, memory_order_acquire);
            uint32_t l5 = atomic_load_explicit(&g_land5_state, memory_order_acquire);
            atomic_store_explicit(&g_clear_msg_target, slot, memory_order_release);
            if (a1a != 2u || l5 != 2u) {
                atomic_store_explicit(&g_clear_msg, ZF_CLEAR_MSG_NOMODEL, memory_order_release);
            } else {
                if (atomic_load_explicit(&g_enroll_arm, memory_order_acquire) != 0u) {
                    atomic_store_explicit(&g_enroll_arm, 0u, memory_order_release);
                    atomic_store_explicit(&g_enroll_status, ZF_ENROLL_IDLE, memory_order_release);
                }
                atomic_store_explicit(&g_clear_msg, ZF_CLEAR_MSG_NONE, memory_order_release);
                atomic_store_explicit(&g_clear_slot, slot, memory_order_release);
                atomic_store_explicit(&g_clear_req, 1u, memory_order_release);
            }
        }
        break;
    case CTL_CLEARALL:
        if (activate) {
            uint32_t a1a = atomic_load_explicit(&g_a1a_state, memory_order_acquire);
            uint32_t l5 = atomic_load_explicit(&g_land5_state, memory_order_acquire);
            atomic_store_explicit(&g_clear_msg_target, 0xFFFFFFFFu, memory_order_release);
            if (a1a != 2u || l5 != 2u) {
                atomic_store_explicit(&g_clear_msg, ZF_CLEAR_MSG_NOMODEL, memory_order_release);
            } else {
                if (atomic_load_explicit(&g_enroll_arm, memory_order_acquire) != 0u) {
                    atomic_store_explicit(&g_enroll_arm, 0u, memory_order_release);
                    atomic_store_explicit(&g_enroll_status, ZF_ENROLL_IDLE, memory_order_release);
                }
                atomic_store_explicit(&g_clear_msg, ZF_CLEAR_MSG_NONE, memory_order_release);
                atomic_store_explicit(&g_clear_req, 2u, memory_order_release);
            }
        }
        break;
    case CTL_REGISTERED:
    case CTL_MODELS:
    case CTL_BRIDGE:
    case CTL_REID_DIAG:
    case CTL_INJ_DIAG:
    default:
        break;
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
static uint32_t g_last_bridge_poll = 0xFFFFFFFFu;

typedef struct reid_ui_sig {
    uint32_t ticks;
    uint32_t matches;
    uint32_t frame_ok;
    uint32_t frame_err;
    uint32_t started;
    uint32_t ready;
    uint32_t ioerr;
    uint32_t a1a;
    uint32_t l5;
    uint32_t gal;
    uint32_t registered;
    uint32_t slot_mask;
    uint32_t slot;
    uint32_t enroll_arm;
    uint32_t enroll_slot;
    uint32_t enroll_status;
    uint32_t clear_slot;
    uint32_t clear_msg;
    uint32_t clear_msg_target;
    uint32_t face_img_mask;
    uint32_t face_img_seq;
    uint32_t cmd_slot;
    uint32_t cmd_slot_user;
    uint32_t saved;
    uint32_t model_load_ms;
    uint32_t model_load_done;
    uint32_t installed;
    uint32_t applied;
    uint32_t why;
    uint32_t sel_calls;
    uint32_t sel_why;
    int32_t sel_gid;
    uint32_t sel_tstate;
    uint32_t sel_sl_count;
    int32_t sel_age;
    uint32_t sel_manual;
    uint32_t sel_caller;
    uint32_t reid_crops;
    uint32_t reid_fallback;
    uint32_t reid_align_fail;
    int32_t reid_best_q15;
    int32_t last_rc;
    int32_t last_frame_rc;
    uint32_t inj_attempts;
    uint32_t inj_last_cmd;
    uint32_t inj_last_reason;
    uint32_t inj_rej_head;
    uint32_t inj_rej_src_cmd;
    uint32_t inj_cmd_mask;
} reid_ui_sig_t;

static int reid_ui_sig_changed(void)
{
    static reid_ui_sig_t last;
    static int have_last = 0;
    reid_ui_sig_t cur;

    bytes_zero(&cur, sizeof(cur));
    cur.ticks = atomic_load_explicit(&g_reid_ticks, memory_order_relaxed);
    cur.matches = atomic_load_explicit(&g_reid_matches, memory_order_relaxed);
    cur.frame_ok = atomic_load_explicit(&g_reid_frame_ok, memory_order_relaxed);
    cur.frame_err = atomic_load_explicit(&g_reid_frame_err, memory_order_relaxed);
    cur.started = atomic_load_explicit(&g_reid_task_started, memory_order_acquire);
    cur.ready = atomic_load_explicit(&g_reid_assets_ok, memory_order_acquire);
    cur.ioerr = atomic_load_explicit(&g_reid_io_err, memory_order_relaxed);
    cur.a1a = atomic_load_explicit(&g_a1a_state, memory_order_relaxed);
    cur.l5 = atomic_load_explicit(&g_land5_state, memory_order_relaxed);
    cur.gal = atomic_load_explicit(&g_gal_state, memory_order_relaxed);
    cur.registered = atomic_load_explicit(&g_registered, memory_order_relaxed);
    cur.slot_mask = atomic_load_explicit(&g_slot_mask, memory_order_relaxed);
    cur.slot = atomic_load_explicit(&g_slot, memory_order_relaxed);
    cur.enroll_arm = atomic_load_explicit(&g_enroll_arm, memory_order_relaxed);
    cur.enroll_slot = atomic_load_explicit(&g_enroll_slot, memory_order_relaxed);
    cur.enroll_status = atomic_load_explicit(&g_enroll_status, memory_order_relaxed);
    cur.clear_slot = atomic_load_explicit(&g_clear_slot, memory_order_relaxed);
    cur.clear_msg = atomic_load_explicit(&g_clear_msg, memory_order_relaxed);
    cur.clear_msg_target = atomic_load_explicit(&g_clear_msg_target, memory_order_relaxed);
    cur.face_img_mask = atomic_load_explicit(&g_face_img_mask, memory_order_relaxed);
    cur.face_img_seq = atomic_load_explicit(&g_face_img_seq, memory_order_relaxed);
    cur.cmd_slot = atomic_load_explicit(&g_cmd_slot, memory_order_relaxed);
    cur.cmd_slot_user = atomic_load_explicit(&g_cmd_slot_user, memory_order_relaxed);
    cur.saved = atomic_load_explicit(&g_enroll_saved, memory_order_relaxed);
    cur.model_load_ms = atomic_load_explicit(&g_model_load_ms, memory_order_relaxed);
    cur.model_load_done = atomic_load_explicit(&g_model_load_done, memory_order_relaxed);
    {
        uint32_t inst = 0u, why = 0u, applied = 0u;
        uint32_t ps = 0u;
        zf_bridge_status(&inst, &ps, &why, NULL, &applied, NULL);
        cur.installed = inst;
        cur.applied = applied;
        cur.why = why;
    }
    {
        zf_bridge_select_diag_t sd;
        zf_bridge_select_status(zf_bridge_global(), &sd);
        cur.sel_calls = sd.calls;
        cur.sel_why = sd.why;
        cur.sel_gid = sd.gid;
        cur.sel_tstate = sd.target_state;
        cur.sel_sl_count = sd.sl_count;
        cur.sel_age = sd.age;
        cur.sel_manual = sd.manual_flags;
        cur.sel_caller = sd.caller_tag;
    }
    {
        zf_bridge_inj_diag_t idg;
        zf_bridge_inj_status(zf_bridge_global(), &idg);
        cur.inj_attempts = idg.attempts;
        cur.inj_last_cmd = idg.last_cmd;
        cur.inj_last_reason = idg.last_reason;
        cur.inj_rej_head = idg.rej_head;
        cur.inj_rej_src_cmd = idg.rej_src_cmd;
        cur.inj_cmd_mask = idg.cmd_mask;
    }
    cur.reid_crops = atomic_load_explicit(&g_reid_crops, memory_order_relaxed);
    cur.reid_fallback = atomic_load_explicit(&g_reid_fallback, memory_order_relaxed);
    cur.reid_align_fail = atomic_load_explicit(&g_reid_align_fail, memory_order_relaxed);
    cur.reid_best_q15 = atomic_load_explicit(&g_reid_best_q15, memory_order_relaxed);
    cur.last_rc = atomic_load_explicit(&g_reid_last_rc, memory_order_relaxed);
    cur.last_frame_rc = atomic_load_explicit(&g_reid_last_frame_rc, memory_order_relaxed);
    if (have_last && memcmp(&cur, &last, sizeof(cur)) == 0) {
        return 0;
    }
    last = cur;
    have_last = 1;
    return 1;
}

static int ui_read_focus_control(uint32_t *control_out)
{
    const uint64_t args[4] = {FX_UI_FOCUS, 0u, 0u, 0u};
    FxServiceReply rep;
    FxUiFocus focus;
    FxResult r;

    if (!g_api || !control_out) {
        return 0;
    }
    bytes_zero(&rep, sizeof(rep));
    r = fx_native_request(g_api, FX_S_UI, args, NULL, 0u, &rep);
    if (r != FX_OK || rep.bytes < sizeof(focus)) {
        return 0;
    }
    bytes_zero(&focus, sizeof(focus));
    memcpy(&focus, rep.data, sizeof(focus));
    *control_out = focus.control;
    return 1;
}

/* View face is one nested page (control id CTL_VIEW); it shows the image of
 * the slot currently targeted by the Priority slot page (slot_cmd()). */
static int view_focus_slot(uint32_t focus, uint32_t *slot_out)
{
    if (focus == CTL_VIEW) {
        if (slot_out) {
            *slot_out = slot_cmd();
        }
        return 1;
    }
    return 0;
}

/* Show the slot thumbnail only while the matching View face page is the current
 * focused page (FX_UI_FOCUS control == page id). The core validates the page
 * again on submit; leaving the page or losing the image hides the layer. */
static void update_face_view(void)
{
    static uint32_t shown_page = 0u;
    static uint32_t shown_seq = 0u;
    static uint32_t probe = 0u;
    static uint32_t cooldown = 0u;
    uint32_t focus = 0u;
    uint32_t slot = 0u;
    int want = 0;

    if (cooldown > 0u) {
        --cooldown;
    }
    if (ui_read_focus_control(&focus) && view_focus_slot(focus, &slot)) {
        uint32_t bit = 1u << slot;
        uint32_t gmask = atomic_load_explicit(&g_slot_mask, memory_order_acquire);
        uint32_t imask = atomic_load_explicit(&g_face_img_mask, memory_order_acquire);
        if ((gmask & bit) != 0u && (imask & bit) != 0u) {
            want = 1;
        }
    }
    if (!want) {
        if (shown_page != 0u) {
            if (zf_face_view_hide()) {
                shown_page = 0u;
                probe = 0u;
            }
        }
        return;
    }
    {
        uint32_t seq = atomic_load_explicit(&g_face_img_seq, memory_order_acquire);
        uint32_t prev_state = atomic_load_explicit(&g_face_view_state, memory_order_relaxed);
        int need = 0;

        if (shown_page != focus || shown_seq != seq) {
            if (shown_page != 0u && shown_page != focus) {
                if (!zf_face_view_hide()) {
                    cooldown = 20u;
                    return;
                }
                shown_page = 0u;
            }
            if (cooldown == 0u) {
                need = 1;
            }
        } else if (++probe >= 5u) {
            probe = 0u;
            if (zf_face_view_alive() != 1) {
                need = 1;
            }
        }
        if (!need) {
            return;
        }
        if (!zf_face_view_open(g_api)) {
            if (prev_state != 2u) {
                atomic_store_explicit(&g_face_view_state, 2u, memory_order_release);
                atomic_store_explicit(&g_ui_dirty, 1u, memory_order_release);
            }
            cooldown = 20u;
            return;
        }
        {
            int r = zf_face_view_show(focus, g_face_img[slot].pixels);
            if (r == ZF_FACE_VIEW_OK) {
                shown_page = focus;
                shown_seq = seq;
                probe = 0u;
                cooldown = 0u;
                if (prev_state != 1u) {
                    atomic_store_explicit(&g_face_view_state, 1u, memory_order_release);
                    atomic_store_explicit(&g_ui_dirty, 1u, memory_order_release);
                }
            } else if (r == ZF_FACE_VIEW_RETRY) {
                /* FX_BUSY / FX_STATE: page transition not complete; retry next tick. */
            } else {
                if (prev_state != 2u) {
                    atomic_store_explicit(&g_face_view_state, 2u, memory_order_release);
                    atomic_store_explicit(&g_ui_dirty, 1u, memory_order_release);
                }
                cooldown = 20u;
            }
        }
    }
}

static void reset_reid_diag(void)
{
    atomic_store_explicit(&g_reid_ticks, 0u, memory_order_relaxed);
    atomic_store_explicit(&g_reid_matches, 0u, memory_order_relaxed);
    atomic_store_explicit(&g_reid_last_rc, 0, memory_order_relaxed);
    atomic_store_explicit(&g_reid_frame_ok, 0u, memory_order_relaxed);
    atomic_store_explicit(&g_reid_frame_err, 0u, memory_order_relaxed);
    atomic_store_explicit(&g_reid_last_frame_rc, 0, memory_order_relaxed);
    atomic_store_explicit(&g_reid_io_err, 0u, memory_order_relaxed);
    atomic_store_explicit(&g_reid_crops, 0u, memory_order_relaxed);
    atomic_store_explicit(&g_reid_fallback, 0u, memory_order_relaxed);
    atomic_store_explicit(&g_reid_align_fail, 0u, memory_order_relaxed);
    atomic_store_explicit(&g_reid_best_q15, -32768, memory_order_relaxed);
}

static void ui_task_main(void *arg)
{
    uint32_t tick = 0u;
    uint32_t cfg_attempts = 0u;
    uint32_t last_mode = 0xFFFFFFFFu;
    int cfg_done = 0;
    (void)arg;

    (void)g_task_delay(300u);
    for (;;) {
        if (!atomic_load_explicit(&g_stopping, memory_order_acquire)) {
            ++tick;
            if (tick >= 50u && !cfg_done) {
                if (atomic_load_explicit(&g_user_changed, memory_order_acquire)) {
                    cfg_done = 1;
                } else if (load_cfg_from_card() == 0) {
                    cfg_done = 1;
                } else {
                    ++cfg_attempts;
                    if (cfg_attempts >= 8u) {
                        faceprio_cfg_default(&g_cfg);
                        cfg_done = 1;
                        atomic_store_explicit(&g_ui_dirty, 1u, memory_order_release);
                    }
                }
            }
            if (cfg_done) {
                atomic_store_explicit(&g_cfg_ready, 1u, memory_order_release);
            }
            if (g_cfg.mode != last_mode) {
                last_mode = (uint32_t)g_cfg.mode;
                reset_reid_diag();
            }
            zf_bridge_set_mode(g_cfg.mode);
            atomic_store_explicit(&g_sens, (uint32_t)g_cfg.sensitivity, memory_order_release);
            atomic_store_explicit(&g_blue_box, g_cfg.blue_box_on ? 1u : 0u, memory_order_release);
            {
                uint32_t br = zf_bridge_poll();
                if (br != g_last_bridge_poll) {
                    g_last_bridge_poll = br;
                    atomic_store_explicit(&g_ui_dirty, 1u, memory_order_release);
                }
            }
            if (reid_ui_sig_changed()) {
                atomic_store_explicit(&g_ui_dirty, 1u, memory_order_release);
            }
            if (atomic_load_explicit(&g_ui_dirty, memory_order_acquire)) {
                put_all_controls();
            }
            poll_ui_events();
            if (atomic_load_explicit(&g_ui_dirty, memory_order_acquire)) {
                put_all_controls();
            }
            update_face_view();
        }
        (void)g_task_delay(100u);
    }
}

static void reid_task_main(void *arg)
{
    zf_bridge_ctx_t *ctx = zf_bridge_global();
    uint32_t last_fid = 0u;
    (void)arg;

    (void)g_task_delay(300u);
    if (!zf_frame_io_open(g_api)) {
        atomic_store_explicit(&g_reid_io_err, 1u, memory_order_release);
    }
    /* Wait for the UI task's one-time config card read (~5.2 s after boot) so
     * card I/O is never concurrent between tasks; then probe face assets and
     * retry 8x on card I/O errors (missing files are a valid result). */
    {
        uint32_t attempts = 0u;
        uint32_t waited = 0u;
        while (!atomic_load_explicit(&g_cfg_ready, memory_order_acquire) &&
               waited < 120u && !atomic_load_explicit(&g_stopping, memory_order_acquire)) {
            (void)g_task_delay(100u);
            ++waited;
        }
        while (load_face_assets() != 0 && attempts < 8u &&
               !atomic_load_explicit(&g_stopping, memory_order_acquire)) {
            ++attempts;
            (void)g_task_delay(500u);
        }
    }
    for (;;) {
        uintptr_t dbp;
        uint32_t fid;
        uint32_t mode;
        uint32_t arm;
        uint32_t wait_ms = ZF_REID_IDLE_PERIOD_MS;
        int did_work = 0;
        zf_face_worker_stats_t ws;

        if (atomic_load_explicit(&g_stopping, memory_order_acquire)) {
            zf_bridge_reid_clear(ctx);
            last_fid = 0u;
            (void)g_task_delay(ZF_REID_IDLE_PERIOD_MS);
            continue;
        }

        if (atomic_exchange_explicit(&g_asset_reload_req, 0u, memory_order_acq_rel) != 0u) {
            (void)load_face_assets();
            last_fid = 0u;
            did_work = 1;
        }

        /* Persist the selected (priority) slot into the gallery header when the
         * user picks a slot via Select slot (only for a compatible gallery). */
        if (atomic_exchange_explicit(&g_slot_save_req, 0u, memory_order_acq_rel) != 0u) {
            if (atomic_load_explicit(&g_gal_state, memory_order_acquire) == ZF_GAL_OK) {
                uint32_t sel = atomic_load_explicit(&g_slot, memory_order_relaxed) & 7u;
                if (save_gallery_to_card(sel)) {
                    publish_gallery_state(ZF_GAL_OK);
                }
            }
            did_work = 1;
        }

        /* Clear one slot (g_clear_req == 1 -> g_clear_slot) or all slots
         * (== 2); valid also while Mode == Off or gallery OLD. */
        {
            uint32_t creq = atomic_exchange_explicit(&g_clear_req, 0u, memory_order_acq_rel);
            if (creq != 0u) {
                uint32_t sel = atomic_load_explicit(&g_slot, memory_order_relaxed) & 7u;
                uint32_t target = (creq == 1u)
                    ? (atomic_load_explicit(&g_clear_slot, memory_order_relaxed) & 7u)
                    : sel;
                uint32_t a1a = atomic_load_explicit(&g_a1a_state, memory_order_acquire);
                uint32_t l5 = atomic_load_explicit(&g_land5_state, memory_order_acquire);
                if (a1a != 2u || l5 != 2u) {
                    atomic_store_explicit(&g_clear_msg, ZF_CLEAR_MSG_NOMODEL, memory_order_release);
                } else {
                    uint32_t a1afp = g_a1a_model.model_fingerprint;
                    uint32_t l5fp = g_land5_model.model_fingerprint;
                    uint32_t prev_state = atomic_load_explicit(&g_gal_state, memory_order_acquire);
                    int ok = 0;
                    memcpy(&g_gallery_prev, &g_gallery, sizeof(g_gallery));
                    if (creq == 1u) {
                        if (prev_state == ZF_GAL_OK &&
                            zf_fg_clear_slot(&g_gallery, target, a1afp, l5fp) &&
                            save_gallery_to_card(sel)) {
                            ok = 1;
                            publish_gallery_state(ZF_GAL_OK);
                            face_img_clear_slot(target);
                            atomic_store_explicit(&g_clear_msg, ZF_CLEAR_MSG_SLOT, memory_order_release);
                        }
                    } else {
                        if (zf_fg_clear_all(&g_gallery, a1afp, l5fp, sel) &&
                            save_gallery_to_card(sel)) {
                            ok = 1;
                            publish_gallery_state(ZF_GAL_OK);
                            face_img_clear_all();
                            atomic_store_explicit(&g_clear_msg, ZF_CLEAR_MSG_ALL, memory_order_release);
                        }
                    }
                    if (!ok) {
                        memcpy(&g_gallery, &g_gallery_prev, sizeof(g_gallery));
                        publish_gallery_state(prev_state);
                        atomic_store_explicit(&g_clear_msg, ZF_CLEAR_MSG_FAIL, memory_order_release);
                    }
                    zf_bridge_reid_clear(ctx);
                    last_fid = 0u;
                }
                atomic_store_explicit(&g_ui_dirty, 1u, memory_order_release);
                did_work = 1;
            }
        }

        /* One-shot enrollment into the selected slot (works in any Mode as long
         * as the SubjectDb pointer + live view frame are available). */
        arm = atomic_load_explicit(&g_enroll_arm, memory_order_acquire);
        if (arm != 0u) {
            uint32_t a1a = atomic_load_explicit(&g_a1a_state, memory_order_acquire);
            uint32_t l5 = atomic_load_explicit(&g_land5_state, memory_order_acquire);
            uint32_t gs = atomic_load_explicit(&g_gal_state, memory_order_acquire);
            if (a1a != 2u || l5 != 2u) {
                atomic_store_explicit(&g_enroll_arm, 0u, memory_order_release);
                atomic_store_explicit(&g_enroll_status, ZF_ENROLL_NOMODEL, memory_order_release);
                atomic_store_explicit(&g_ui_dirty, 1u, memory_order_release);
            } else if (gs == ZF_GAL_OLD) {
                atomic_store_explicit(&g_enroll_arm, 0u, memory_order_release);
                atomic_store_explicit(&g_enroll_status, ZF_ENROLL_BADGAL, memory_order_release);
                atomic_store_explicit(&g_ui_dirty, 1u, memory_order_release);
            } else {
                dbp = atomic_load_explicit(&ctx->db_ptr, memory_order_acquire);
                if (zf_bridge_sanitize_db_ptr((uint64_t)dbp) != 0u) {
                    fid = *(volatile const uint32_t *)(dbp + ZF_BR_DB_FRAME_ID_OFF);
                    if (fid != 0u) {
                        zf_disp_frame_view_t view;
                        int frc = zf_frame_io_sample(&view);
                        if (frc == ZF_DISP_OK) {
                            int8_t embed[64];
                            int32_t bw = 0;
                            int32_t bh = 0;
                            int32_t gid = -1;
                            zf_face_cand_t cand;
                            int erc = zf_face_enroll_capture_ex((const z8_subject_db_t *)dbp,
                                                                &view.frame,
                                                                ZF_REID_CV_FRAME_W, ZF_REID_CV_FRAME_H,
                                                                &g_a1a_model, &g_land5_model,
                                                                g_reid_ws, sizeof(g_reid_ws),
                                                                ZF_REID_USE_NEON, embed,
                                                                &bw, &bh, &gid, &cand);
                            if (erc == ZF_FACE_CAP_OK) {
                                uint32_t slot = atomic_load_explicit(&g_enroll_slot, memory_order_relaxed) & 7u;
                                uint32_t sel = atomic_load_explicit(&g_slot, memory_order_relaxed) & 7u;
                                uint32_t a1afp = g_a1a_model.model_fingerprint;
                                uint32_t l5fp = g_land5_model.model_fingerprint;
                                uint32_t prev_state = atomic_load_explicit(&g_gal_state, memory_order_acquire);
                                int img_built;
                                /* Build the thumbnail NOW from the exact frame + candidate
                                 * box that produced the embedding, before gallery card I/O.
                                 * (v2.12 re-checked SubjectDb.frame_id after the gallery save;
                                 * frame_id advances at ~30 fps during the ~100 chunked card
                                 * ops, so the sidecar was almost never written.) */
                                img_built = zf_face_img_build_from_nv12(&g_img_new, slot,
                                                                        &view.frame, cand.x0,
                                                                        cand.y0, cand.x1, cand.y1);
                                memcpy(&g_gallery_prev, &g_gallery, sizeof(g_gallery));
                                if (prev_state != ZF_GAL_OK) {
                                    zf_fg_init_empty(&g_gallery, a1afp, l5fp, sel);
                                }
                                if (zf_fg_enroll(&g_gallery, slot, embed, a1afp, l5fp) &&
                                    save_gallery_to_card(sel)) {
                                    publish_gallery_state(ZF_GAL_OK);
                                    atomic_store_explicit(&g_enroll_status, ZF_ENROLL_SAVED,
                                                          memory_order_release);
                                    atomic_store_explicit(&g_enroll_arm, 0u, memory_order_release);
                                    atomic_fetch_add_explicit(&g_enroll_saved, 1u, memory_order_relaxed);
                                    /* Preview sidecar: g_img_new was packed from the exact
                                     * frame + candidate box of this capture, before the gallery
                                     * card I/O. Persist it only when the gallery save succeeded;
                                     * failures keep the enrollment valid and set a diagnostic
                                     * code shown as "No image E<n>". */
                                    {
                                        char path[32];
                                        uint32_t img_err = 0u;
                                        atomic_fetch_and_explicit(&g_face_img_mask, ~(1u << slot),
                                                                  memory_order_release);
                                        if (!img_built) {
                                            img_err = 1u;
                                        } else {
                                            face_img_path(slot, path);
                                            if (!card_write_exact(path, &g_img_new,
                                                                  (uint32_t)sizeof(g_img_new))) {
                                                img_err = 2u;
                                            } else if (card_read_exact(path, &g_face_img_tmp,
                                                                       (uint32_t)sizeof(g_face_img_tmp)) != 0) {
                                                img_err = 3u;
                                            } else if (!bytes_equal(&g_face_img_tmp, &g_img_new,
                                                                    sizeof(g_img_new))) {
                                                img_err = 4u;
                                            } else {
                                                memcpy(&g_face_img[slot], &g_face_img_tmp,
                                                       sizeof(g_face_img_tmp));
                                                atomic_store_explicit(&g_img_enroll_diag[slot], 0u,
                                                                      memory_order_release);
                                                atomic_store_explicit(&g_img_load_diag[slot], 0u,
                                                                      memory_order_release);
                                                atomic_fetch_or_explicit(&g_face_img_mask, 1u << slot,
                                                                         memory_order_release);
                                            }
                                        }
                                        if (img_err != 0u) {
                                            atomic_store_explicit(&g_img_enroll_diag[slot], img_err,
                                                                  memory_order_release);
                                        }
                                        atomic_fetch_add_explicit(&g_face_img_seq, 1u,
                                                                  memory_order_release);
                                    }
                                } else {
                                    memcpy(&g_gallery, &g_gallery_prev, sizeof(g_gallery));
                                    publish_gallery_state(prev_state);
                                    atomic_store_explicit(&g_enroll_status, ZF_ENROLL_NOCARD,
                                                          memory_order_release);
                                    atomic_store_explicit(&g_enroll_arm, 0u, memory_order_release);
                                }
                                zf_bridge_reid_clear(ctx);
                                last_fid = 0u;
                                atomic_store_explicit(&g_ui_dirty, 1u, memory_order_release);
                            }
                        }
                    }
                }
                if (atomic_load_explicit(&g_enroll_arm, memory_order_acquire) != 0u) {
                    atomic_store_explicit(&g_enroll_status, ZF_ENROLL_READY, memory_order_release);
                }
                did_work = 1;
            }
        }

        mode = atomic_load_explicit(&ctx->mode, memory_order_acquire);
        if (mode == (uint32_t)Z8_FP_MODE_REID) {
            wait_ms = ZF_REID_TASK_PERIOD_MS;
        }
        if (!did_work && mode == (uint32_t)Z8_FP_MODE_REID &&
            atomic_load_explicit(&g_reid_assets_ok, memory_order_acquire) != 0u) {
            dbp = atomic_load_explicit(&ctx->db_ptr, memory_order_acquire);
            if (zf_bridge_sanitize_db_ptr((uint64_t)dbp) == 0u) {
                zf_bridge_reid_clear(ctx);
                last_fid = 0u;
            } else {
                fid = *(volatile const uint32_t *)(dbp + ZF_BR_DB_FRAME_ID_OFF);
                if (fid == 0u) {
                    zf_bridge_reid_clear(ctx);
                    last_fid = 0u;
                } else if (fid != last_fid) {
                    zf_disp_frame_view_t view;
                    int frc = zf_frame_io_sample(&view);
                    if (frc != ZF_DISP_OK) {
                        atomic_store_explicit(&g_reid_last_frame_rc, frc, memory_order_relaxed);
                        atomic_fetch_add_explicit(&g_reid_frame_err, 1u, memory_order_relaxed);
                        atomic_store_explicit(&g_reid_io_err,
                                              (frc == ZF_DISP_IO_ERROR) ? 1u : 0u,
                                              memory_order_release);
                        zf_bridge_reid_clear(ctx);
                        last_fid = fid;
                        if (frc == ZF_DISP_IO_ERROR) {
                            wait_ms = 200u;
                        }
                    } else {
                        int32_t th = 0;
                        int32_t mg = 0;
                        int trc;
                        atomic_store_explicit(&g_reid_io_err, 0u, memory_order_release);
                        atomic_fetch_add_explicit(&g_reid_frame_ok, 1u, memory_order_relaxed);
                        faceprio_sens_thresholds(
                            (uint8_t)atomic_load_explicit(&g_sens, memory_order_acquire), &th, &mg);
                        g_reid_state.sim_thresh_q15 = th;
                        g_reid_state.margin_q15 = mg;
                        trc = zf_reid_tick_a1a_stats(ctx, &g_reid_state,
                                                     (const z8_subject_db_t *)dbp,
                                                     &g_a1a_model, &g_land5_model, &g_gallery,
                                                     &view.frame,
                                                     ZF_REID_CV_FRAME_W, ZF_REID_CV_FRAME_H,
                                                     g_reid_ws, sizeof(g_reid_ws),
                                                     ZF_REID_USE_NEON, 0u, &ws);
                        atomic_store_explicit(&g_reid_last_rc, trc, memory_order_relaxed);
                        atomic_fetch_add_explicit(&g_reid_ticks, 1u, memory_order_relaxed);
                        if (trc == ZF_REID_TICK_MATCH) {
                            atomic_fetch_add_explicit(&g_reid_matches, 1u, memory_order_relaxed);
                        }
                        atomic_fetch_add_explicit(&g_reid_crops, ws.attempts,
                                                  memory_order_relaxed);
                        atomic_fetch_add_explicit(&g_reid_fallback, ws.fallback,
                                                  memory_order_relaxed);
                        atomic_fetch_add_explicit(&g_reid_align_fail, ws.fail,
                                                  memory_order_relaxed);
                        if (ws.best_sim_q15 > -32768) {
                            int32_t cur_best =
                                atomic_load_explicit(&g_reid_best_q15, memory_order_relaxed);
                            while (ws.best_sim_q15 > cur_best &&
                                   !atomic_compare_exchange_weak_explicit(
                                       &g_reid_best_q15, &cur_best, ws.best_sim_q15,
                                       memory_order_relaxed, memory_order_relaxed)) {
                            }
                        }
                        last_fid = fid;
                    }
                }
            }
        } else if (!did_work) {
            zf_bridge_reid_clear(ctx);
            last_fid = 0u;
        }

        if (did_work || atomic_load_explicit(&g_enroll_arm, memory_order_acquire) != 0u) {
            wait_ms = ZF_REID_TASK_PERIOD_MS;
        }
        (void)g_task_delay(wait_ms);
    }
}

static void zf_box_cv_dims(int32_t *w, int32_t *h)
{
    int32_t fw = 1024;
    int32_t fh = 682;
    int16_t rw = *(volatile const int16_t *)(uintptr_t)(ZF_SS_HELPER_BASE + 0x20u);
    int16_t rh = *(volatile const int16_t *)(uintptr_t)(ZF_SS_HELPER_BASE + 0x22u);
    if (rw >= 160 && rw <= 2048 && rh >= 120 && rh <= 1365) {
        int32_t d = (int32_t)rw * 2 - (int32_t)rh * 3;
        if (d < 0) {
            d = -d;
        }
        if (d <= 6) {
            fw = (int32_t)rw;
            fh = (int32_t)rh;
        }
    }
    *w = fw;
    *h = fh;
}

static void box_task_main(void *arg)
{
    zf_bridge_ctx_t *ctx = zf_bridge_global();
    uint32_t last_fid = 0u;
    uint32_t last_count = 0u;
    uint32_t unchanged = 0u;
    int32_t last_w = 0;
    int32_t last_h = 0;
    int opened = 0;
    int shown = 0;
    (void)arg;

    (void)g_task_delay(300u);
    for (;;) {
        uintptr_t dbp;
        uint32_t fid;
        uint32_t blue;
        uint32_t mode;
        int32_t cw;
        int32_t ch;
        uint32_t cnt;

        if (atomic_load_explicit(&g_stopping, memory_order_acquire)) {
            /* Hide failures keep shown=1 and are retried on the next tick. */
            if (shown && zf_box_io_hide()) {
                shown = 0;
            }
            last_fid = 0u;
            last_count = 0u;
            (void)g_task_delay(100u);
            continue;
        }
        blue = atomic_load_explicit(&g_blue_box, memory_order_acquire);
        mode = atomic_load_explicit(&ctx->mode, memory_order_acquire);
        if (!blue || mode == (uint32_t)Z8_FP_MODE_OFF) {
            if (shown && zf_box_io_hide()) {
                shown = 0;
            }
            last_fid = 0u;
            last_count = 0u;
            (void)g_task_delay(100u);
            continue;
        }
        if (!opened) {
            opened = zf_box_io_open(g_api);
            if (!opened) {
                (void)g_task_delay(200u);
                continue;
            }
        }
        dbp = atomic_load_explicit(&ctx->db_ptr, memory_order_acquire);
        if (zf_bridge_sanitize_db_ptr((uint64_t)dbp) == 0u) {
            if (shown && zf_box_io_hide()) {
                shown = 0;
            }
            last_fid = 0u;
            last_count = 0u;
            (void)g_task_delay(100u);
            continue;
        }
        fid = *(volatile const uint32_t *)(dbp + ZF_BR_DB_FRAME_ID_OFF);
        if (fid == 0u) {
            if (shown && zf_box_io_hide()) {
                shown = 0;
            }
            last_fid = 0u;
            last_count = 0u;
            (void)g_task_delay(100u);
            continue;
        }
        if (shown && fid == last_fid) {
            (void)g_task_delay(ZF_BOX_TASK_PERIOD_MS);
            continue;
        }
        zf_box_cv_dims(&cw, &ch);
        cnt = zf_box_build_scene((const z8_subject_db_t *)(uintptr_t)dbp,
                                 cw, ch, g_box_cmds, ZF_BOX_MAX_CMDS);
        if (cnt == 0u) {
            /* Invalid/overflow build: drop the stale frame rather than
             * submitting a truncated scene; retry on the next tick. */
            if (shown && zf_box_io_hide()) {
                shown = 0;
            }
            last_count = 0u;
            last_fid = 0u;
            (void)g_task_delay(200u);
            continue;
        }
        /* Suppress redundant submissions: steady boxes (or a clear-only scene)
         * are submitted once and only re-sent when geometry/size changes.  For
         * long-unchanged scenes probe FX_SCENE_STATUS once per ~10 ticks so a
         * layer detached by the core (view leave/re-enter) is re-submitted even
         * if the rebuilt commands are byte-identical. */
        if (shown && cnt == last_count && cw == last_w && ch == last_h &&
            bytes_equal(g_box_cmds, g_box_last_cmds, (size_t)cnt * sizeof(zf_box_cmd_t))) {
            int alive = 1;
            ++unchanged;
            if (unchanged >= 10u) {
                unchanged = 0u;
                alive = zf_box_io_alive();
            }
            if (alive != 0) {
                last_fid = fid;
                (void)g_task_delay(ZF_BOX_TASK_PERIOD_MS);
                continue;
            }
            shown = 0;
            last_count = 0u;
        }
        if (zf_box_io_submit(g_box_cmds, cnt, (uint32_t)cw, (uint32_t)ch)) {
            shown = 1;
            last_fid = fid;
            last_count = cnt;
            last_w = cw;
            last_h = ch;
            unchanged = 0u;
            memcpy(g_box_last_cmds, g_box_cmds, (size_t)cnt * sizeof(zf_box_cmd_t));
            (void)g_task_delay(ZF_BOX_TASK_PERIOD_MS);
        } else {
            shown = 0;
            last_fid = 0u;
            last_count = 0u;
            unchanged = 0u;
            (void)g_task_delay(250u);
        }
    }
}

static FxResult faceprio_notify(void *context, uint32_t event)
{
    (void)context;
    (void)event;
    atomic_store_explicit(&g_stopping, 1u, memory_order_release);
    zf_bridge_set_stopping(1u);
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

    /* Optional EL1 translation probe for SubjectDb pointers; NULL fails closed. */
    if (resolve_fn("core.translation", &addr)) {
        g_translate_fn = (zf_translate_fn)(uintptr_t)addr;
        zf_bridge_set_ptr_check(db_ptr_translate_ok);
    } else {
        g_translate_fn = NULL;
        zf_bridge_set_ptr_check(NULL);
    }

    faceprio_core_link_anchor();
    zf_bridge_reset(zf_bridge_global());
    zf_bridge_set_stopping(0u);
    faceprio_cfg_default(&g_cfg);
    zf_bridge_set_mode(g_cfg.mode);
    atomic_store_explicit(&g_blue_box, g_cfg.blue_box_on ? 1u : 0u, memory_order_release);
    atomic_store_explicit(&g_cfg_slot, 0u, memory_order_relaxed);
    atomic_store_explicit(&g_cfg_slot_valid, 0u, memory_order_relaxed);
    atomic_store_explicit(&g_cfg_ready, 0u, memory_order_relaxed);
    bytes_zero(&g_reid_state, sizeof(g_reid_state));
    g_reid_state.magic = Z8_FACEPRIO_STATE_MAGIC;
    g_reid_state.version = Z8_FACEPRIO_STATE_VERSION;
    g_reid_state.mode = (uint32_t)Z8_FP_MODE_REID;
    g_reid_state.confirm_frames = Z8_FP_DEFAULT_CONFIRM_FRAMES;
    g_reid_state.hold_frames = Z8_FP_DEFAULT_HOLD_FRAMES;
    atomic_store_explicit(&g_reid_task_started, 0u, memory_order_relaxed);
    atomic_store_explicit(&g_reid_assets_ok, 0u, memory_order_relaxed);
    atomic_store_explicit(&g_reid_ticks, 0u, memory_order_relaxed);
    atomic_store_explicit(&g_reid_matches, 0u, memory_order_relaxed);
    atomic_store_explicit(&g_reid_last_rc, 0, memory_order_relaxed);
    atomic_store_explicit(&g_reid_crops, 0u, memory_order_relaxed);
    atomic_store_explicit(&g_reid_fallback, 0u, memory_order_relaxed);
    atomic_store_explicit(&g_reid_align_fail, 0u, memory_order_relaxed);
    atomic_store_explicit(&g_reid_best_q15, -32768, memory_order_relaxed);
    atomic_store_explicit(&g_a1a_state, 0u, memory_order_relaxed);
    atomic_store_explicit(&g_land5_state, 0u, memory_order_relaxed);
    atomic_store_explicit(&g_gal_state, ZF_GAL_NONE, memory_order_relaxed);
    atomic_store_explicit(&g_registered, 0u, memory_order_relaxed);
    atomic_store_explicit(&g_slot_mask, 0u, memory_order_relaxed);
    atomic_store_explicit(&g_slot, 0u, memory_order_relaxed);
    atomic_store_explicit(&g_a1a_path, 0xFFFFFFFFu, memory_order_relaxed);
    atomic_store_explicit(&g_land5_path, 0xFFFFFFFFu, memory_order_relaxed);
    atomic_store_explicit(&g_enroll_arm, 0u, memory_order_relaxed);
    atomic_store_explicit(&g_enroll_status, ZF_ENROLL_IDLE, memory_order_relaxed);
    atomic_store_explicit(&g_clear_req, 0u, memory_order_relaxed);
    atomic_store_explicit(&g_clear_msg, ZF_CLEAR_MSG_NONE, memory_order_relaxed);
    atomic_store_explicit(&g_enroll_slot, 0u, memory_order_relaxed);
    atomic_store_explicit(&g_clear_slot, 0u, memory_order_relaxed);
    atomic_store_explicit(&g_clear_msg_target, 0xFFFFFFFFu, memory_order_relaxed);
    atomic_store_explicit(&g_slot_save_req, 0u, memory_order_relaxed);
    atomic_store_explicit(&g_face_img_mask, 0u, memory_order_relaxed);
    atomic_store_explicit(&g_face_img_seq, 0u, memory_order_relaxed);
    {
        uint32_t di;
        for (di = 0u; di < ZF_FG_SLOTS; ++di) {
            atomic_store_explicit(&g_img_enroll_diag[di], 0u, memory_order_relaxed);
            atomic_store_explicit(&g_img_load_diag[di], 0u, memory_order_relaxed);
        }
    }
    atomic_store_explicit(&g_face_view_state, 0u, memory_order_relaxed);
    atomic_store_explicit(&g_cmd_slot, 0u, memory_order_relaxed);
    atomic_store_explicit(&g_cmd_slot_user, 0u, memory_order_relaxed);
    bytes_zero(&g_ui_cache, sizeof(g_ui_cache));
    atomic_store_explicit(&g_asset_reload_req, 0u, memory_order_relaxed);
    atomic_store_explicit(&g_enroll_saved, 0u, memory_order_relaxed);
    atomic_store_explicit(&g_model_load_ms, 0u, memory_order_relaxed);
    atomic_store_explicit(&g_model_load_done, 0u, memory_order_relaxed);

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

    /* REID worker task is optional: if creation/resume fails the UI still
     * loads and Registered VIP stays pass-through (mailbox seq=0). */
    bytes_zero(&g_reid_task, sizeof(g_reid_task));
    g_reid_task.context = 0u;
    g_reid_task.entry = (uintptr_t)(void (*)(void *))reid_task_main;
    g_reid_task.priority = ZF_REID_TASK_PRIORITY;
    g_reid_task.stack_bytes = (uint64_t)sizeof(g_reid_task_stack);
    g_reid_task.stack = (uintptr_t)g_reid_task_stack;
    g_reid_task.processor = 1u;
    g_reid_task.affinity = UINT32_MAX;
    tid = g_task_create(&g_reid_task);
    if (tid >= 1 && g_task_resume(tid) == 0) {
        g_reid_task_id = tid;
        atomic_store_explicit(&g_reid_task_started, 1u, memory_order_release);
    }

    /* Blue box overlay task is optional: failure leaves UI/REID working. */
    bytes_zero(&g_box_task, sizeof(g_box_task));
    g_box_task.context = 0u;
    g_box_task.entry = (uintptr_t)(void (*)(void *))box_task_main;
    g_box_task.priority = ZF_BOX_TASK_PRIORITY;
    g_box_task.stack_bytes = (uint64_t)sizeof(g_box_task_stack);
    g_box_task.stack = (uintptr_t)g_box_task_stack;
    g_box_task.processor = 1u;
    g_box_task.affinity = UINT32_MAX;
    tid = g_task_create(&g_box_task);
    if (tid >= 1 && g_task_resume(tid) == 0) {
        g_box_task_id = tid;
    }

    exports->abi = FX_RESIDENT_ABI;
    exports->bytes = (uint32_t)sizeof(*exports);
    exports->purpose = FX_MODULE_APP;
    exports->flags = 0u;
    exports->context = NULL;
    exports->notify = faceprio_notify;
    return 0;
}
