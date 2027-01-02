/* zf-vr-guide - Handheld Guide / stabiliser hold port for Nikon Zf C3.01
 * Fenestra v1.0 native v4 plugin.
 *
 * Ported from Make-Z63-Great-Again/z6iii-handheld-guide (guide.wlm build 26)
 * and the Fenestra camera.stabilizer.guide contract. Z6III C2.01 EG hook
 * addresses were re-derived for Zf C3.01 EG (SHA-256 0b536313...89f8):
 *   enqueue           0x40e82d64  (Z63 0x40e9eef0)
 *   report intake     0x40e81c44  (Z63 0x40e9dc04)
 *   blank/show        0x402dcfc0  (Z63 0x402dc1f4)
 *   stop planes       0x402b2be0  (Z63 0x402b0928)
 *   start planes      0x402b2ab0  (Z63 0x402b0814)
 *   ACC compares      0x40e82fa0 / 0x40e83000 (Z63 0x40e9f134 / 0x40e9f194)
 *   PS packet clear   0x40e85aa4  (Z63 0x40ea1954)
 *   PS shift flag     0x40e8733c  (Z63 0x40ea3558)
 *   chip requests     0x40e7f8b0  (Z63 0x40e9b990)
 * See docs/01-port-report-20270102.md for evidence levels.
 *
 * SPDX-License-Identifier: CC-BY-NC-SA-4.0, with the Fenestra commercial
 * photography permission (EXCEPTIONS.md). Not affiliated with Nikon.
 */
#include "fenestra.h"
#include "fenestra_native_sdk.h"
#include "fenestra_platform.h"
#include "fenestra_scene.h"
#include "fenestra_nor_redirect.h"

#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>

#include "vrguide_core.h"
#include "vrguide_sha256.h"

/* ------------------------------------------------------------------ */
/* target identity + firmware addresses (Zf C3.01 only)               */
/* ------------------------------------------------------------------ */
static const uint8_t k_target_sha256[32] = {
    0x68, 0x91, 0xed, 0xd2, 0x2d, 0x9a, 0x40, 0x04,
    0x2e, 0x47, 0x18, 0x48, 0x0d, 0x29, 0x08, 0x26,
    0x82, 0xbb, 0xd1, 0x2a, 0xea, 0x17, 0x2c, 0x51,
    0xf4, 0xf1, 0x64, 0xb9, 0x7f, 0x74, 0xfe, 0x08
};
#define ZF_VR_STATE_ADDR    0x0a03ca0c70ULL
#define ZF_VR_QLO_ADDR      0x0a03ca0c40ULL
#define ZF_VR_QHI_ADDR      0x0a03ca0c44ULL
#define ZF_VR_REQ_FN        0x40e7f8b0ULL
#define ZF_SETTING_GETTER   0x410a1d54ULL
#define ZF_PS_DSID          0x06000600u
#define ZF_NOR_WINDOW_BASE  0x40000000ULL
#define ZF_SCREEN_UNIT_BASE 0x15484000ULL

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
} vrg_task_create_record;
_Static_assert(sizeof(vrg_task_create_record) == 56u, "EXPEED 7 task record size");

static const FxNativeBootstrap *g_api;
static task_create_fn g_task_create;
static task_resume_fn g_task_resume;
static task_delay_fn g_task_delay;
static card_open_fn g_card_open;
static card_read_fn g_card_read;
static card_write_fn g_card_write;
static card_close_fn g_card_close;

static _Alignas(16) uint8_t g_task_stack[65536];
static vrg_task_create_record g_task;
static int32_t g_task_id;

static _Atomic uint32_t g_stopping = 0u;
static _Atomic uint32_t g_ui_dirty = 1u;

/* ------------------------------------------------------------------ */
/* small freestanding helpers                                         */
/* ------------------------------------------------------------------ */
static void vrg_zero(void *d, uint32_t n) { uint8_t *p = (uint8_t *)d; uint32_t i; for (i = 0u; i < n; ++i) p[i] = 0u; }
static void vrg_copy(void *d, const void *s, uint32_t n) { uint8_t *a = (uint8_t *)d; const uint8_t *b = (const uint8_t *)s; uint32_t i; for (i = 0u; i < n; ++i) a[i] = b[i]; }
static int vrg_eq(const void *a, const void *b, uint32_t n) { const uint8_t *x = (const uint8_t *)a, *y = (const uint8_t *)b; uint32_t i; uint8_t d = 0u; for (i = 0u; i < n; ++i) d |= (uint8_t)(x[i] ^ y[i]); return d == 0u; }

static void text_set(char *dst, uint32_t cap, const char *src)
{
    uint32_t i = 0u;
    if (!dst || cap == 0u) return;
    if (src) while (i + 1u < cap && src[i] != '\0') { dst[i] = src[i]; ++i; }
    dst[i] = '\0';
}
static uint32_t text_len(const char *s) { uint32_t n = 0u; if (!s) return 0u; while (s[n] != '\0') ++n; return n; }
static void text_append(char *dst, uint32_t cap, const char *src)
{
    uint32_t n;
    if (!dst || cap == 0u || !src) return;
    n = text_len(dst);
    if (n >= cap) return;
    text_set(dst + n, cap - n, src);
}
static void text_u32(char *dst, uint32_t cap, uint32_t v)
{
    char t[12]; uint32_t n = 0u, i;
    if (!dst || cap == 0u) return;
    if (!v) { text_append(dst, cap, "0"); return; }
    while (v && n < sizeof t) { t[n++] = (char)('0' + (v % 10u)); v /= 10u; }
    for (i = 0u; i < n; ++i) { char one[2]; one[0] = t[n - 1u - i]; one[1] = '\0'; text_append(dst, cap, one); }
}

static uint64_t rd_ticks(void)
{
#if defined(__aarch64__)
    uint64_t v; __asm__ volatile("isb; mrs %0, cntvct_el0" : "=r"(v)); return v;
#else
    return 0u;
#endif
}
static uint64_t rd_frq(void)
{
#if defined(__aarch64__)
    uint64_t v; __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(v)); return v;
#else
    return 1u;
#endif
}
static int vrg_mapped(uint64_t va, uint32_t bytes, int write)
{
    uint64_t par, daif;
    if (!bytes) return 0;
#if defined(__aarch64__)
    if (write) __asm__ volatile("mrs %1, daif; msr daifset, #3; at s1e1w, %2; isb; mrs %0, par_el1; msr daif, %1" : "=&r"(par), "=&r"(daif) : "r"(va) : "memory");
    else __asm__ volatile("mrs %1, daif; msr daifset, #3; at s1e1r, %2; isb; mrs %0, par_el1; msr daif, %1" : "=&r"(par), "=&r"(daif) : "r"(va) : "memory");
    if (par & 1u) return 0;
    if (write) __asm__ volatile("mrs %1, daif; msr daifset, #3; at s1e1w, %2; isb; mrs %0, par_el1; msr daif, %1" : "=&r"(par), "=&r"(daif) : "r"(va + bytes - 1u) : "memory");
    else __asm__ volatile("mrs %1, daif; msr daifset, #3; at s1e1r, %2; isb; mrs %0, par_el1; msr daif, %1" : "=&r"(par), "=&r"(daif) : "r"(va + bytes - 1u) : "memory");
    return !(par & 1u);
#else
    (void)write; return 0;
#endif
}
static int vrg_readable(uint64_t va, uint32_t n) { return va && vrg_mapped(va, n, 0); }
static int vrg_writable(uint64_t va, uint32_t n) { return va && vrg_mapped(va, n, 1); }
static uint32_t rd32v(uint64_t va) { return *(volatile const uint32_t *)(uintptr_t)va; }
static uint64_t rd64v(uint64_t va) { return *(volatile const uint64_t *)(uintptr_t)va; }
static int16_t read_s16(const uint8_t *p) { return (int16_t)vrg_rd16(p); }

