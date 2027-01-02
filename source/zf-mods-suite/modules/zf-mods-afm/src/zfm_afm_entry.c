/* SPDX-License-Identifier: GPL-3.0-only */
/* Fenestra v1.0 native v4 module: zfm_afm.wlm + zfm_afm.bin (Phase 4: 33-afmodels).
 *  - Zero Pool 0 ('General') heap payload allocation & zero XIP shadow pages.
 *  - Hooks only 3 Stage-4 DDR `bl` sites via 4 KiB RWX trampoline at 0x48180000:
 *      0x40c932f4 (XM6 DSP loader: DSP_0 / DSP_1 -> 0x40cabe84)
 *      0x40c9be20 (IPU PCNNP bulk loader        -> 0x40cac328)
 *      0x40c9c170 (IPU PCNNP single-slot loader -> 0x40cac328)
 *  - Streams optimized AF model diffs directly into permanent DSP/IPU DRAM slots
 *    using <= 511 B card reads, verifying orig_sha256 before and repl_sha256 after.
 *  - Automatic fail-closed stock ROM DMA rollback on any I/O or integrity failure.
 *  - Synchronous catch-up pass if any slot already loaded before Create2nd.
 */
#include <stdint.h>
#include "fenestra_native_sdk.h"
#include "fenestra_native_rtos.h"
#include "fenestra_platform.h"
#include "fenestra_resources.h"
#include "fenestra_mapping.h"
#include "fenestra_machine.h"
#include "zfm_stream.h"
#include "zfm_afm_pin.h"

#define PTR(a) ((void *)(uintptr_t)(a))
#define AFM_PAGE_BYTES     4096u
#define AFM_MAP_ATTR_RWX(a) (((uint32_t)(a) & ~3u) | 2u)
#define AFM_CARD_READ_MAX  511u

#define ZF_CARD_READ_VA    UINT64_C(0x402e67ec)
#define AFM_DMA_LINE       64u
#define AFM_DMA_SECTOR     512u
#define AFM_DMA_WINDOW     65536u
#define AFM_DMA_POOL_BYTES (AFM_DMA_WINDOW + 2u * AFM_DMA_LINE)
#define ZF_POOL_GET_VA     UINT64_C(0x40ca0b24)
#define ZF_POOL_PUT_VA     UINT64_C(0x40ca0cd4)
#define ZF_POOL_LO         UINT64_C(0xa14c00000)
#define ZF_POOL_HI         UINT64_C(0xa15bff000)
#define ZF_CACHE_CLEAN_VA  UINT64_C(0x40d30e58)
#define ZF_CACHE_INV_VA    UINT64_C(0x40d30dd0)
#define ZF_CACHE_CINV_VA   UINT64_C(0x40d30d48)

#define AFM_SLOT_COUNT     7u
#define AFM_REC_COUNT      39u
#define AFM_META_RAW_BYTES (64u + AFM_SLOT_COUNT * 64u + AFM_REC_COUNT * 80u + AFM_REC_COUNT * 4u)
#define AFM_META_BYTES     4096u

#define AFM_DRAM_LO        UINT64_C(0x0a00000000)
#define AFM_DRAM_HI        UINT64_C(0x0a03000000)

#define AFM_STOCK_DSP_COPY UINT64_C(0x40cabe84)
#define AFM_STOCK_IPU_COPY UINT64_C(0x40cac328)

#define AFM_DSP_POOL_PTR   UINT64_C(0x0a02f94210)
#define AFM_DSP_FLAGS_PTR  UINT64_C(0x0a02f94218)
#define AFM_DSP_BOOTED_PTR UINT64_C(0x0a02f9421e)
#define AFM_DSP0_OFF       UINT64_C(0x00c70000)
#define AFM_DSP1_OFF       UINT64_C(0x00df0000)

/* Verified Nikon Zf C3.01 IPU service mutex & lock/unlock routines (eg.bin). */
#define ZF_MTX_IPUSVC_VA   UINT64_C(0x0a02fb1278)
#define ZF_MTX_TRYLOCK_VA  UINT64_C(0x40d31b28)
#define ZF_MTX_UNLOCK_VA   UINT64_C(0x40d31af0)
#define ZF_MTX_LOCK_W0     UINT32_C(0xa9bf7bf3)
#define ZF_MTX_LOCK_W1     UINT32_C(0xb9400000)
#define ZF_MTX_UNLOCK_W0   UINT32_C(0xf81f0ffe)
#define ZF_MTX_UNLOCK_W1   UINT32_C(0xb9400000)

#define AFM_IPU_POOL_PTR   UINT64_C(0x0a02fb3fa8)
#define AFM_IPU_DIR_PTR    UINT64_C(0x0a02fb4028)
#define AFM_PCNNP_TBL_VA   UINT64_C(0x0a02813180)
#define AFM_PCNNP_STS_VA   UINT64_C(0x0a02813270)

typedef int32_t  (*AfmOpenFn)(const char *, uint32_t, uint32_t);
typedef uint32_t (*AfmReadFn)(int32_t, void *, uint32_t, uint32_t *);
typedef uint32_t (*AfmCloseFn)(int32_t);
typedef uint32_t (*AfmSeek64Fn)(int32_t, int64_t, uint32_t, uint64_t *);
typedef uint32_t (*AfmDspCopyFn)(uint64_t dst, uint64_t src, uint32_t len);
typedef uint32_t (*AfmIpuCopyFn)(uint32_t ch, uint64_t dst, uint64_t src, uint32_t len);
typedef int32_t  (*AfmMtxTryLockFn)(const volatile uint32_t *mtx, int32_t timeout);
typedef void     (*AfmMtxUnlockFn)(const volatile uint32_t *mtx);

typedef struct {
    uint8_t  magic[4];
    uint32_t version;
    uint32_t slot_count;
    uint32_t record_count;
    uint32_t file_bytes;
    uint32_t reserved[3];
    uint8_t  target_sha256[32];
} AfmHeader;

typedef struct {
    uint64_t rom_base;
    uint32_t rom_len;
    uint32_t slot_kind;   /* 0=DSP_0, 1=DSP_1, 2=PCNNP */
    uint32_t slot_index;  /* DSP flag idx (4/5) or PCNNP idx (0/3/8/4/9) */
    uint32_t first_rec;
    uint32_t rec_count;
    uint32_t reserved;
    uint8_t  slot_sha256[32];
} AfmSlotDesc;

typedef struct {
    uint32_t slot_offset;
    uint32_t bytes;
    uint32_t file_off;
    uint32_t orig_crc32;
    uint8_t  orig_sha256[32];
    uint8_t  repl_sha256[32];
} AfmRecDesc;