/* ------------------------------------------------------------------ */
/* card files (same binding pattern as other Zf native plugins)       */
/* ------------------------------------------------------------------ */
#define VRG_CARD_CHUNK 511u
static int card_errno_missing(uint32_t err) { return err == 0x80000010u || err == 0x80001001u; }
static uint32_t card_read_chunked(int32_t fd, void *dst, uint32_t bytes, uint32_t *done)
{
    uint8_t *p = (uint8_t *)dst; uint32_t total = 0u;
    if (!g_card_read || !done || (!dst && bytes)) return 0x80000001u;
    *done = 0u;
    while (total < bytes) {
        uint32_t want = bytes - total, got = 0u, rc;
        if (want > VRG_CARD_CHUNK) want = VRG_CARD_CHUNK;
        rc = g_card_read(fd, p + total, want, &got);
        if (got > want) return 0x80000001u;
        if (rc != 0u) { *done = total; return rc; }
        if (got == 0u) break;
        total += got;
    }
    *done = total; return 0u;
}
static uint32_t card_write_chunked(int32_t fd, const void *src, uint32_t bytes, uint32_t *done)
{
    const uint8_t *p = (const uint8_t *)src; uint32_t total = 0u;
    if (!g_card_write || !done || (!src && bytes)) return 0x80000001u;
    *done = 0u;
    while (total < bytes) {
        uint32_t want = bytes - total, wrote = 0u, rc;
        if (want > VRG_CARD_CHUNK) want = VRG_CARD_CHUNK;
        rc = g_card_write(fd, p + total, want, &wrote, NULL);
        if (rc != 0u) { *done = total; return rc; }
        if (wrote == 0u || wrote > want) return 0x80000001u;
        total += wrote;
    }
    *done = total; return 0u;
}
/* 0=read exactly, 1=missing, -1=error */
static int card_read_exact(const char *path, void *dst, uint32_t bytes)
{
    int32_t fd, closed; uint32_t total = 0u, rc;
    if (!g_card_open || !g_card_read || !g_card_close || !path || !dst || !bytes) return -1;
    fd = g_card_open(path, 0u, 0u);
    if (fd < 0) return card_errno_missing((uint32_t)fd) ? 1 : -1;
    rc = card_read_chunked(fd, dst, bytes, &total);
    closed = g_card_close(fd);
    if (rc != 0u || closed != 0 || total != bytes) return -1;
    return 0;
}
static int card_exists(const char *path)
{
    int32_t fd;
    if (!g_card_open || !g_card_close || !path) return -1;
    fd = g_card_open(path, 0u, 0u);
    if (fd < 0) return card_errno_missing((uint32_t)fd) ? 1 : -1;
    (void)g_card_close(fd);
    return 0;
}
static int card_write_exact(const char *path, const void *src, uint32_t bytes)
{
    int32_t fd, closed; uint32_t total = 0u, rc;
    if (!g_card_open || !g_card_write || !g_card_close || !path || !src || !bytes) return 0;
    fd = g_card_open(path, 0x301u, 0u);
    if (fd < 0) return 0;
    rc = card_write_chunked(fd, src, bytes, &total);
    closed = g_card_close(fd);
    return (rc == 0u && total == bytes && closed == 0) ? 1 : 0;
}
static void path_indexed(char *out, uint32_t cap, const char *prefix, uint32_t idx, const char *suffix)
{
    char num[12]; uint32_t n = 0u, i;
    text_set(out, cap, prefix);
    if (idx == 0u) num[n++] = '0';
    while (idx > 0u && n < sizeof num) { num[n++] = (char)('0' + (idx % 10u)); idx /= 10u; }
    for (i = 0u; i < n; ++i) { char one[2]; one[0] = num[n - 1u - i]; one[1] = '\0'; text_append(out, cap, one); }
    text_append(out, cap, suffix);
}

/* ------------------------------------------------------------------ */
/* Fenestra platform bindings: scene overlay + dynamic NOR redirect   */
/* ------------------------------------------------------------------ */
static uint64_t g_scene_token, g_nor_token;
static int g_scene_ready, g_nor_ready;

static FxResult plat_request(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                             const void *data, uint32_t bytes, FxServiceReply *rep)
{
    uint64_t args[4];
    FxResult r = FX_BUSY;
    uint32_t tries;
    args[0] = a0; args[1] = a1; args[2] = a2; args[3] = a3;
    for (tries = 0u; tries < 8u; ++tries) {
        vrg_zero(rep, (uint32_t)sizeof(*rep));
        r = fx_native_request(g_api, (uint32_t)FX_S_PLATFORM, args, data, bytes, rep);
        if (r != FX_BUSY) return r;
    }
    return r;
}
static int binding_open(const char *name, uint32_t version, uint64_t *token)
{
    char buf[64]; FxServiceReply rep; FxResult r;
    if (!name || !token) return 0;
    vrg_zero(buf, sizeof buf);
    text_set(buf, sizeof buf, name);
    r = plat_request((uint64_t)FX_BIND_OPEN, version, 0u, 0u, buf, (uint32_t)sizeof buf, &rep);
    if (r == FX_OK && rep.value[0] != 0u) { *token = rep.value[0]; return 1; }
    return 0;
}

/* ---- scene overlay (camera.display.scene/v1, global shooting view) ---- */
static int scene_open(void)
{
    FxServiceReply rep; FxSceneInfo info; uint64_t args[4]; FxResult r;
    if (g_scene_ready) return 1;
    if (!g_scene_token && !binding_open("camera.display.scene", 1u, &g_scene_token) &&
        !binding_open("camera.display.scene", 0u, &g_scene_token)) return 0;
    args[0] = (uint64_t)FX_BIND_CALL; args[1] = g_scene_token; args[2] = (uint64_t)FX_SCENE_QUERY; args[3] = 0u;
    r = plat_request(args[0], args[1], args[2], args[3], NULL, 0u, &rep);
    if (r != FX_OK || rep.bytes < sizeof(info)) return 0;
    vrg_zero(&info, sizeof info); vrg_copy(&info, rep.data, sizeof info);
    if (info.abi != FX_SCENE_ABI || info.format != 1u ||
        info.max_commands < VRG_MAX_CMDS || info.max_extent < VRG_SCENE_W ||
        (info.capabilities & FX_SCENE_CAP_GLOBAL) == 0u) return 0;
    g_scene_ready = 1;
    return 1;
}
static int scene_submit(const VrgCmd *cmds, uint32_t count)
{
    FxSceneCommand out[VRG_MAX_CMDS]; FxSceneSubmission sub; FxServiceReply rep; FxResult r;
    uint32_t i;
    if (!g_scene_ready || !cmds || !count || count > VRG_MAX_CMDS) return 0;
    for (i = 0u; i < count; ++i) {
        out[i].kind = cmds[i].kind; out[i].x = cmds[i].x; out[i].y = cmds[i].y;
        out[i].glyph = cmds[i].glyph; out[i].scale = cmds[i].scale; out[i].rgb = cmds[i].rgb;
    }
    vrg_zero(&sub, sizeof sub);
    sub.abi = FX_SCENE_ABI; sub.bytes = (uint32_t)sizeof(sub);
    sub.page = FX_SCENE_GLOBAL_PAGE; sub.width = VRG_SCENE_W; sub.height = VRG_SCENE_H;
    sub.count = count; sub.commands = (uintptr_t)out;
    r = plat_request((uint64_t)FX_BIND_CALL, g_scene_token, (uint64_t)FX_SCENE_SUBMIT, 0u,
                     &sub, (uint32_t)sizeof sub, &rep);
    return r == FX_OK ? 1 : 0;
}
static int scene_hide(void)
{
    FxServiceReply rep; FxResult r;
    if (!g_scene_ready) return 1;
    r = plat_request((uint64_t)FX_BIND_CALL, g_scene_token, (uint64_t)FX_SCENE_HIDE, 0u, NULL, 0u, &rep);
    return r == FX_OK ? 1 : 0;
}
static int scene_alive(void)
{
    FxServiceReply rep; FxResult r;
    if (!g_scene_ready) return 0;
    r = plat_request((uint64_t)FX_BIND_CALL, g_scene_token, (uint64_t)FX_SCENE_STATUS, 0u, NULL, 0u, &rep);
    if (r != FX_OK) return -1;
    return rep.value[1] != 0u ? 1 : 0;
}

/* ---- dynamic NOR redirect (camera.nor.redirect/v1) ---- */
static int g_nor_session; /* 0 none, 1 published, 2 staged/busy */
static FxResult nor_cmd(uint32_t op, const void *data, uint32_t bytes, FxServiceReply *rep)
{
    FxServiceReply local;
    FxResult r;
    if (!g_nor_ready) return FX_CAPABILITY;
    r = plat_request((uint64_t)FX_BIND_CALL, g_nor_token, op, 0u, data, bytes, rep ? rep : &local);
    return r;
}
static int nor_open(void)
{
    if (g_nor_ready) return 1;
    if (!binding_open("camera.nor.redirect", 1u, &g_nor_token)) return 0;
    g_nor_ready = 1;
    return 1;
}
static int nor_close_session(void)
{
    FxResult r, q;
    if (!g_nor_ready || !g_nor_session) return 0;
    if (g_nor_session == 1) {
        r = nor_cmd(FX_NOR_REDIRECT_RESTORE, NULL, 0u, NULL);
        if (r != FX_OK) return -1;
    }
    q = nor_cmd(FX_NOR_REDIRECT_CANCEL, NULL, 0u, NULL);
    g_nor_session = 0;
    return (q == FX_OK || q == FX_BUSY) ? 0 : -1;
}

typedef struct {
    uint64_t va;
    uint32_t bytes;
    uint8_t orig[16];
    uint8_t repl[16];
} VrgSpan;

/* stage + verify one span in an open batch */
static int nor_stage_span(const VrgSpan *s)
{
    FxNorRedirectSpec spec;
    FxNorRedirectFeed feed;
    uint8_t block[sizeof(FxNorRedirectFeed) + 16u];
    FxServiceReply rep;
    FxResult r;
    int tries;
    if (!s || s->bytes == 0u || s->bytes > 16u) return -1;
    vrg_zero(&spec, sizeof spec);
    spec.caller = 0u;
    spec.original_pointer = s->va;
    spec.source_offset = s->va - ZF_NOR_WINDOW_BASE;
    spec.resource = FX_NOR_REDIRECT_CODE;
    spec.bytes = s->bytes;
    vrg_sha256(s->orig, s->bytes, spec.original_sha256);
    vrg_sha256(s->repl, s->bytes, spec.replacement_sha256);
    r = nor_cmd(FX_NOR_REDIRECT_ADD_SPAN, &spec, (uint32_t)sizeof spec, &rep);
    if (r != FX_OK) return -2;
    vrg_zero(&feed, sizeof feed);
    feed.offset = 0u; feed.bytes = s->bytes;
    vrg_zero(block, sizeof block);
    vrg_copy(block, &feed, (uint32_t)sizeof feed);
    vrg_copy(block + sizeof feed, s->repl, s->bytes);
    r = nor_cmd(FX_NOR_REDIRECT_FEED, block, (uint32_t)sizeof feed + s->bytes, &rep);
    if (r != FX_OK) return -3;
    for (tries = 0; tries < 2000; ++tries) {
        r = nor_cmd(FX_NOR_REDIRECT_VERIFY, NULL, 0u, &rep);
        if (r != FX_BUSY) break;
        if (g_task_delay) (void)g_task_delay(1u);
    }
    if (r != FX_OK) return -4;
    return 0;
}

/* replace the active patch session with spans[0..count) atomically */
static int nor_apply_spans(const VrgSpan *spans, uint32_t count)
{
    FxServiceReply rep;
    FxResult r;
    uint32_t i;
    int e;
    if (!nor_open()) return -10;
    if (g_nor_session) {
        if (nor_close_session() != 0) return -11;
    }
    r = nor_cmd(FX_NOR_REDIRECT_BEGIN_BATCH, NULL, 0u, &rep);
    if (r != FX_OK) return -12;
    g_nor_session = 2;
    for (i = 0u; i < count; ++i) {
        e = nor_stage_span(&spans[i]);
        if (e) {
            (void)nor_cmd(FX_NOR_REDIRECT_CANCEL, NULL, 0u, &rep);
            g_nor_session = 0;
            return e - 20;
        }
    }
    r = nor_cmd(FX_NOR_REDIRECT_COMMIT_BATCH, NULL, 0u, &rep);
    if (r != FX_OK) {
        (void)nor_cmd(FX_NOR_REDIRECT_CANCEL, NULL, 0u, &rep);
        g_nor_session = 0;
        return -14;
    }
    g_nor_session = 1;
    return 0;
}

/* ------------------------------------------------------------------ */
/* patch table (Zf C3.01 EG)                                          */
/* ------------------------------------------------------------------ */
enum { P_ENQ, P_SMP, P_BLANK, P_STOP, P_BEGIN, P_ACC_A, P_ACC_B, P_PSL, P_PSF, P_COUNT };
typedef struct { uint64_t va; uint32_t bytes; uint32_t orig[4]; } VrgPatchDef;
static const VrgPatchDef k_patch[P_COUNT] = {
    {0x40e82d64ULL, 16u, {0xf81b0ffau, 0xa90163f9u, 0xa9025bf7u, 0xa90353f5u}}, /* enqueue */
    {0x40e81c44ULL, 16u, {0xd2803708u, 0x79c03810u, 0xf2a07948u, 0x79c0280bu}}, /* report intake */
    {0x402dcfc0ULL, 16u, {0xa9be53f5u, 0xa9017bf3u, 0xd2895114u, 0xf2a05f14u}}, /* blank/show */
    {0x402b2be0ULL, 16u, {0x370002c1u, 0x37180321u, 0x372003c1u, 0x37080461u}}, /* stop planes */
    {0x402b2ab0ULL, 16u, {0x370002e1u, 0x37180341u, 0x37200401u, 0x370804c1u}}, /* start planes */
    {0x40e82fa0ULL, 4u,  {0x71000b5fu, 0u, 0u, 0u}},                            /* ACC compare A */
    {0x40e83000ULL, 4u,  {0x71000b5fu, 0u, 0u, 0u}},                            /* ACC compare B */
    {0x40e85aa4ULL, 4u,  {0x54000121u, 0u, 0u, 0u}},                            /* PS clear branch */
    {0x40e8733cu, 4u,  {0x321b03eau, 0u, 0u, 0u}}                               /* PS shift flag 0x20 */
};
static const uint32_t k_req_fn_words[16] = {
    0xaa0003e9u,0xaa0103e8u,0x529e3e0bu,0x7940012au,0x6b0b015fu,0x540001adu,0x129e3e0bu,0x0b0b014bu,
    0x7100157fu,0x54000228u,0xd28d400au,0xf2a0566au,0xf2c0014au,0xf2e0000au,0xf86b794au,0xd61f0140u
};
extern void vrg_gate_enq(void);
extern void vrg_gate_smp(void);
extern void vrg_gate_blank(void);
extern void vrg_gate_stop(void);
extern void vrg_gate_begin(void);
extern void vrg_stock_stop(uint64_t unit, uint32_t mask);

static int preimages_ok(const uint32_t *idx, uint32_t n)
{
    uint32_t i, k;
    for (i = 0u; i < n; ++i) {
        const VrgPatchDef *p = &k_patch[idx[i]];
        if (!vrg_readable(p->va, p->bytes)) return 0;
        for (k = 0u; k < p->bytes / 4u; ++k) {
            if (rd32v(p->va + 4u * k) != p->orig[k]) return 0;
        }
    }
    for (k = 0u; k < 16u; ++k) {
        if (!vrg_readable(ZF_VR_REQ_FN + 4u * k, 4u)) return 0;
        if (rd32v(ZF_VR_REQ_FN + 4u * k) != k_req_fn_words[k]) return 0;
    }
    return 1;
}

static void fill_span(VrgSpan *s, uint32_t idx, int include_ps)
{
    const VrgPatchDef *p = &k_patch[idx];
    uint32_t k;
    vrg_zero(s, sizeof *s);
    s->va = p->va; s->bytes = p->bytes;
    for (k = 0u; k < p->bytes / 4u; ++k) vrg_wr32(s->orig + 4u * k, p->orig[k]);
    if (idx == P_ACC_A || idx == P_ACC_B) {
        vrg_wr32(s->repl, 0x71000f5fu); /* cmp wN,#3 (state 4 joins states 2/3 path) */
    } else if (idx == P_PSL) {
        vrg_wr32(s->repl, 0x14000009u); /* b +0x24: skip clearing correction steps */
    } else if (idx == P_PSF) {
        vrg_wr32(s->repl, 0x5280140au); /* mov w10,#0xa0: bit7 allows exposure after shift */
    } else {
        uint64_t gate;
        switch (idx) {
        case P_ENQ: gate = (uint64_t)(uintptr_t)&vrg_gate_enq; break;
        case P_SMP: gate = (uint64_t)(uintptr_t)&vrg_gate_smp; break;
        case P_BLANK: gate = (uint64_t)(uintptr_t)&vrg_gate_blank; break;
        case P_STOP: gate = (uint64_t)(uintptr_t)&vrg_gate_stop; break;
        default: gate = (uint64_t)(uintptr_t)&vrg_gate_begin; break;
        }
        vrg_wr32(s->repl + 0u, 0x58000050u); /* ldr x16, #8 */
        vrg_wr32(s->repl + 4u, 0xd61f0200u); /* br x16 */
        vrg_wr32(s->repl + 8u, (uint32_t)gate);
        vrg_wr32(s->repl + 12u, (uint32_t)(gate >> 32));
    }
    (void)include_ps;
}

static uint32_t g_patches_on, g_ps_patched;
static _Atomic uint32_t g_ps_on = 0u;
static int restore_patch_set(void);