_Static_assert(sizeof(AfmHeader) == 64u, "AfmHeader size");
_Static_assert(sizeof(AfmSlotDesc) == 64u, "AfmSlotDesc size");
_Static_assert(sizeof(AfmRecDesc) == 80u, "AfmRecDesc size");
_Static_assert(AFM_META_RAW_BYTES == 3788u, "AFM2 meta raw size");

static const FxNativeBootstrap *g_api;
static int32_t (*g_task_create)(const FxRtosNativeTask *);
static int32_t (*g_task_resume)(int32_t);
static int32_t (*g_task_delay)(uint32_t);
static uint64_t (*g_translate)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t);
static AfmOpenFn   g_open_fn;
static AfmReadFn   g_read_fn;
static AfmCloseFn  g_close_fn;
static AfmSeek64Fn g_seek64_fn;

static volatile uint32_t g_stop;
static volatile uint32_t g_restored;
static char g_afm_drive = 'A';
static uint32_t g_err_stage;
static uint32_t g_err_rc;
static uint32_t g_ready;
static uint32_t g_hooks_ok;
static uint32_t g_private_roots;
static uint32_t g_attrs;
static uint64_t g_mem_h, g_map_h, g_mach_h;
static uint64_t g_tramp_buf, g_tramp_native, g_tramp_pa;

static AfmHeader   g_hdr;
static AfmSlotDesc g_slots[AFM_SLOT_COUNT];
static AfmRecDesc  g_recs[AFM_REC_COUNT];
static uint32_t    g_repl_crc32[AFM_REC_COUNT];

typedef struct {
    int32_t  fd;
    uint8_t *dma_raw;
    uint8_t *dma_win;
    uint32_t pos;       /* logical byte position already consumed by caller */
    uint32_t file_pos;  /* physical file cursor on sdcard fd */
    uint32_t win_off;
    uint32_t win_len;
    _Alignas(64) uint8_t rbuf_dma[640];
} AfmDmaStream;

static volatile uint32_t g_slot_state[AFM_SLOT_COUNT]; /* 0=idle, 1=busy, 2=done */
static volatile uint64_t g_slot_dram[AFM_SLOT_COUNT];
static volatile uint32_t g_slot_len[AFM_SLOT_COUNT];
static volatile uint32_t g_slot_pending[AFM_SLOT_COUNT];
static volatile uint32_t g_dsp_ok;
static volatile uint32_t g_ipu_ok;
static volatile uint32_t g_recs_ok;
static volatile uint32_t g_fail_cnt;
static volatile uint32_t g_last_err_slot;
static volatile uint32_t g_last_err_code;

static ZfpRollbackSlot g_rb_slots[8];
static uint8_t         g_rb_bytes[64];
static ZfmStreamCfg    g_rb_cfg;
static ZfmStreamState  g_rb_st;
static FxUiControl     g_ctrl;

static const uint8_t k_zf_c301_id[32] = {
    0x68, 0x91, 0xed, 0xd2, 0x2d, 0x9a, 0x40, 0x04,
    0x2e, 0x47, 0x18, 0x48, 0x0d, 0x29, 0x08, 0x26,
    0x82, 0xbb, 0xd1, 0x2a, 0xea, 0x17, 0x2c, 0x51,
    0xf4, 0xf1, 0x64, 0xb9, 0x7f, 0x74, 0xfe, 0x08,
};

/* ---- Scalar freestanding helpers ---- */
static void cpy_b(void *dst, const void *src, uint32_t n)
{
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    for (uint32_t i = 0u; i < n; ++i) d[i] = s[i];
}
static void copy_dram_fast(uintptr_t dst, const uint8_t *src, uint32_t n)
{
    uint32_t i = 0u;
    if (((dst | (uintptr_t)src) & 7u) == 0u) {
        volatile uint64_t *d64 = (volatile uint64_t *)dst;
        const uint64_t *s64 = (const uint64_t *)src;
        uint32_t words = n >> 3u;
        for (uint32_t w = 0u; w < words; ++w) d64[w] = s64[w];
        i = words << 3u;
    }
    volatile uint8_t *outp = (volatile uint8_t *)dst;
    for (; i < n; ++i) outp[i] = src[i];
}
static void zero_b(void *dst, uint32_t n)
{
    uint8_t *d = (uint8_t *)dst;
    for (uint32_t i = 0u; i < n; ++i) d[i] = 0u;
}
static int eq_b(const uint8_t *a, const uint8_t *b, uint32_t n)
{
    uint32_t diff = 0u;
    for (uint32_t i = 0u; i < n; ++i) diff |= (uint32_t)(a[i] ^ b[i]);
    return diff == 0u;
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
static void build_card_path_drv(char out[96], char drv, const char *filename)
{
    out[0] = drv;
    out[1] = ':';
    out[2] = '\\';
    const char *pfx = "FENESTRA\\";
    uint32_t p = 3u;
    while (*pfx && p < 95u) out[p++] = *pfx++;
    for (uint32_t i = 0u; filename[i] && p < 95u; ++i) out[p++] = filename[i];
    out[p] = '\0';
}

static FxResult fail_at(uint32_t stage, FxResult rc)
{
    if (!g_err_stage) { g_err_stage = stage; g_err_rc = (uint32_t)rc; }
    return rc;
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
        rq.mapping.bytes = AFM_PAGE_BYTES;
        rq.mapping.attributes = AFM_MAP_ATTR_RWX(g_attrs);
    }
    if (g_private_roots) {
        subop = (op == FX_MAPPING_MAP) ? FX_MAPPING_MAP_ROOT : FX_MAPPING_TRANSLATE_ROOT;
        len = (uint32_t)sizeof(rq);
    }
    return bind_call(g_map_h, subop, &rq, len, rep);
}

static uint8_t *afm_pool_get(uint32_t n)
{
    return (uint8_t *)((void *(*)(uint32_t))(uintptr_t)ZF_POOL_GET_VA)(n);
}
static void afm_pool_put(uint8_t *p)
{
    ((void (*)(void *))(uintptr_t)ZF_POOL_PUT_VA)(p);
}
static int afm_pool_range(uintptr_t p)
{
    return p >= (uintptr_t)ZF_POOL_LO &&
           p <= (uintptr_t)(ZF_POOL_HI - AFM_DMA_POOL_BYTES) &&
           ((p & (AFM_DMA_LINE - 1u)) == 0u);
}
static void afm_dma_cache(uint64_t op, uint8_t *p, uint32_t n)
{
    ((void (*)(void *, uint32_t))(uintptr_t)op)(p, n);
}