static int apply_patch_set(int include_ps)
{
    static const uint32_t base_idx[] = {P_ENQ, P_SMP, P_BLANK, P_STOP, P_BEGIN, P_ACC_A, P_ACC_B};
    static const uint32_t ps_idx[] = {P_PSL, P_PSF};
    VrgSpan spans[9];
    uint32_t n = 0u, i;
    int e;
    if (!g_api || !vrg_readable(k_patch[0].va, 16u)) return -80;
    if (g_nor_session) (void)restore_patch_set();
    if (!preimages_ok(base_idx, 7u)) return -81;
    if (include_ps && !preimages_ok(ps_idx, 2u)) return -82;
    for (i = 0u; i < 7u; ++i) fill_span(&spans[n++], base_idx[i], include_ps);
    if (include_ps) for (i = 0u; i < 2u; ++i) fill_span(&spans[n++], ps_idx[i], include_ps);
    e = nor_apply_spans(spans, n);
    if (e == 0) {
        g_patches_on = 1u;
        g_ps_patched = include_ps ? 1u : 0u;
        atomic_store_explicit(&g_ps_on, include_ps ? 1u : 0u, memory_order_release);
    } else {
        g_patches_on = 0u;
        atomic_store_explicit(&g_ps_on, 0u, memory_order_release);
    }
    return e;
}
static int restore_patch_set(void)
{
    int e = 0;
    if (g_nor_ready && g_nor_session) e = nor_close_session();
    g_patches_on = 0u;
    g_ps_patched = 0u;
    atomic_store_explicit(&g_ps_on, 0u, memory_order_release);
    return e;
}

/* ------------------------------------------------------------------ */
/* chip runtime parameters via Zf VR service request 0x40e7f8b0       */
/* ------------------------------------------------------------------ */
typedef struct {
    uint32_t id, at, bytes, none[3];
    uint64_t from, to;
    uint32_t rest[2];
} VrgVrReq;
_Static_assert(sizeof(VrgVrReq) == 0x30u, "VR request layout");
_Static_assert(offsetof(VrgVrReq, from) == 0x18u && offsetof(VrgVrReq, to) == 0x20u, "VR request pointers");

static VrgVrReq g_vr_req;
static _Alignas(16) uint8_t g_vr_buf[VRG_CHUNK];
static _Atomic uint32_t g_vr_pending = 0u;
static _Atomic uint32_t g_vr_code = 0u;
static _Atomic uint32_t g_vr_status = 0xffffffffu;
static _Atomic uint32_t g_vr_answers = 0u;

static void vrg_vr_done(uint32_t code, const uint32_t *result)
{
    uint32_t st = 0xffffffffu;
    if (result && vrg_readable((uint64_t)(uintptr_t)result, 4u)) st = *result;
    atomic_store_explicit(&g_vr_code, code, memory_order_relaxed);
    atomic_store_explicit(&g_vr_status, st, memory_order_relaxed);
    atomic_store_explicit(&g_vr_answers, atomic_load_explicit(&g_vr_answers, memory_order_relaxed) + 1u, memory_order_relaxed);
    atomic_thread_fence(memory_order_release);
    atomic_store_explicit(&g_vr_pending, 0u, memory_order_release);
}

static int vr_req(int write, uint32_t at, uint32_t n)
{
    typedef uint32_t (*vr_req_fn)(const void *, void (*)(uint32_t, const uint32_t *));
    vr_req_fn fn = (vr_req_fn)(uintptr_t)ZF_VR_REQ_FN;
    uint64_t buf = (uint64_t)(uintptr_t)g_vr_buf;
    uint32_t took = 0u, i;
    if (atomic_load_explicit(&g_vr_pending, memory_order_acquire)) return -34;
    if (!n || n > VRG_CHUNK || at + n > VRG_BLOCK) return -35;
    vrg_zero(&g_vr_req, sizeof g_vr_req);
    g_vr_req.id = write ? 0xf041u : 0xf040u;
    g_vr_req.at = at; g_vr_req.bytes = n;
    if (write) g_vr_req.from = buf; else g_vr_req.to = buf;
    atomic_store_explicit(&g_vr_code, 0u, memory_order_relaxed);
    atomic_store_explicit(&g_vr_status, 0xffffffffu, memory_order_relaxed);
    atomic_thread_fence(memory_order_release);
    atomic_store_explicit(&g_vr_pending, 1u, memory_order_release);
    for (i = 0u; i < 100u && !took; ++i) {
        took = fn(&g_vr_req, vrg_vr_done) & 1u;
        if (!took && g_task_delay) (void)g_task_delay(10u);
    }
    if (took) {
        for (i = 0u; i < 400u && atomic_load_explicit(&g_vr_pending, memory_order_acquire); ++i)
            if (g_task_delay) (void)g_task_delay(5u);
    }
    if (!took) { atomic_store_explicit(&g_vr_pending, 0u, memory_order_release); return -31; }
    if (atomic_load_explicit(&g_vr_pending, memory_order_acquire)) return -32;
    atomic_thread_fence(memory_order_acquire);
    if (atomic_load_explicit(&g_vr_code, memory_order_relaxed) != 0x04290023u ||
        atomic_load_explicit(&g_vr_status, memory_order_relaxed) != 0u) return -33;
    return 0;
}

static const char *vr_err_msg(int e)
{
    switch (e) {
    case -31: return "Stabiliser not ready - try again";
    case -32: return "Stabiliser no answer - restart camera";
    case -33: return "Stabiliser request rejected";
    case -34: return "Stabiliser request still pending - restart camera";
    case -35: return "Stabiliser request range error";
    case -46: return "Stabiliser readback mismatch";
    default: return "Stabiliser request failed";
    }
}

static uint32_t g_have_orig, g_hold_applied, g_slow_applied, g_slow_touched, g_af_applied, g_have_drift;
static const uint8_t k_zero2[2] = {0u, 0u};
static uint8_t g_chip_orig_block[VRG_BLOCK];
static uint8_t g_orig_hold[3][VRG_HOLD_BYTES];
static uint8_t g_orig_drift[2][VRG_DRIFT_BYTES];
static uint8_t g_orig_centre[VRG_CENTRE_BYTES];

static int chip_read_block(uint8_t *block)
{
    uint32_t off;
    for (off = 0u; off < VRG_BLOCK; off += VRG_CHUNK) {
        int e = vr_req(0, off, VRG_CHUNK);
        if (e) return e;
        vrg_copy(block + off, g_vr_buf, VRG_CHUNK);
    }
    return 0;
}
static int chip_write_readback(uint32_t at, const uint8_t *data, uint32_t n)
{
    uint32_t i; int e;
    vrg_copy(g_vr_buf, data, n);
    e = vr_req(1, at, n); if (e) return e;
    vrg_zero(g_vr_buf, n);
    e = vr_req(0, at, n); if (e) return e;
    for (i = 0u; i < n; ++i) if (g_vr_buf[i] != data[i]) return -46;
    return 0;
}
static int chip_save_file(const char *prefix, const uint8_t *data, uint32_t bytes)
{
    char path[48]; uint32_t n, i;
    for (n = 0u; n < 100u; ++n) {
        int r;
        path_indexed(path, sizeof path, prefix, n, ".DAT");
        r = card_exists(path);
        if (r == 1) break;
    }
    if (n >= 100u) return -23;
    path_indexed(path, sizeof path, prefix, n, ".DAT");
    if (!card_write_exact(path, data, bytes)) return -22;
    (void)i;
    return (int32_t)n;
}
static int chip_write_hold_all(int ours, uint32_t *written_mask)
{
    uint32_t axis; int e;
    for (axis = 0u; axis < 3u; ++axis) {
        uint8_t piece[VRG_HOLD_BYTES];
        if (ours) vrg_hold_piece_make_ours(g_orig_hold[axis], piece);
        else vrg_copy(piece, g_orig_hold[axis], VRG_HOLD_BYTES);
        e = chip_write_readback(VRG_HOLD_AT + axis * VRG_AXIS, piece, VRG_HOLD_BYTES);
        if (e) return e;
        if (written_mask) *written_mask |= (1u << axis);
    }
    return 0;
}
static int chip_write_drift_all(int ours)
{
    uint32_t axis; int e;
    for (axis = 0u; axis < 2u; ++axis) {
        uint8_t piece[VRG_DRIFT_BYTES];
        if (ours) vrg_drift_piece_make(g_orig_drift[axis], piece, 1);
        else vrg_copy(piece, g_orig_drift[axis], VRG_DRIFT_BYTES);
        e = chip_write_readback(axis * VRG_AXIS + VRG_DRIFT_AT, piece, VRG_DRIFT_BYTES);
        if (e) return e;
    }
    return 0;
}
static int chip_restore_all(void)
{
    int r = 0, e;
    if (!g_have_orig) return -37;
    if (g_slow_touched) {
        e = chip_write_drift_all(0); if (e) r = e;
    }
    if (g_af_applied) {
        uint8_t w[2]; vrg_copy(w, g_orig_centre, 2u);
        e = chip_write_readback(VRG_CENTRE_AT, w, 2u); if (e && !r) r = e;
    }
    if (g_hold_applied) {
        e = chip_write_hold_all(0, NULL); if (e && !r) r = e;
    }
    if (!r) g_hold_applied = g_slow_applied = g_slow_touched = g_af_applied = 0u;
    return r;
}
static int chip_hold_apply(const char * *msg, int saved_slow_cfg)
{
    int e, zero;
    uint32_t axis;
    uint32_t block[3];
    vrg_zero(block, sizeof block);
    e = chip_read_block(g_chip_orig_block);
    if (e) { *msg = vr_err_msg(e); return -100 + e; }
    if (!vrg_block_id_ok(g_chip_orig_block)) { *msg = "Stabiliser block ID differs"; return -101; }
    if (chip_save_file("A:\\FENESTRA\\VRPAR", g_chip_orig_block, VRG_BLOCK) < 0) {
        *msg = "Could not save VRPAR file"; return -102;
    }
    for (axis = 0u; axis < 3u; ++axis) {
        const uint8_t *piece = g_chip_orig_block + VRG_HOLD_AT + axis * VRG_AXIS;
        if (vrg_hold_piece_check(piece, &zero)) { *msg = "Unexpected stabiliser hold words"; return -103; }
        if (zero) { *msg = "Stabiliser already changed - battery out 5 s"; return -104; }
        if (!vrg_hold_words_sane(piece)) { *msg = "Unexpected stabiliser hold words"; return -109; }
        vrg_copy(g_orig_hold[axis], piece, VRG_HOLD_BYTES);
    }
    {
        const uint8_t *c = g_chip_orig_block + VRG_CENTRE_AT;
        int is_ours;
        if (vrg_centre_check(c, &is_ours) || is_ours) { *msg = "Unexpected stabiliser centre flag"; return -105; }
        vrg_copy(g_orig_centre, c, 2u);
    }
    for (axis = 0u; axis < 2u; ++axis) {
        const uint8_t *piece = g_chip_orig_block + axis * VRG_AXIS + VRG_DRIFT_AT;
        if (vrg_drift_piece_check(piece)) { *msg = "Unexpected stabiliser drift filter"; return -106; }
        vrg_copy(g_orig_drift[axis], piece, VRG_DRIFT_BYTES);
    }
    g_have_orig = 1u; g_have_drift = 1u;
    g_hold_applied = 1u;
    e = chip_write_hold_all(1, NULL);
    if (!e) { g_af_applied = 1u; e = chip_write_readback(VRG_CENTRE_AT, k_zero2, 2u); }
    if (!e && saved_slow_cfg) {
        g_slow_touched = 1u;
        e = chip_write_drift_all(1);
        if (e) { (void)chip_write_drift_all(0); g_slow_touched = 0u; *msg = "Drift filter write failed"; }
        else g_slow_applied = 1u;
    }
    if (e) {
        int re = chip_restore_all();
        if (re) *msg = "Stabiliser restore failed - restart camera";
        else if (!*msg || !**msg) *msg = vr_err_msg(e);
        return -107;
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* hook-facing runtime state (shared with gates and UI task)          */
/* ------------------------------------------------------------------ */
typedef struct { uint64_t x[19]; uint64_t nzcv; } VrgFrame;
_Static_assert(sizeof(VrgFrame) == 160u, "gate frame layout");

static _Atomic uint32_t g_active = 0u;      /* guide On and chip hold active */
static _Atomic uint32_t g_slow_on = 1u;
static _Atomic uint32_t g_sport_norm = 1u;
static _Atomic uint32_t g_ps_setting = 0u;  /* cached DSID 0x06000600 nonzero */
static _Atomic uint32_t g_gain = 0u;

typedef struct {
    uint32_t shots, bursts, expect, have_prev;
    uint32_t lx_blank, lx_end, lx_kept;
    uint32_t log_n;
    uint64_t last_shot, prev_t, burst_t0, last_intake;
    uint32_t cmds, swaps, ps_swaps, reports;
    uint32_t held_planes;
    VrgMotion motion;
    VrgLogEnt log[VRG_LOG_MAX];
} VrgHookState;

static VrgHookState g_hs;
static _Atomic uint32_t g_hs_lock = 0u;
static _Alignas(8) uint32_t g_cmd_rewrite[10];

static int hs_lock(void)
{
    uint32_t i;
    for (i = 0u; i < 200u; ++i) {
        uint32_t expected = 0u;
        if (atomic_compare_exchange_weak_explicit(&g_hs_lock, &expected, 1u,
                                                  memory_order_acquire, memory_order_relaxed))
            return 1;
    }
    return 0;
}
static void hs_unlock(void) { atomic_store_explicit(&g_hs_lock, 0u, memory_order_release); }

static void burst_new(VrgHookState *s, uint64_t now)
{
    s->burst_t0 = now; s->shots = 0u; s->bursts++;
    s->have_prev = 0u; s->lx_end = 0u; s->lx_kept = 0u; s->lx_blank = 0u;
    s->log_n = 0u;
    vrg_motion_reset(&s->motion);
}

/* ---- gate handlers (run in stock firmware task contexts) ---- */
uint64_t vrg_h_enq(VrgFrame *f)
{
    uint32_t cmd, len, w[10], i, kind, item, g;
    uint64_t ptr, now, frq;
    if (!atomic_load_explicit(&g_active, memory_order_acquire)) return 0u;
    if (!f) return 0u;
    cmd = (uint32_t)f->x[0] & 0xffu;
    len = (uint32_t)f->x[1] & 0xffu;
    ptr = f->x[2];
    if (cmd != 0x0bu || len != 40u || !ptr || !vrg_readable(ptr, 40u)) return 0u;
    for (i = 0u; i < 10u; ++i) w[i] = rd32v(ptr + 4u * i);
    now = rd_ticks(); frq = rd_frq(); if (!frq) frq = 1u;
    if (hs_lock()) {
        VrgHookState *s = &g_hs;
        s->cmds++;
        if (s->shots == 1u && s->lx_blank && !s->lx_end && now - s->last_shot > frq * 3u / 10u) {
            s->lx_end = 1u;
        } else {
            if (!s->shots || now - s->last_shot > frq || s->lx_end) burst_new(s, now);
            s->last_shot = now; s->shots++; s->expect = 1u;
        }
        hs_unlock();
    }
    item = atomic_load_explicit(&g_ps_setting, memory_order_relaxed);
    kind = w[2];
    g = atomic_load_explicit(&g_gain, memory_order_relaxed);
    if (!item && kind && w[7]) {
        atomic_store_explicit(&g_gain, w[7], memory_order_relaxed);
        g = w[7];
    }
    if (kind == 2u && atomic_load_explicit(&g_sport_norm, memory_order_acquire)) {
        if (hs_lock()) { g_hs.swaps++; hs_unlock(); }
    } else if (kind == 0u && atomic_load_explicit(&g_ps_on, memory_order_acquire) && item) {
        if (hs_lock()) { g_hs.ps_swaps++; hs_unlock(); }
    } else {
        return 0u;
    }
    for (i = 0u; i < 10u; ++i) g_cmd_rewrite[i] = w[i];
    g_cmd_rewrite[2] = 1u; /* Normal */
    if (!g_cmd_rewrite[7]) g_cmd_rewrite[7] = g ? g : 0x0f0fu;
    atomic_thread_fence(memory_order_release);
    f->x[2] = (uint64_t)(uintptr_t)g_cmd_rewrite;
    return 0u;
}

uint64_t vrg_h_smp(VrgFrame *f)
{
    uint64_t ptr, now, frq;
    int32_t pa, pb;
    if (!atomic_load_explicit(&g_active, memory_order_acquire)) return 0u;
    if (!f || !f->x[0] || !vrg_readable(f->x[0], 0x54u)) return 0u;
    ptr = f->x[0];
    pa = read_s16((const uint8_t *)(uintptr_t)(ptr + 0x22u));
    pb = read_s16((const uint8_t *)(uintptr_t)(ptr + 0x3au));
    now = rd_ticks(); frq = rd_frq(); if (!frq) frq = 1u;
    if (hs_lock()) {
        VrgHookState *s = &g_hs;
        int lx = (!s->expect && s->shots == 1u && s->have_prev && s->lx_blank && !s->lx_end);
        s->last_intake = now; s->reports++;
        if (s->expect || lx) {
            s->expect = 0u;
            if (s->have_prev) {
                uint64_t dt = now - s->prev_t;
                if (dt > frq) dt = frq;
                {
                    uint64_t dt_us = (dt * 1000000ULL) / frq;
                    VrgMotion m = s->motion;
                    vrg_motion_add(&m, pa, pb, (int64_t)dt_us);
                    s->motion = m;
                }
            } else {
                s->motion.prev_a = pa; s->motion.prev_b = pb; s->motion.have_prev = 1;
            }
            s->prev_t = now; s->have_prev = 1u;
            if (s->log_n < VRG_LOG_MAX) {
                VrgLogEnt *e = &s->log[s->log_n++];
                uint64_t tu = (now - s->burst_t0) * 1000000ULL / frq;
                e->t_us = (uint32_t)tu;
                e->pa = (int16_t)pa; e->pb = (int16_t)pb;
                e->x = s->motion.img_x; e->y = s->motion.img_y;
            }
        } else if (s->shots && !s->lx_end && now - s->last_shot > frq / 2u) {
            /* burst quiet period noted; no action */
        }
        hs_unlock();
    }
    return 0u;
}

uint64_t vrg_h_blank(VrgFrame *f)
{
    uint64_t req, par, cb, cb_arg1;
    uint32_t word0, cb_arg0, shots;
    uint64_t last_shot, now, frq;
    if (!atomic_load_explicit(&g_active, memory_order_acquire)) return 0u;
    if (!f || !f->x[0]) return 0u;
    req = f->x[0];
    if (!vrg_readable(req, 0x38u)) return 0u;
    par = rd64v(req + 0x28u);
    if (!par || !vrg_readable(par, 8u) || !vrg_writable(par + 4u, 1u)) return 0u;
    word0 = rd32v(par);
    now = rd_ticks(); frq = rd_frq(); if (!frq) frq = 1u;
    if (word0 != 0u) {
        if (hs_lock()) { g_hs.lx_blank = 0u; hs_unlock(); }
        return 0u; /* show picture: stock handler runs */
    }
    if (hs_lock()) {
        if (!g_hs.shots || now - g_hs.last_shot > frq) {
            g_hs.lx_blank = 1u; g_hs.lx_kept = 0u; hs_unlock();
            return 0u;
        }
        g_hs.lx_blank = 1u; g_hs.lx_kept = 1u;
        shots = g_hs.shots; last_shot = g_hs.last_shot;
        hs_unlock();
    } else {
        return 0u;
    }
    (void)shots; (void)last_shot;
    cb = rd64v(req + 0x18u);
    cb_arg0 = rd32v(req + 0x20u);
    cb_arg1 = rd64v(req + 0x30u);
    *(volatile uint8_t *)(uintptr_t)(par + 4u) = 1u;
    if (cb && vrg_readable(cb, 4u)) ((void (*)(uint32_t, uint64_t))(uintptr_t)cb)(cb_arg0, cb_arg1);
    f->x[0] = 1u;
    return 1u; /* short-circuit original handler, answered as done */
}

uint64_t vrg_h_stop(VrgFrame *f)
{
    uint64_t unit, base, now, frq;
    uint32_t mask, hold;
    if (!atomic_load_explicit(&g_active, memory_order_acquire)) return 0u;
    if (!f) return 0u;
    unit = f->x[0]; mask = (uint32_t)f->x[1];
    if (!(mask & 7u) || !unit || !vrg_readable(unit + 8u, 8u)) return 0u;
    base = rd64v(unit + 8u);
    if (base != ZF_SCREEN_UNIT_BASE) return 0u;
    now = rd_ticks(); frq = rd_frq(); if (!frq) frq = 1u;
    hold = 0u;
    if (hs_lock()) {
        if (g_hs.lx_kept && g_hs.shots && now - g_hs.last_shot <= frq) {
            g_hs.held_planes |= (mask & 7u);
            hold = 1u;
        }
        hs_unlock();
    }
    if (hold) f->x[1] = (uint64_t)(mask & ~7u);
    return 0u;
}

uint64_t vrg_h_begin(VrgFrame *f)
{
    uint64_t unit, base, late;
    uint32_t mask;
    if (!atomic_load_explicit(&g_active, memory_order_acquire)) return 0u;
    if (!f) return 0u;
    unit = f->x[0]; mask = (uint32_t)f->x[1] & 7u;
    if (!mask || !unit || !vrg_readable(unit + 8u, 8u)) return 0u;
    base = rd64v(unit + 8u);
    if (base != ZF_SCREEN_UNIT_BASE) return 0u;
    late = 0u;
    if (hs_lock()) {
        late = (uint64_t)(g_hs.held_planes & mask);
        g_hs.held_planes &= ~mask;
        hs_unlock();
    }
    if (late) vrg_stock_stop(unit, (uint32_t)late);
    return 0u;
}

/* ------------------------------------------------------------------ */
/* persistent settings / UI state                                     */
/* ------------------------------------------------------------------ */
static char g_msg[128];
static int g_cfg_on, g_cfg_ps, g_cfg_sport, g_cfg_slow;
static uint32_t g_cfg_loaded;

static void set_msg(const char *s)
{
    text_set(g_msg, sizeof g_msg, s ? s : "");
    atomic_store_explicit(&g_ui_dirty, 1u, memory_order_release);
}
static int save_cfg(void)
{
    char c[8];
    c[0] = (char)('0' + (g_cfg_on ? 1 : 0));
    c[1] = (char)('0' + (g_cfg_ps ? 1 : 0));
    c[2] = (char)('0' + (g_cfg_sport ? 1 : 0));
    c[3] = (char)('0' + (g_cfg_slow ? 1 : 0));
    c[4] = '\r'; c[5] = '\n'; c[6] = 0; c[7] = 0;
    return card_write_exact("A:\\FENESTRA\\GUIDE.CFG", c, 6u);
}
static int load_cfg(void)
{
    char c[4];
    int r = card_read_exact("A:\\FENESTRA\\GUIDE.CFG", c, 4u);
    if (r < 0) return -1;
    if (r == 0 && (c[0] == '0' || c[0] == '1') && (c[1] == '0' || c[1] == '1') &&
        (c[2] == '0' || c[2] == '1') && (c[3] == '0' || c[3] == '1')) {
        g_cfg_on = c[0] == '1'; g_cfg_ps = c[1] == '1';
        g_cfg_sport = c[2] == '1'; g_cfg_slow = c[3] == '1';
    } else {
        g_cfg_on = 0; g_cfg_ps = 0; g_cfg_sport = 1; g_cfg_slow = 1;
    }
    atomic_store_explicit(&g_sport_norm, g_cfg_sport ? 1u : 0u, memory_order_release);
    atomic_store_explicit(&g_slow_on, g_cfg_slow ? 1u : 0u, memory_order_release);
    g_cfg_loaded = 1u;
    return 0;
}

static int guide_apply_on(void)
{
    const char *why = "";
    int e;
    set_msg("Applying...");
    if (!preimages_ok((const uint32_t[]){P_ENQ,P_SMP,P_BLANK,P_STOP,P_BEGIN,P_ACC_A,P_ACC_B}, 7u)) {
        g_cfg_on = 0;
        set_msg("Firmware differs - not installed"); return -91;
    }
    if (g_cfg_ps && !preimages_ok((const uint32_t[]){P_PSL,P_PSF}, 2u)) {
        g_cfg_on = 0;
        set_msg("Firmware differs (pixel shift) - not installed"); return -92;
    }
    e = apply_patch_set(g_cfg_ps ? 1 : 0);
    if (e) { g_cfg_on = 0; set_msg("Code patch failed"); return -93; }
    e = chip_hold_apply(&why, g_cfg_slow ? 1 : 0);
    if (e) {
        int pe = restore_patch_set();
        g_cfg_on = 0;
        if (pe) set_msg("Code restore failed - restart camera");
        else set_msg(why && *why ? why : "Stabiliser not changed");
        return -95;
    }
    atomic_store_explicit(&g_active, 1u, memory_order_release);
    g_cfg_on = 1;
    (void)save_cfg();
    set_msg("On");
    return 0;
}

static int guide_apply_off(void)
{
    int e1 = 0, e2 = 0;
    if (!atomic_load_explicit(&g_active, memory_order_acquire) && !g_patches_on) {
        g_cfg_on = 0; (void)save_cfg(); set_msg("Off"); return 0;
    }
    atomic_store_explicit(&g_active, 0u, memory_order_release);
    e1 = chip_restore_all();
    e2 = restore_patch_set();
    g_cfg_on = 0;
    if (e1) {
        set_msg("Stabiliser chip not restored - Take the battery out 5 s");
        (void)save_cfg(); return -60;
    }
    if (e2) { set_msg("Could not turn off - Take the battery out 5 s"); (void)save_cfg(); return -61; }
    g_have_orig = 0u; g_hold_applied = g_slow_applied = g_slow_touched = g_af_applied = 0u;
    (void)save_cfg();
    set_msg("Off");
    return 0;
}

static int guide_ps_apply(int on)
{
    int e;
    if (!atomic_load_explicit(&g_active, memory_order_acquire)) {
        g_cfg_ps = on ? 1 : 0; (void)save_cfg(); return 0;
    }
    e = apply_patch_set(on ? 1 : 0);
    if (e) {
        const char *why = "Shift command not changed";
        (void)apply_patch_set(g_cfg_ps ? 1 : 0);
        set_msg(why);
        return e;
    }
    g_cfg_ps = on ? 1 : 0;
    (void)save_cfg();
    set_msg("On");
    return 0;
}

static int guide_slow_apply(int on)
{
    int e;
    if (!atomic_load_explicit(&g_active, memory_order_acquire)) {
        g_cfg_slow = on ? 1 : 0; (void)save_cfg(); return 0;
    }
    if (!g_have_drift) { set_msg("Drift filter state unknown"); return -71; }
    e = chip_write_drift_all(on ? 1 : 0);
    if (e) { set_msg("Drift filter write failed"); return e; }
    g_slow_applied = on ? 1u : 0u;
    g_cfg_slow = on ? 1 : 0;
    (void)save_cfg();
    set_msg("On");
    return 0;
}

static int save_record_file(void)
{
    static uint8_t buf[4096];
    VrgBurstSummary s;
    uint32_t total, n, i;
    char path[48];
    vrg_zero(&s, sizeof s);
    if (hs_lock()) {
        s.shots = g_hs.shots; s.bursts = g_hs.bursts; s.log_n = g_hs.log_n;
        s.img_x = g_hs.motion.img_x; s.img_y = g_hs.motion.img_y;
        s.max_x = g_hs.motion.max_x; s.max_y = g_hs.motion.max_y;
        s.dot_x = g_hs.motion.dot_x; s.dot_y = g_hs.motion.dot_y;
        for (i = 0u; i < g_hs.log_n && i < VRG_LOG_MAX; ++i) s.log[i] = g_hs.log[i];
        hs_unlock();
    } else {
        set_msg("Not saved: busy"); return -2;
    }
    if (!s.log_n && !s.shots) { set_msg("Not saved: no burst yet"); return -1; }
    total = vrg_record_build(&s, buf, (uint32_t)sizeof buf);
    if (!total) { set_msg("Not saved: record build failed"); return -3; }
    for (n = 0u; n < 100u; ++n) {
        int r;
        path_indexed(path, sizeof path, "A:\\FENESTRA\\GUIDE", n, ".DAT");
        r = card_exists(path);
        if (r == 1) break;
    }
    if (n >= 100u) { set_msg("Not saved: delete old GUIDE files"); return -23; }
    /* rebuild because card_read_exact used buf tail (harmless) */
    total = vrg_record_build(&s, buf, (uint32_t)sizeof buf);
    path_indexed(path, sizeof path, "A:\\FENESTRA\\GUIDE", n, ".DAT");
    if (!card_write_exact(path, buf, total)) { set_msg("Not saved: card write failed"); return -21; }
    {
        char m[64];
        text_set(m, sizeof m, "Saved GUIDE");
        text_u32(m, sizeof m, n);
        text_append(m, sizeof m, ".DAT");
        set_msg(m);
    }
    return (int)n;
}

static void keeper_tick(void)
{
    uint64_t now, frq;
    uint8_t piece[VRG_HOLD_BYTES];
    int e, zero;
    if (!atomic_load_explicit(&g_active, memory_order_acquire) || !g_have_orig) return;
    if (atomic_load_explicit(&g_vr_pending, memory_order_acquire)) return;
    now = rd_ticks(); frq = rd_frq(); if (!frq) frq = 1u;
    if (hs_lock()) {
        uint32_t shots = g_hs.shots; uint64_t last = g_hs.last_shot;
        int recent = shots && now - last < frq / 2u;
        hs_unlock();
        if (recent) return;
    }
    /* check axis 0 hold piece (cheap, authoritative piece 0) */
    e = vr_req(0, VRG_HOLD_AT, VRG_HOLD_BYTES);
    if (e) { if (e != -31) set_msg(vr_err_msg(e)); return; }
    vrg_copy(piece, g_vr_buf, VRG_HOLD_BYTES);
    if (vrg_hold_piece_check(piece, &zero)) { set_msg("Chip parameters unknown - keeper stopped"); return; }
    if (zero) return; /* ours still in place */
    /* all words nonzero (chip reloaded its own block) or mixed? */
    if (vrg_hold_words_sane(piece) && g_hold_applied) {
        (void)chip_write_hold_all(1, NULL);
        (void)chip_write_readback(VRG_CENTRE_AT, k_zero2, 2u);
        if (g_slow_applied) (void)chip_write_drift_all(1);
        set_msg("On (chip parameters re-applied)");
    } else {
        set_msg("Chip parameters unexpected - keeper stopped");
    }
}

/* ------------------------------------------------------------------ */
/* UI page                                                            */
/* ------------------------------------------------------------------ */
enum { CTL_ROOT = 1u, CTL_ON, CTL_PS, CTL_SPORT, CTL_SLOW, CTL_SAVE, CTL_STATUS };

static int ui_put_control(uint32_t id, uint32_t parent, uint32_t kind, uint32_t flags,
                          const char *label, const char *text, uint32_t value)
{
    FxUiControl c; FxResult r;
    if (!g_api) return 0;
    vrg_zero(&c, sizeof c);
    c.abi = FX_UI_CONTROL_ABI;
    c.bytes = (uint32_t)sizeof c;
    c.id = id; c.parent = parent; c.kind = kind; c.flags = flags; c.value = value;
    text_set(c.label, (uint32_t)sizeof c.label, label);
    text_set(c.text, (uint32_t)sizeof c.text, text ? text : "");
    r = fx_native_ui_put(g_api, &c);
    return r == FX_OK ? 1 : 0;
}

static int g_scene_shown;
static VrgCmd g_last_cmds[VRG_MAX_CMDS];
static uint32_t g_last_count;
static uint32_t g_overlay_tick;

static void build_status(char *out, uint32_t cap)
{
    text_set(out, cap, g_msg);
    if (!out[0]) {
        if (atomic_load_explicit(&g_active, memory_order_acquire)) text_set(out, cap, "On");
        else text_set(out, cap, "Ready - Off");
    }
    if (atomic_load_explicit(&g_active, memory_order_acquire)) {
        VrgHookState snap;
        int ok = hs_lock();
        if (ok) {
            snap = g_hs; hs_unlock();
            text_append(out, cap, " r");
            text_u32(out, cap, snap.reports);
            text_append(out, cap, " s");
            text_u32(out, cap, snap.cmds);
            text_append(out, cap, " w");
            text_u32(out, cap, snap.swaps + snap.ps_swaps);
        }
    }
}

static void put_all_controls(void)
{
    char label[256];
    char status[128];
    int ok = 1;
    build_status(status, sizeof status);
    ok = ok && ui_put_control(CTL_ROOT, 0u, FX_UI_PAGE,
                              FX_UI_ROOT | FX_UI_VISIBLE | FX_UI_ENABLED,
                              "VR Guide v1.0", "Zf C3.01 handheld guide", 0u);
    text_set(label, sizeof label, "Guide (box+dot+VR hold): ");
    text_append(label, sizeof label, g_cfg_on ? "On" : "Off");
    ok = ok && ui_put_control(CTL_ON, CTL_ROOT, FX_UI_ACTION,
                              FX_UI_VISIBLE | FX_UI_ENABLED, label, "", 0u);
    text_set(label, sizeof label, "Steady pixel shift: ");
    text_append(label, sizeof label, g_cfg_ps ? "On" : "Off");
    ok = ok && ui_put_control(CTL_PS, CTL_ROOT, FX_UI_ACTION,
                              FX_UI_VISIBLE | FX_UI_ENABLED, label, "", 0u);
    text_set(label, sizeof label, "Sport exposure as Normal: ");
    text_append(label, sizeof label, g_cfg_sport ? "On" : "Off");
    ok = ok && ui_put_control(CTL_SPORT, CTL_ROOT, FX_UI_ACTION,
                              FX_UI_VISIBLE | FX_UI_ENABLED, label, "", 0u);
    text_set(label, sizeof label, "Slow drift filter: ");
    text_append(label, sizeof label, g_cfg_slow ? "On" : "Off");
    ok = ok && ui_put_control(CTL_SLOW, CTL_ROOT, FX_UI_ACTION,
                              FX_UI_VISIBLE | FX_UI_ENABLED, label, "", 0u);
    ok = ok && ui_put_control(CTL_SAVE, CTL_ROOT, FX_UI_ACTION,
                              FX_UI_VISIBLE | FX_UI_ENABLED, "Save last burst record", "", 0u);
    ok = ok && ui_put_control(CTL_STATUS, CTL_ROOT, FX_UI_DIALOG,
                              FX_UI_VISIBLE, "Status", status, 0u);
    atomic_store_explicit(&g_ui_dirty, ok ? 0u : 1u, memory_order_release);
}

static void handle_ui_event(const FxUiEvent *e)
{
    int act, chg;
    if (!e) return;
    act = (e->event == FX_INPUT_ACTIVATE);
    chg = (e->event == FX_INPUT_CHANGE);
    if (!act && !chg) return;
    switch (e->control) {
    case CTL_ON:
        if (act || chg) {
            if (g_cfg_on) (void)guide_apply_off();
            else (void)guide_apply_on();
        }
        break;
    case CTL_PS:
        if (act || chg) (void)guide_ps_apply(g_cfg_ps ? 0 : 1);
        break;
    case CTL_SPORT:
        if (act || chg) {
            g_cfg_sport = g_cfg_sport ? 0 : 1;
            atomic_store_explicit(&g_sport_norm, g_cfg_sport ? 1u : 0u, memory_order_release);
            (void)save_cfg();
            set_msg(g_cfg_on ? "On" : "Off");
        }
        break;
    case CTL_SLOW:
        if (act || chg) (void)guide_slow_apply(g_cfg_slow ? 0 : 1);
        break;
    case CTL_SAVE:
        if (act) (void)save_record_file();
        break;
    default:
        break;
    }
    atomic_store_explicit(&g_ui_dirty, 1u, memory_order_release);
}

static void poll_ui_events(void)
{
    uint32_t n;
    if (!g_api) return;
    for (n = 0u; n < 16u; ++n) {
        const uint64_t args[4] = {(uint64_t)FX_UI_POLL, 0u, 0u, 0u};
        FxServiceReply rep; FxResult r; FxUiEvent e;
        vrg_zero(&rep, sizeof rep);
        r = fx_native_request(g_api, (uint32_t)FX_S_UI, args, NULL, 0u, &rep);
        if (r != FX_OK || rep.bytes < sizeof(e)) break;
        vrg_zero(&e, sizeof e); vrg_copy(&e, rep.data, sizeof e);
        handle_ui_event(&e);
    }
}

static void overlay_tick(void)
{
    uint64_t now, frq;
    uint32_t recent = 0u;
    VrgCmd cmds[VRG_MAX_CMDS];
    uint32_t n;
    if (!g_scene_ready) return;
    now = rd_ticks(); frq = rd_frq(); if (!frq) frq = 1u;
    if (atomic_load_explicit(&g_active, memory_order_acquire) && hs_lock()) {
        recent = (g_hs.reports && now - g_hs.last_intake <= frq / 2u) ? 1u : 0u;
        if (recent) {
            int inside = (g_hs.motion.img_x >= -VRG_LIMIT_PX && g_hs.motion.img_x <= VRG_LIMIT_PX &&
                          g_hs.motion.img_y >= -VRG_LIMIT_PX && g_hs.motion.img_y <= VRG_LIMIT_PX);
            n = vrg_build_scene(g_hs.motion.dot_x, g_hs.motion.dot_y, inside, cmds, VRG_MAX_CMDS);
        } else n = 0u;
        hs_unlock();
    } else n = 0u;
    if (!recent || !n) {
        if (g_scene_shown) { (void)scene_hide(); g_scene_shown = 0; g_last_count = 0u; }
        return;
    }
    g_overlay_tick++;
    {
        int same = (g_scene_shown && n == g_last_count &&
                    vrg_eq(cmds, g_last_cmds, n * (uint32_t)sizeof(VrgCmd)));
        int alive = 1;
        if (same && (g_overlay_tick % 10u) != 0u) return;
        if (same) alive = scene_alive();
        if (same && alive != 0) return;
    }
    if (scene_submit(cmds, n)) {
        g_scene_shown = 1;
        g_last_count = n;
        vrg_copy(g_last_cmds, cmds, n * (uint32_t)sizeof(VrgCmd));
    } else {
        g_scene_shown = 0; g_last_count = 0u;
    }
}

static void ui_task_main(void *arg)
{
    uint32_t tick = 0u;
    int startup_done = 0;
    (void)arg;
    if (g_task_delay) (void)g_task_delay(200u);
    for (;;) {
        if (atomic_load_explicit(&g_stopping, memory_order_acquire)) {
            if (atomic_load_explicit(&g_active, memory_order_acquire) || g_patches_on)
                (void)guide_apply_off();
            if (g_task_delay) (void)g_task_delay(50u);
            continue;
        }
        ++tick;
        if ((tick % 20u) == 0u) {
            if (!g_nor_ready) (void)nor_open();
            if (!g_scene_ready) (void)scene_open();
        }
        if (tick >= 100u && !startup_done) {
            if (load_cfg() == 0 || tick >= 260u) {
                if (!g_cfg_loaded) {
                    g_cfg_on = 0; g_cfg_ps = 0; g_cfg_sport = 1; g_cfg_slow = 1;
                    atomic_store_explicit(&g_sport_norm, 1u, memory_order_release);
                    atomic_store_explicit(&g_slow_on, 1u, memory_order_release);
                    g_cfg_loaded = 1u;
                }
                startup_done = 1;
                atomic_store_explicit(&g_ui_dirty, 1u, memory_order_release);
                if (g_cfg_on) (void)guide_apply_on();
            }
        }
        if (g_cfg_loaded && atomic_load_explicit(&g_active, memory_order_acquire)) {
            if ((tick % 4u) == 0u) {
                int32_t val = ((int32_t (*)(uint32_t))(uintptr_t)ZF_SETTING_GETTER)(ZF_PS_DSID);
                if (val >= 0 && val <= 64) atomic_store_explicit(&g_ps_setting, (uint32_t)val, memory_order_relaxed);
            }
            if ((tick % 6u) == 0u) keeper_tick();
        }
        overlay_tick();
        if (atomic_load_explicit(&g_ui_dirty, memory_order_acquire)) put_all_controls();
        poll_ui_events();
        if (atomic_load_explicit(&g_ui_dirty, memory_order_acquire)) put_all_controls();
        if (g_task_delay) (void)g_task_delay(50u);
    }
}

static int resolve_fn(const char *name, uintptr_t *out)
{
    FxBindingInfo info; FxResult r;
    if (!g_api || !name || !out) return 0;
    vrg_zero(&info, sizeof info);
    r = g_api->resolve(g_api->context, name, 1u, &info);
    if (r != FX_OK || info.kind != FX_BIND_FUNCTION || info.address == 0u) return 0;
    *out = (uintptr_t)info.address;
    return 1;
}

static FxResult vrg_notify(void *context, uint32_t event)
{
    (void)context; (void)event;
    atomic_store_explicit(&g_stopping, 1u, memory_order_release);
    return FX_OK;
}

int fenestra_native_entry(const FxNativeBootstrap *api, FxNativeExports *exports)
{
    uintptr_t addr;
    int32_t tid, started;
    if (!api || !exports || api->abi != FX_RESIDENT_ABI || api->bytes < sizeof(*api) ||
        exports->bytes < FX_NATIVE_EXPORTS_V1_BYTES ||
        !vrg_eq(api->target, k_target_sha256, 32u)) return FX_CAPABILITY;
    g_api = api;
    if (!resolve_fn("rtos.task.create", &addr)) return FX_CAPABILITY;
    g_task_create = (task_create_fn)addr;
    if (!resolve_fn("rtos.task.resume", &addr)) return FX_CAPABILITY;
    g_task_resume = (task_resume_fn)addr;
    if (!resolve_fn("rtos.task.delay", &addr)) return FX_CAPABILITY;
    g_task_delay = (task_delay_fn)addr;
    if (resolve_fn("camera.card.open", &addr)) g_card_open = (card_open_fn)addr;
    if (resolve_fn("camera.card.read", &addr)) g_card_read = (card_read_fn)addr;
    if (resolve_fn("camera.card.write", &addr)) g_card_write = (card_write_fn)addr;
    if (resolve_fn("camera.card.close", &addr)) g_card_close = (card_close_fn)addr;
    vrg_zero(&g_hs, sizeof g_hs);
    vrg_motion_reset(&g_hs.motion);
    atomic_store_explicit(&g_active, 0u, memory_order_release);
    g_cfg_on = 0; g_cfg_ps = 0; g_cfg_sport = 1; g_cfg_slow = 1;
    atomic_store_explicit(&g_sport_norm, 1u, memory_order_release);
    atomic_store_explicit(&g_slow_on, 1u, memory_order_release);
    atomic_store_explicit(&g_ui_dirty, 1u, memory_order_release);
    atomic_store_explicit(&g_stopping, 0u, memory_order_release);
    vrg_zero(&g_task, sizeof g_task);
    g_task.entry = (uintptr_t)(void (*)(void *))ui_task_main;
    g_task.priority = 28u;
    g_task.stack_bytes = (uint64_t)sizeof(g_task_stack);
    g_task.stack = (uintptr_t)g_task_stack;
    g_task.processor = 1u;
    g_task.affinity = 0xffffffffu;
    tid = g_task_create(&g_task);
    if (tid < 1) return FX_IO;
    started = g_task_resume(tid);
    if (started != 0) return FX_IO;
    g_task_id = tid;
    exports->abi = FX_RESIDENT_ABI;
    exports->bytes = (uint32_t)sizeof(*exports);
    exports->purpose = FX_MODULE_APP;
    exports->flags = 0u;
    exports->context = NULL;
    exports->notify = vrg_notify;
    return 0;
}