/* ---- ARMv8 hardware CRC-32 (IEEE 802.3) with nibble fallback ---- */
#if defined(__aarch64__) && defined(__clang__) && \
    (!defined(__BYTE_ORDER__) || __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__) && \
    __has_builtin(__builtin_arm_rsr64)
#define AFM_HW_CRC32 1
typedef uint64_t AfmCrcWord64 __attribute__((__may_alias__));
__attribute__((target("crc"), noinline))
static uint32_t afm_crc32_hw_step(uint32_t crc, const uint8_t *p, uint32_t n)
{
    while (n && ((uintptr_t)p & 7u)) { crc = __builtin_arm_crc32b(crc, *p++); --n; }
    for (; n >= 8u; p += 8u, n -= 8u)
        crc = __builtin_arm_crc32d(crc, *(const AfmCrcWord64 *)(const void *)p);
    while (n--) crc = __builtin_arm_crc32b(crc, *p++);
    return crc;
}
#endif

static uint32_t afm_crc32_step(uint32_t crc, const void *data, uint32_t n)
{
    if (!n) return crc;
    const uint8_t *p = (const uint8_t *)data;
#ifdef AFM_HW_CRC32
    if ((__builtin_arm_rsr64("id_aa64isar0_el1") >> 16u) & 15u)
        return afm_crc32_hw_step(crc, p, n);
#endif
    static const uint32_t tbl[16] = {
        0x00000000u, 0x1db71064u, 0x3b6e20c8u, 0x26d930acu,
        0x76dc4190u, 0x6b6b51f4u, 0x4db26158u, 0x5005713cu,
        0xedb88320u, 0xf00f9344u, 0xd6d6a3e8u, 0xcb61b38cu,
        0x9b64c2b0u, 0x86d3d2d4u, 0xa00ae278u, 0xbdbdf21cu
    };
    for (uint32_t i = 0u; i < n; ++i) {
        crc ^= p[i];
        crc = (crc >> 4u) ^ tbl[crc & 15u];
        crc = (crc >> 4u) ^ tbl[crc & 15u];
    }
    return crc;
}

static uint32_t afm_crc32_buf(const void *data, uint32_t n)
{
    return ~afm_crc32_step(UINT32_C(0xffffffff), data, n);
}

static void afm_stream_close(AfmDmaStream *st)
{
    if (!st) return;
    if (st->dma_raw) { afm_pool_put(st->dma_raw); st->dma_raw = (uint8_t *)0; st->dma_win = (uint8_t *)0; }
    if (st->fd >= 0) { (void)g_close_fn(st->fd); st->fd = -1; }
    st->win_off = 0u;
    st->win_len = 0u;
}

static int afm_stream_open(AfmDmaStream *st)
{
    zero_b(st, (uint32_t)sizeof(*st));
    st->fd = -1;
    char path[96];
    g_afm_drive = 'A';
    build_card_path_drv(path, 'A', AFM_FILENAME);
    int32_t fd = g_open_fn(path, 0u, 0u);
    if (fd < 0 && ((uint32_t)fd == UINT32_C(0x80000010) || (uint32_t)fd == UINT32_C(0x80001001))) {
        build_card_path_drv(path, 'B', AFM_FILENAME);
        fd = g_open_fn(path, 0u, 0u);
        if (fd >= 0) g_afm_drive = 'B';
    }
    if (fd < 0) return 0;
    st->fd = fd;
    if (g_afm_drive == 'A' && (uintptr_t)g_read_fn == (uintptr_t)ZF_CARD_READ_VA) {
        uint8_t *raw = afm_pool_get(AFM_DMA_POOL_BYTES);
        if (raw && afm_pool_range((uintptr_t)raw)) {
            st->dma_raw = raw;
            st->dma_win = raw + AFM_DMA_LINE;
        } else if (raw) {
            afm_pool_put(raw);
        }
    }
    return 1;
}

static int afm_stream_refill(AfmDmaStream *st, uint32_t want)
{
    if (st->win_len > 0u) return 1;
    if (st->dma_win && st->file_pos >= AFM_DMA_SECTOR &&
        (st->file_pos & (AFM_DMA_SECTOR - 1u)) == 0u &&
        st->file_pos < AFM_FILE_BYTES &&
        (AFM_FILE_BYTES - st->file_pos) >= AFM_DMA_SECTOR) {
        uint32_t take = (AFM_FILE_BYTES - st->file_pos) & ~(AFM_DMA_SECTOR - 1u);
        if (take > AFM_DMA_WINDOW) take = AFM_DMA_WINDOW;
        volatile uint8_t *lo = st->dma_win - AFM_DMA_LINE;
        volatile uint8_t *hi = st->dma_win + take;
        for (uint32_t c = 0u; c < AFM_DMA_LINE; ++c) { lo[c] = 0x35u; hi[c] = 0xcau; }
        afm_dma_cache(ZF_CACHE_CLEAN_VA, st->dma_win - AFM_DMA_LINE, AFM_DMA_LINE);
        afm_dma_cache(ZF_CACHE_CLEAN_VA, st->dma_win + take, AFM_DMA_LINE);
        afm_dma_cache(ZF_CACHE_INV_VA, st->dma_win, take);
        uint32_t got = 0u;
        uint32_t rc = g_read_fn(st->fd, st->dma_win, take, &got);
        if (rc != 0u || got != take) return 0;
        afm_dma_cache(ZF_CACHE_CINV_VA, st->dma_win, take);
        for (uint32_t c = 0u; c < AFM_DMA_LINE; ++c) {
            if (lo[c] != 0x35u || hi[c] != 0xcau) return 0;
        }
        st->file_pos += got;
        st->win_off = 0u;
        st->win_len = got;
        return 1;
    }
    uint32_t step = want ? want : AFM_CARD_READ_MAX;
    if (step > AFM_CARD_READ_MAX) step = AFM_CARD_READ_MAX;
    if (st->dma_win && (st->file_pos & (AFM_DMA_SECTOR - 1u)) != 0u) {
        uint32_t to_sec = AFM_DMA_SECTOR - (st->file_pos & (AFM_DMA_SECTOR - 1u));
        if (step > to_sec) step = to_sec;
    } else if (st->dma_win && st->file_pos < AFM_DMA_SECTOR) {
        uint32_t to_sec = AFM_DMA_SECTOR - st->file_pos;
        if (step > to_sec) step = to_sec;
    }
    if (st->file_pos < AFM_FILE_BYTES && step > AFM_FILE_BYTES - st->file_pos)
        step = AFM_FILE_BYTES - st->file_pos;
    uint8_t *rbuf = st->rbuf_dma + 64u;
    uint32_t got = 0u;
    uint32_t rc = g_read_fn(st->fd, rbuf, step, &got);
    if (rc != 0u || got == 0u || got > step) return 0;
    st->file_pos += got;
    /* Copy into dma_win if present so callers see one uniform buffer, else leave in rbuf. */
    if (st->dma_win) {
        copy_dram_fast((uintptr_t)st->dma_win, rbuf, got);
    }
    st->win_off = 0u;
    st->win_len = got;
    return 1;
}

static const uint8_t *afm_stream_peek(AfmDmaStream *st, uint32_t max_bytes, uint32_t *got_out)
{
    if (!afm_stream_refill(st, max_bytes)) return (const uint8_t *)0;
    uint32_t n = st->win_len;
    if (n > max_bytes) n = max_bytes;
    *got_out = n;
    return (st->dma_win ? st->dma_win : (st->rbuf_dma + 64u)) + st->win_off;
}

static void afm_stream_consume(AfmDmaStream *st, uint32_t n)
{
    st->win_off += n;
    st->win_len -= n;
    st->pos += n;
}

static int afm_stream_seek(AfmDmaStream *st, uint32_t target)
{
    if (target == st->pos) return 1;
    /* Consume small forward gaps (<= 64 KiB) directly inside the sliding DMA window -> 0 seek64! */
    if (target > st->pos && (target - st->pos) <= AFM_DMA_WINDOW) {
        uint32_t rem = target - st->pos;
        while (rem > 0u) {
            uint32_t avail = 0u;
            if (!afm_stream_peek(st, rem, &avail) || !avail) return 0;
            afm_stream_consume(st, avail);
            rem -= avail;
        }
        return 1;
    }
    uint64_t out_pos = 0u;
    if (g_seek64_fn(st->fd, (int64_t)target, 0u, &out_pos) == 0u || out_pos != (uint64_t)target)
        return 0;
    st->pos = target;
    st->file_pos = target;
    st->win_off = 0u;
    st->win_len = 0u;
    return 1;
}

static int afm_stream_read_exact(AfmDmaStream *st, uint8_t *dst, uint32_t n, ZfmSha256 *sha)
{
    uint32_t done = 0u;
    while (done < n) {
        uint32_t got = 0u;
        const uint8_t *p = afm_stream_peek(st, n - done, &got);
        if (!p || !got) return 0;
        copy_dram_fast((uintptr_t)(dst + done), p, got);
        if (sha) zfm_sha256_update(sha, p, got);
        afm_stream_consume(st, got);
        done += got;
    }
    return 1;
}

static void record_slot_fail(uint32_t slot_idx, uint32_t code)
{
    __atomic_store_n(&g_last_err_slot, slot_idx, __ATOMIC_RELEASE);
    __atomic_store_n(&g_last_err_code, code, __ATOMIC_RELEASE);
    __atomic_fetch_add(&g_fail_cnt, 1u, __ATOMIC_RELAXED);
}

static void recompute_counts(uint32_t *out_d, uint32_t *out_ip, uint32_t *out_rc)
{
    uint32_t d = 0u, ip = 0u, rc = 0u;
    for (uint32_t i = 0u; i < AFM_SLOT_COUNT; ++i) {
        if (__atomic_load_n(&g_slot_state[i], __ATOMIC_ACQUIRE) == 2u) {
            if (g_slots[i].slot_kind == 2u) ++ip;
            else ++d;
            rc += g_slots[i].rec_count;
        }
    }
    __atomic_store_n(&g_dsp_ok, d, __ATOMIC_RELEASE);
    __atomic_store_n(&g_ipu_ok, ip, __ATOMIC_RELEASE);
    __atomic_store_n(&g_recs_ok, rc, __ATOMIC_RELEASE);
    if (out_d) *out_d = d;
    if (out_ip) *out_ip = ip;
    if (out_rc) *out_rc = rc;
}

static int afm_ipu_lock_available(void)
{
    const volatile uint32_t *lk = (const volatile uint32_t *)(uintptr_t)ZF_MTX_TRYLOCK_VA;
    const volatile uint32_t *ul = (const volatile uint32_t *)(uintptr_t)ZF_MTX_UNLOCK_VA;
    const volatile uint32_t *mtx = (const volatile uint32_t *)(uintptr_t)ZF_MTX_IPUSVC_VA;
    return lk[0] == ZF_MTX_LOCK_W0 && lk[1] == ZF_MTX_LOCK_W1 &&
           ul[0] == ZF_MTX_UNLOCK_W0 && ul[1] == ZF_MTX_UNLOCK_W1 &&
           *mtx != 0u;
}

static int afm_ipu_lock_acquire(void)
{
    AfmMtxTryLockFn trylock = (AfmMtxTryLockFn)(uintptr_t)ZF_MTX_TRYLOCK_VA;
    const volatile uint32_t *mtx = (const volatile uint32_t *)(uintptr_t)ZF_MTX_IPUSVC_VA;
    for (uint32_t tries = 0u; tries < 200u; ++tries) {
        if (trylock(mtx, 0) != 0) return 1;
        g_task_delay(5u);
    }
    return 0;
}

static void afm_ipu_lock_release(void)
{
    AfmMtxUnlockFn unlock = (AfmMtxUnlockFn)(uintptr_t)ZF_MTX_UNLOCK_VA;
    const volatile uint32_t *mtx = (const volatile uint32_t *)(uintptr_t)ZF_MTX_IPUSVC_VA;
    unlock(mtx);
}

/* Stream all records belonging to one DSP or IPU slot directly into DRAM.
 *  - in_boot_entry != 0: Phase-A barrier before Create2nd returns (zero task_delay;
 *    LiveView / XM6 DSP / IPU PCNNP DMA have not started yet).
 *  - in_boot_entry == 0: runtime reload guard. Never overwrite live XM6 DSP once
 *    booted; for PCNNP slots, read SD card OUTSIDE MTX_IPUSVC and copy+clean
 *    each chunk under one short MTX_IPUSVC hold. */
static int afm_overlay_slot(uint32_t slot_idx, uint64_t dst, uint32_t len,
                            uint32_t dma_ch, int is_ipu, int in_boot_entry,
                            AfmDmaStream *shared_st)
{
    if (!g_ready || slot_idx >= AFM_SLOT_COUNT) return -1;
    const AfmSlotDesc *sl = &g_slots[slot_idx];
    if (sl->first_rec >= AFM_REC_COUNT || sl->rec_count == 0u ||
        sl->rec_count > AFM_REC_COUNT - sl->first_rec) {
        record_slot_fail(slot_idx, 1u);
        return -1;
    }
    if (dst < AFM_DRAM_LO || len == 0u || len > (uint32_t)(AFM_DRAM_HI - AFM_DRAM_LO) ||
        dst > AFM_DRAM_HI - (uint64_t)len) {
        record_slot_fail(slot_idx, 2u);
        return -2;
    }
    if (len < sl->rom_len) {
        record_slot_fail(slot_idx, 3u);
        return -3;
    }
    if (!in_boot_entry) {
        if (!is_ipu) {
            if (*(const volatile uint8_t *)(uintptr_t)AFM_DSP_BOOTED_PTR != 0u)
                return 0;
        } else if (!afm_ipu_lock_available()) {
            record_slot_fail(slot_idx, 10u);
            return -10;
        }
    }
    uint32_t expected = 0u;
    if (!__atomic_compare_exchange_n(&g_slot_state[slot_idx], &expected, 1u, 0,
                                      __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
        return 0;

    AfmDmaStream local_st;
    AfmDmaStream *st = shared_st;
    int own_st = 0;
    if (!st || st->fd < 0) {
        if (!afm_stream_open(&local_st)) {
            __atomic_store_n(&g_slot_state[slot_idx], 0u, __ATOMIC_RELEASE);
            record_slot_fail(slot_idx, 4u);
            return -4;
        }
        st = &local_st;
        own_st = 1;
    }

    int touched = 0;
    int err_code = 0;

    for (uint32_t k = 0u; k < sl->rec_count; ++k) {
        uint32_t rec_idx = sl->first_rec + k;
        const AfmRecDesc *r = &g_recs[rec_idx];
        uint32_t want_repl_crc = g_repl_crc32[rec_idx];
        if (r->slot_offset > len || r->bytes == 0u || r->bytes > len - r->slot_offset) {
            err_code = 5;
            break;
        }
        uint64_t target_va = dst + (uint64_t)r->slot_offset;

        /* Pre-image check via ARMv8 HW CRC-32 (also allows idempotent warm-reboot skip). */
        uint32_t live_crc = afm_crc32_buf((const void *)(uintptr_t)target_va, r->bytes);
        if (live_crc == want_repl_crc) {
            continue;
        }
        if (live_crc != r->orig_crc32) {
            err_code = 6;
            break;
        }

        if (!afm_stream_seek(st, r->file_off)) {
            err_code = 7;
            break;
        }

        touched = 1;
        uint32_t run_crc = UINT32_C(0xffffffff);
        uint32_t off = 0u;
        int io_ok = 1;
        while (off < r->bytes) {
            uint32_t got = 0u;
            const uint8_t *src_chunk = afm_stream_peek(st, r->bytes - off, &got);
            if (!src_chunk || !got) { io_ok = 0; break; }
            if (!in_boot_entry && is_ipu) {
                if (!afm_ipu_lock_acquire()) { err_code = 11; break; }
                copy_dram_fast((uintptr_t)(target_va + (uint64_t)off), src_chunk, got);
                zfm_dcache_clean_range((uintptr_t)(target_va + (uint64_t)off), got);
                __asm__ volatile("dsb sy" ::: "memory");
                afm_ipu_lock_release();
            } else {
                copy_dram_fast((uintptr_t)(target_va + (uint64_t)off), src_chunk, got);
            }
            run_crc = afm_crc32_step(run_crc, src_chunk, got);
            afm_stream_consume(st, got);
            off += got;
        }
        if (err_code != 0) break;
        if (!io_ok) { err_code = 8; break; }

        if ((~run_crc) != want_repl_crc) { err_code = 9; break; }

        if (in_boot_entry || !is_ipu) {
            zfm_dcache_clean_range((uintptr_t)target_va, r->bytes);
            __asm__ volatile("dsb sy" ::: "memory");
        }
    }

    if (own_st) afm_stream_close(st);

    if (err_code != 0) {
        if (touched) {
            if (is_ipu) {
                int locked = 0;
                if (!in_boot_entry && afm_ipu_lock_available()) locked = afm_ipu_lock_acquire();
                AfmIpuCopyFn fn = (AfmIpuCopyFn)(uintptr_t)AFM_STOCK_IPU_COPY;
                (void)fn(dma_ch, dst, sl->rom_base, sl->rom_len);
                zfm_dcache_clean_range((uintptr_t)dst, sl->rom_len);
                __asm__ volatile("dsb sy" ::: "memory");
                if (locked) afm_ipu_lock_release();
            } else {
                AfmDspCopyFn fn = (AfmDspCopyFn)(uintptr_t)AFM_STOCK_DSP_COPY;
                (void)fn(dst, sl->rom_base, sl->rom_len);
                zfm_dcache_clean_range((uintptr_t)dst, sl->rom_len);
                __asm__ volatile("dsb sy" ::: "memory");
            }
        }
        __atomic_store_n(&g_slot_state[slot_idx], 0u, __ATOMIC_RELEASE);
        record_slot_fail(slot_idx, (uint32_t)err_code);
        return -err_code;
    }

    __atomic_store_n(&g_slot_dram[slot_idx], dst, __ATOMIC_RELEASE);
    __atomic_store_n(&g_slot_state[slot_idx], 2u, __ATOMIC_RELEASE);
    recompute_counts((uint32_t *)0, (uint32_t *)0, (uint32_t *)0);
    return 0;
}

static uint32_t afm_hook_dsp(uint64_t dst, uint64_t src, uint32_t len)
{
    AfmDspCopyFn stock_fn = (AfmDspCopyFn)(uintptr_t)AFM_STOCK_DSP_COPY;
    uint32_t ret = stock_fn(dst, src, len);
    if (!g_stop && ret == 0u && *(const volatile uint8_t *)(uintptr_t)AFM_DSP_BOOTED_PTR == 0u) {
        for (uint32_t i = 0u; i < AFM_SLOT_COUNT; ++i) {
            if (g_slots[i].slot_kind < 2u && g_slots[i].rom_base == src) {
                /* Defer SD card streaming to prio-29 zfm_afm_task (never block DSP thread). */
                __atomic_store_n(&g_slot_dram[i], dst, __ATOMIC_RELEASE);
                __atomic_store_n(&g_slot_len[i], len, __ATOMIC_RELEASE);
                __atomic_store_n(&g_slot_state[i], 0u, __ATOMIC_RELEASE);
                __atomic_store_n(&g_slot_pending[i], 1u, __ATOMIC_RELEASE);
                break;
            }
        }
    }
    return ret;
}

static uint32_t afm_hook_ipu(uint32_t ch, uint64_t dst, uint64_t src, uint32_t len)
{
    AfmIpuCopyFn stock_fn = (AfmIpuCopyFn)(uintptr_t)AFM_STOCK_IPU_COPY;
    uint32_t ret = stock_fn(ch, dst, src, len);
    if (!g_stop && ret == 0u) {
        for (uint32_t i = 0u; i < AFM_SLOT_COUNT; ++i) {
            if (g_slots[i].slot_kind == 2u && g_slots[i].rom_base == src) {
                /* Defer SD card streaming to prio-29 zfm_afm_task (never block IPU thread). */
                __atomic_store_n(&g_slot_dram[i], dst, __ATOMIC_RELEASE);
                __atomic_store_n(&g_slot_len[i], len, __ATOMIC_RELEASE);
                __atomic_store_n(&g_slot_state[i], 0u, __ATOMIC_RELEASE);
                __atomic_store_n(&g_slot_pending[i], 1u, __ATOMIC_RELEASE);
                break;
            }
        }
    }
    return ret;
}

static FxResult load_metadata(AfmDmaStream *st)
{
    ZfmSha256 msha;
    zfm_sha256_init(&msha);
    uint8_t meta_pad[AFM_META_BYTES - AFM_META_RAW_BYTES];
    int ok = afm_stream_read_exact(st, (uint8_t *)&g_hdr, (uint32_t)sizeof(g_hdr), &msha);
    if (ok) ok = afm_stream_read_exact(st, (uint8_t *)g_slots, (uint32_t)sizeof(g_slots), &msha);
    if (ok) ok = afm_stream_read_exact(st, (uint8_t *)g_recs, (uint32_t)sizeof(g_recs), &msha);
    if (ok) ok = afm_stream_read_exact(st, (uint8_t *)g_repl_crc32, (uint32_t)sizeof(g_repl_crc32), &msha);
    if (ok) ok = afm_stream_read_exact(st, meta_pad, (uint32_t)sizeof(meta_pad), &msha);
    if (!ok) return fail_at(2u, FX_IO);

    uint8_t dig[32];
    zfm_sha256_final(&msha, dig);
    if (!eq_b(dig, k_afm_meta_sha256, 32u)) return fail_at(3u, FX_INTEGRITY);
    if (g_hdr.magic[0] != 'A' || g_hdr.magic[1] != 'F' ||
        g_hdr.magic[2] != 'M' || g_hdr.magic[3] != '2' ||
        g_hdr.version != 2u || g_hdr.slot_count != AFM_SLOT_COUNT ||
        g_hdr.record_count != AFM_REC_COUNT || g_hdr.file_bytes != AFM_FILE_BYTES ||
        g_hdr.reserved[0] != AFM_META_BYTES)
        return fail_at(4u, FX_INTEGRITY);
    if (!eq_b(g_hdr.target_sha256, k_zf_c301_id, 32u)) return fail_at(5u, FX_INTEGRITY);
    return FX_OK;
}

static FxResult install_tramp(void)
{
    FxServiceReply rep;
    zero_b(&rep, (uint32_t)sizeof(rep));
    FxResult rc = bind_call(g_map_h, FX_MAPPING_QUERY, (const void *)0, 0u, &rep);
    if (rc != FX_OK || rep.bytes != sizeof(FxMappingInfo)) return fail_at(9u, rc ? rc : FX_INTEGRITY);
    FxMappingInfo info;
    cpy_b(&info, rep.data, (uint32_t)sizeof(info));
    g_private_roots = info.private_roots ? 1u : 0u;

    FxMemoryRequest mem;
    zero_b(&mem, (uint32_t)sizeof(mem));
    mem.bytes = AFM_PAGE_BYTES + 4095u;
    rc = bind_call(g_mem_h, FX_MEMORY_ALLOCATE, &mem, (uint32_t)sizeof(mem), &rep);
    if (rc != FX_OK) return fail_at(10u, rc);
    g_tramp_buf = rep.value[0];
    g_tramp_native = (rep.value[1] + 4095ull) & ~4095ull;
    zero_b(PTR(g_tramp_native), AFM_PAGE_BYTES);
    cpy_b(PTR(g_tramp_native), k_afm_tramp_bin, AFM_TRAMP_BYTES);

    /* Publish handler pointers at +0x100 / +0x108 BEFORE exposing/patching hooks. */
    *(volatile uint64_t *)(uintptr_t)(g_tramp_native + 0x100u) = (uint64_t)(uintptr_t)&afm_hook_dsp;
    *(volatile uint64_t *)(uintptr_t)(g_tramp_native + 0x108u) = (uint64_t)(uintptr_t)&afm_hook_ipu;
    zfm_dcache_clean_range((uintptr_t)g_tramp_native, AFM_PAGE_BYTES);

    FxMachineRequest mr = { g_tramp_native, 0u, AFM_PAGE_BYTES, 0u };
    rc = bind_call(g_mach_h, FX_MACHINE_INSTRUCTIONS, &mr, (uint32_t)sizeof(mr), &rep);
    if (rc != FX_OK) return fail_at(11u, rc);

    rc = map_op(FX_MAPPING_TRANSLATE, g_tramp_native, 0u, &rep);
    if (rc != FX_OK) return fail_at(12u, rc);
    g_tramp_pa = rep.value[0];
    g_attrs = (uint32_t)rep.value[1];

    rc = map_op(FX_MAPPING_TRANSLATE, AFM_TRAMP_VA, 0u, &rep);
    if (rc == FX_IO) {
        rc = map_op(FX_MAPPING_MAP, AFM_TRAMP_VA, g_tramp_pa, &rep);
        if (rc != FX_OK) return fail_at(13u, rc);
    } else if (rc == FX_OK) {
        if ((rep.value[0] & 0x0000fffffffff000ull) != (g_tramp_pa & 0x0000fffffffff000ull))
            return fail_at(13u, FX_BUSY);
    } else {
        return fail_at(13u, rc);
    }

    mr.address = AFM_TRAMP_VA;
    rc = bind_call(g_mach_h, FX_MACHINE_INSTRUCTIONS, &mr, (uint32_t)sizeof(mr), &rep);
    if (rc != FX_OK) return fail_at(14u, rc);

    uint64_t par = g_translate(AFM_TRAMP_VA, 0u, 0u, 0u, 0u, 0u, 0u, 0u);
    if ((par & 1ull) || (par & 0x0000fffffffff000ull) != (g_tramp_pa & 0x0000fffffffff000ull))
        return fail_at(15u, FX_STATE);
    return FX_OK;
}

static FxResult commit_hooks(void)
{
    g_rb_cfg.api = g_api;
    g_rb_cfg.rb_slots = g_rb_slots;
    g_rb_cfg.rb_slots_cap = (uint32_t)(sizeof(g_rb_slots) / sizeof(g_rb_slots[0]));
    g_rb_cfg.rb_bytes = g_rb_bytes;
    g_rb_cfg.rb_bytes_cap = (uint32_t)sizeof(g_rb_bytes);
    for (uint32_t i = 0u; i < AFM_HOOK_COUNT; ++i) {
        const AfmHookSpec *sp = &k_afm_hooks[i];
        FxResult r = zfm_stream_patch_ddr_word(&g_rb_cfg, &g_rb_st,
                                               sp->va, sp->repl_word, sp->orig_sha256);
        if (r != FX_OK) {
            zfm_stream_restore(&g_rb_cfg, &g_rb_st);
            return fail_at(16u + i, r);
        }
    }
    g_hooks_ok = 1u;
    return FX_OK;
}

/* Phase-A synchronous catch-up if Stage-4 already populated DSP/IPU slots before Create2nd.
 * Processes slots in ascending file order (0..6) on one shared 64 KiB DMA stream -> 0 seek64! */
static void catchup_loaded_slots(int in_boot_entry, AfmDmaStream *st)
{
    uint64_t slot_va[AFM_SLOT_COUNT];
    uint32_t slot_sz[AFM_SLOT_COUNT];
    int      slot_ipu[AFM_SLOT_COUNT];
    for (uint32_t i = 0u; i < AFM_SLOT_COUNT; ++i) {
        slot_va[i] = 0u;
        slot_sz[i] = 0u;
        slot_ipu[i] = (g_slots[i].slot_kind == 2u) ? 1 : 0;
    }

    uint64_t dsp_pool = *(const volatile uint64_t *)(uintptr_t)AFM_DSP_POOL_PTR;
    const volatile uint8_t *dsp_flags = (const volatile uint8_t *)(uintptr_t)AFM_DSP_FLAGS_PTR;
    if (dsp_pool >= AFM_DRAM_LO && dsp_pool < AFM_DRAM_HI) {
        for (uint32_t i = 0u; i < AFM_SLOT_COUNT; ++i) {
            if (g_slots[i].slot_kind == 0u && dsp_flags[4] != 0u) {
                slot_va[i] = dsp_pool + AFM_DSP0_OFF;
                slot_sz[i] = g_slots[i].rom_len;
            } else if (g_slots[i].slot_kind == 1u && dsp_flags[5] != 0u) {
                slot_va[i] = dsp_pool + AFM_DSP1_OFF;
                slot_sz[i] = g_slots[i].rom_len;
            }
        }
    }

    uint64_t ipu_pool = *(const volatile uint64_t *)(uintptr_t)AFM_IPU_POOL_PTR;
    uint64_t ipu_dir  = *(const volatile uint64_t *)(uintptr_t)AFM_IPU_DIR_PTR;
    if (ipu_pool >= AFM_DRAM_LO && ipu_pool < AFM_DRAM_HI &&
        ipu_dir  >= AFM_DRAM_LO && ipu_dir  < AFM_DRAM_HI) {
        uint32_t base_off = *(const volatile uint32_t *)(uintptr_t)(ipu_dir + 128u);
        uint64_t pcnnp_base = ipu_pool + (uint64_t)base_off;
        uint64_t cum = 0u;
        for (uint32_t idx = 0u; idx < 10u; ++idx) {
            uint64_t tbl_va = AFM_PCNNP_TBL_VA + (uint64_t)idx * 24u;
            uint64_t sts_va = AFM_PCNNP_STS_VA + (uint64_t)idx * 20u;
            uint64_t s  = *(const volatile uint64_t *)(uintptr_t)(tbl_va + 0u);
            uint64_t e  = *(const volatile uint64_t *)(uintptr_t)(tbl_va + 8u);
            uint64_t sz = *(const volatile uint64_t *)(uintptr_t)(tbl_va + 16u);
            if (sz == 0u && e > s) sz = e - s;
            uint32_t loaded = *(const volatile uint32_t *)(uintptr_t)(sts_va + 16u);
            if (loaded != 0u && sz > 0u) {
                uint64_t dram_va = pcnnp_base + cum;
                for (uint32_t i = 0u; i < AFM_SLOT_COUNT; ++i) {
                    if (g_slots[i].slot_kind == 2u && g_slots[i].slot_index == idx) {
                        slot_va[i] = dram_va;
                        slot_sz[i] = (uint32_t)sz;
                        break;
                    }
                }
            }
            cum += sz;
        }
    }

    for (uint32_t i = 0u; i < AFM_SLOT_COUNT; ++i) {
        if (slot_va[i] && slot_sz[i]) {
            (void)afm_overlay_slot(i, slot_va[i], slot_sz[i],
                                   slot_ipu[i] ? 2u : 0u, slot_ipu[i],
                                   in_boot_entry, st);
        }
    }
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

static void service_pending_slots(int in_boot_entry)
{
    for (uint32_t i = 0u; i < AFM_SLOT_COUNT && !g_stop; ++i) {
        if (__atomic_exchange_n(&g_slot_pending[i], 0u, __ATOMIC_ACQ_REL) != 0u) {
            uint64_t dram = __atomic_load_n(&g_slot_dram[i], __ATOMIC_ACQUIRE);
            uint32_t len = __atomic_load_n(&g_slot_len[i], __ATOMIC_ACQUIRE);
            int is_ipu = (g_slots[i].slot_kind == 2u) ? 1 : 0;
            (void)afm_overlay_slot(i, dram, len, is_ipu ? 2u : 0u, is_ipu, in_boot_entry, (AfmDmaStream *)0);
        }
    }
}

static void publish_ui(void)
{
    uint32_t d = 0u, ip = 0u, rc = 0u;
    recompute_counts(&d, &ip, &rc);
    uint32_t fl = __atomic_load_n(&g_fail_cnt, __ATOMIC_ACQUIRE);
    uint32_t tot = d + ip;

    char line[48];
    if (g_err_stage) {
        uint32_t p = app_str(line, 0u, sizeof(line), "错误 ");
        p = app_u32(line, p, sizeof(line), g_err_stage);
        p = app_str(line, p, sizeof(line), ":");
        (void)app_u32(line, p, sizeof(line), g_err_rc);
    } else {
        uint32_t p = app_str(line, 0u, sizeof(line), "正常 ");
        p = app_u32(line, p, sizeof(line), tot);
        (void)app_str(line, p, sizeof(line), "/7");
    }
    (void)ui_send(2u, FX_UI_ACTION, "当前状态", line);

    uint32_t p = app_str(line, 0u, sizeof(line), "DSP ");
    p = app_u32(line, p, sizeof(line), d);
    p = app_str(line, p, sizeof(line), "/2 IPU ");
    p = app_u32(line, p, sizeof(line), ip);
    (void)app_str(line, p, sizeof(line), "/5");
    (void)ui_send(3u, FX_UI_ACTION, "模型槽位", line);

    p = app_u32(line, 0u, sizeof(line), rc);
    p = app_str(line, p, sizeof(line), "/39 (");
    p = app_u32(line, p, sizeof(line), fl);
    (void)app_str(line, p, sizeof(line), " 失败)");
    (void)ui_send(4u, FX_UI_ACTION, "替换记录", line);
}

static void zfm_afm_task(void *arg)
{
    (void)arg;
    (void)ui_send(1u, FX_UI_PAGE, "对焦模型增强", (const char *)0);
    publish_ui();
    uint32_t last_tot = __atomic_load_n(&g_dsp_ok, __ATOMIC_ACQUIRE) +
                        __atomic_load_n(&g_ipu_ok, __ATOMIC_ACQUIRE);
    uint32_t last_fl = __atomic_load_n(&g_fail_cnt, __ATOMIC_ACQUIRE);
    while (!g_stop) {
        if (g_ready && g_hooks_ok) {
            service_pending_slots(0);
        }
        uint32_t tot = __atomic_load_n(&g_dsp_ok, __ATOMIC_ACQUIRE) +
                       __atomic_load_n(&g_ipu_ok, __ATOMIC_ACQUIRE);
        uint32_t fl = __atomic_load_n(&g_fail_cnt, __ATOMIC_ACQUIRE);
        if (tot != last_tot || fl != last_fl) {
            publish_ui();
            last_tot = tot;
            last_fl = fl;
        }
        const uint64_t args[4] = { FX_UI_POLL, 0u, 0u, 0u };
        FxServiceReply rep;
        (void)fx_native_request(g_api, FX_S_UI, args, (const void *)0, 0u, &rep);
        g_task_delay(500u);
    }
}

static FxResult zfm_afm_notify(void *ctx, uint32_t evt)
{
    (void)ctx;
    if (evt == FX_RESIDENT_SHUTDOWN || evt == FX_RESIDENT_PANIC) {
        __atomic_store_n(&g_stop, 1u, __ATOMIC_RELEASE);
        if (evt == FX_RESIDENT_SHUTDOWN && g_hooks_ok &&
            __atomic_exchange_n(&g_restored, 1u, __ATOMIC_ACQ_REL) == 0u) {
            zfm_stream_restore(&g_rb_cfg, &g_rb_st);
            g_hooks_ok = 0u;
        }
    }
    return FX_OK;
}

int fenestra_native_entry(const FxNativeBootstrap *api, FxNativeExports *exports)
{
    if (!api || !exports || api->abi != FX_RESIDENT_ABI || api->bytes < sizeof(*api))
        return FX_CAPABILITY;
    for (uint32_t i = 0u; i < 32u; ++i)
        if (api->target[i] != k_zf_c301_id[i]) return FX_INTEGRITY;
    g_api = api;

    uintptr_t p_create = 0, p_resume = 0, p_delay = 0, p_trans = 0;
    uintptr_t p_open = 0, p_read = 0, p_close = 0, p_seek = 0;
    if (!resolve_fn("rtos.task.create", &p_create) ||
        !resolve_fn("rtos.task.resume", &p_resume) ||
        !resolve_fn("rtos.task.delay", &p_delay) ||
        !resolve_fn("core.translation", &p_trans) ||
        !resolve_fn("camera.card.open", &p_open) ||
        !resolve_fn("camera.card.read", &p_read) ||
        !resolve_fn("camera.card.close", &p_close) ||
        !resolve_fn("camera.card.seek64", &p_seek))
        return FX_CAPABILITY;

    g_task_create = (int32_t (*)(const FxRtosNativeTask *))p_create;
    g_task_resume = (int32_t (*)(int32_t))p_resume;
    g_task_delay  = (int32_t (*)(uint32_t))p_delay;
    g_translate   = (uint64_t (*)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t))p_trans;
    g_open_fn     = (AfmOpenFn)p_open;
    g_read_fn     = (AfmReadFn)p_read;
    g_close_fn    = (AfmCloseFn)p_close;
    g_seek64_fn   = (AfmSeek64Fn)p_seek;

    AfmDmaStream boot_st;
    if (!afm_stream_open(&boot_st)) {
        (void)fail_at(1u, FX_IO);
    } else {
        if (load_metadata(&boot_st) == FX_OK) {
            if (!open_binding("core.memory", &g_mem_h)) (void)fail_at(6u, FX_CAPABILITY);
            else if (!open_binding("rtos.mappings", &g_map_h)) (void)fail_at(7u, FX_CAPABILITY);
            else if (!open_binding("core.machine", &g_mach_h)) (void)fail_at(8u, FX_CAPABILITY);
            else if (install_tramp() == FX_OK) {
                g_ready = 1u;
                if (commit_hooks() == FX_OK) {
                    /* Phase-A synchronous barrier on one open 64 KiB DMA stream:
                     * patches all already-loaded DSP/IPU slots with 0 seek64 calls. */
                    catchup_loaded_slots(1, &boot_st);
                }
            }
        }
        afm_stream_close(&boot_st);
    }

    static _Alignas(16) uint8_t s_stack[16384];
    FxRtosNativeTask task = { 0u, 0u, 0u, (uintptr_t)&zfm_afm_task, 29u, 0u,
                              sizeof(s_stack), (uintptr_t)s_stack, 1u, UINT32_MAX };
    int32_t tid = g_task_create(&task);
    if (tid < 1) return FX_BUDGET;
    if (g_task_resume(tid) != 0) return FX_STATE;

    exports->abi = FX_RESIDENT_ABI;
    exports->bytes = (uint32_t)sizeof(FxNativeExports);
    exports->purpose = FX_MODULE_EXTENSION;
    exports->flags = 0u;
    exports->context = (void *)0;
    exports->notify = zfm_afm_notify;
    return 0;
}
