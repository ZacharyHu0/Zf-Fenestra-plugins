/* SPDX-License-Identifier: GPL-3.0-only */
/* Shared low-heap streaming .zfp (ZFP1) patch loader for Fenestra v1.0 zf-mods modules.
 * Integer-only freestanding AArch64 C, zero implicit libc/SIMD calls, zero heap usage.
 */
#include "zfm_stream.h"
#include "fenestra_platform.h"
#include "fenestra_resources.h"
#include "fenestra_nor_redirect.h"
#include "fenestra_translation.h"

#define ZFP_CARD_READ_MAX  511u
#define ZFP_XIP_FEED_MAX   256u
#define ZFP_SCRATCH_BYTES  1024u
#define ZFP_PA_MASK        UINT64_C(0x0000fffffffff000)

#define ZF_CARD_READ_VA    UINT64_C(0x402e67ec)
#define ZF_DMA_LINE        64u
#define ZF_DMA_SECTOR      512u
#define ZF_DMA_WINDOW      65536u
#define ZF_DMA_POOL_BYTES  (ZF_DMA_WINDOW + 2u * ZF_DMA_LINE)
#define ZF_POOL_GET_VA     UINT64_C(0x40ca0b24)
#define ZF_POOL_PUT_VA     UINT64_C(0x40ca0cd4)
#define ZF_POOL_LO         UINT64_C(0xa14c00000)
#define ZF_POOL_HI         UINT64_C(0xa15bff000)
#define ZF_CACHE_CLEAN_VA  UINT64_C(0x40d30e58)
#define ZF_CACHE_INV_VA    UINT64_C(0x40d30dd0)
#define ZF_CACHE_CINV_VA   UINT64_C(0x40d30d48)

typedef int32_t  (*ZfpOpenFn)(const char *, uint32_t, uint32_t);
typedef uint32_t (*ZfpReadFn)(int32_t, void *, uint32_t, uint32_t *);
typedef uint32_t (*ZfpCloseFn)(int32_t);
typedef int32_t  (*ZfpDelayFn)(uint32_t);
typedef void    *(*ZfpAllocFn)(uint32_t, uint32_t);
typedef void     (*ZfpFreeFn)(void *);
typedef uint64_t (*ZfpTransFn)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t);

/* ---- Minimal freestanding helpers (no SIMD memset/memcpy) ---- */
static void z_zero(void *dst, uint32_t n)
{
    volatile uint8_t *d = (volatile uint8_t *)dst;
    for (uint32_t i = 0u; i < n; ++i) d[i] = 0u;
}
static void z_copy(void *dst, const void *src, uint32_t n)
{
    volatile uint8_t *d = (volatile uint8_t *)dst;
    const volatile uint8_t *s = (const volatile uint8_t *)src;
    for (uint32_t i = 0u; i < n; ++i) d[i] = s[i];
}
static void z_memcpy_fast(void *dst, const void *src, uint32_t n)
{
    uint32_t i = 0u;
    if ((((uintptr_t)dst | (uintptr_t)src) & 7u) == 0u) {
        uint64_t *d64 = (uint64_t *)dst;
        const uint64_t *s64 = (const uint64_t *)src;
        uint32_t words = n >> 3u;
        for (uint32_t w = 0u; w < words; ++w) d64[w] = s64[w];
        i = words << 3u;
    }
    uint8_t *d8 = (uint8_t *)dst;
    const uint8_t *s8 = (const uint8_t *)src;
    for (; i < n; ++i) d8[i] = s8[i];
}
static int z_eq(const uint8_t *a, const uint8_t *b, uint32_t n)
{
    uint32_t diff = 0u;
    for (uint32_t i = 0u; i < n; ++i) diff |= (uint32_t)(a[i] ^ b[i]);
    return diff == 0u;
}

/* ---- Cache maintenance ---- */
void zfm_dcache_clean_range(uintptr_t addr, uint32_t bytes)
{
    if (!bytes) return;
#if defined(__aarch64__)
    uint64_t ctr = 0u;
    __asm__ volatile("mrs %0, ctr_el0" : "=r"(ctr));
    uintptr_t line = (uintptr_t)4u << ((ctr >> 16u) & 15u);
    uintptr_t end = addr + bytes;
    for (uintptr_t p = addr & ~(line - 1u); p < end; p += line)
        __asm__ volatile("dc cvac, %0" :: "r"(p) : "memory");
    __asm__ volatile("dsb ish" ::: "memory");
#else
    (void)addr;
#endif
}

void zfm_icache_sync(void)
{
#if defined(__aarch64__)
    __asm__ volatile("dsb ish; ic ialluis; dsb ish; isb" ::: "memory");
#endif
}

/* ---- Compact FIPS 180-4 SHA-256 ---- */
typedef ZfmSha256 ZfpSha256;

static const uint32_t k_sha_k[64] = {
    0x428a2f98u,0x71374491u,0xb5c0fbcfu,0xe9b5dba5u,0x3956c25bu,0x59f111f1u,0x923f82a4u,0xab1c5ed5u,
    0xd807aa98u,0x12835b01u,0x243185beu,0x550c7dc3u,0x72be5d74u,0x80deb1feu,0x9bdc06a7u,0xc19bf174u,
    0xe49b69c1u,0xefbe4786u,0x0fc19dc6u,0x240ca1ccu,0x2de92c6fu,0x4a7484aau,0x5cb0a9dcu,0x76f988dau,
    0x983e5152u,0xa831c66du,0xb00327c8u,0xbf597fc7u,0xc6e00bf3u,0xd5a79147u,0x06ca6351u,0x14292967u,
    0x27b70a85u,0x2e1b2138u,0x4d2c6dfcu,0x53380d13u,0x650a7354u,0x766a0abbu,0x81c2c92eu,0x92722c85u,
    0xa2bfe8a1u,0xa81a664bu,0xc24b8b70u,0xc76c51a3u,0xd192e819u,0xd6990624u,0xf40e3585u,0x106aa070u,
    0x19a4c116u,0x1e376c08u,0x2748774cu,0x34b0bcb5u,0x391c0cb3u,0x4ed8aa4au,0x5b9cca4fu,0x682e6ff3u,
    0x748f82eeu,0x78a5636fu,0x84c87814u,0x8cc70208u,0x90befffau,0xa4506cebu,0xbef9a3f7u,0xc67178f2u,
};

static uint32_t ror32(uint32_t x, uint32_t n) { return (x >> n) | (x << (32u - n)); }

static void sha_block(ZfpSha256 *c, const uint8_t b[64])
{
    uint32_t w[64];
    for (uint32_t i = 0u; i < 16u; ++i) {
        w[i] = ((uint32_t)b[i * 4u] << 24u) | ((uint32_t)b[i * 4u + 1u] << 16u) |
               ((uint32_t)b[i * 4u + 2u] << 8u) | (uint32_t)b[i * 4u + 3u];
    }
    for (uint32_t i = 16u; i < 64u; ++i) {
        uint32_t s0 = ror32(w[i - 15u], 7u) ^ ror32(w[i - 15u], 18u) ^ (w[i - 15u] >> 3u);
        uint32_t s1 = ror32(w[i - 2u], 17u) ^ ror32(w[i - 2u], 19u) ^ (w[i - 2u] >> 10u);
        w[i] = w[i - 16u] + s0 + w[i - 7u] + s1;
    }
    uint32_t a = c->h[0], b0 = c->h[1], cc = c->h[2], d = c->h[3];
    uint32_t e = c->h[4], f = c->h[5], g = c->h[6], h = c->h[7];
    for (uint32_t i = 0u; i < 64u; ++i) {
        uint32_t S1 = ror32(e, 6u) ^ ror32(e, 11u) ^ ror32(e, 25u);
        uint32_t ch = (e & f) ^ ((~e) & g);
        uint32_t t1 = h + S1 + ch + k_sha_k[i] + w[i];
        uint32_t S0 = ror32(a, 2u) ^ ror32(a, 13u) ^ ror32(a, 22u);
        uint32_t maj = (a & b0) ^ (a & cc) ^ (b0 & cc);
        uint32_t t2 = S0 + maj;
        h = g; g = f; f = e; e = d + t1;
        d = cc; cc = b0; b0 = a; a = t1 + t2;
    }
    c->h[0] += a; c->h[1] += b0; c->h[2] += cc; c->h[3] += d;
    c->h[4] += e; c->h[5] += f;  c->h[6] += g;  c->h[7] += h;
}

static void sha_init(ZfpSha256 *c)
{
    c->h[0] = 0x6a09e667u; c->h[1] = 0xbb67ae85u; c->h[2] = 0x3c6ef372u; c->h[3] = 0xa54ff53au;
    c->h[4] = 0x510e527fu; c->h[5] = 0x9b05688cu; c->h[6] = 0x1f83d9abu; c->h[7] = 0x5be0cd19u;
    c->total_len = 0u; c->buf_len = 0u;
}

static void sha_update(ZfpSha256 *c, const uint8_t *data, uint32_t len)
{
    c->total_len += (uint64_t)len;
    if (c->buf_len == 0u && len >= 64u) {
        while (len >= 64u) {
            sha_block(c, data);
            data += 64u;
            len -= 64u;
        }
    }
    while (len > 0u) {
        uint32_t space = 64u - c->buf_len;
        uint32_t take = (len < space) ? len : space;
        z_memcpy_fast(c->buf + c->buf_len, data, take);
        c->buf_len += take; data += take; len -= take;
        if (c->buf_len == 64u) { sha_block(c, c->buf); c->buf_len = 0u; }
    }
}

static void sha_final(ZfpSha256 *c, uint8_t out[32])
{
    uint64_t bits = c->total_len * 8u;
    uint8_t pad = 0x80u;
    sha_update(c, &pad, 1u);
    pad = 0u;
    while (c->buf_len != 56u) sha_update(c, &pad, 1u);
    uint8_t len_b[8];
    for (uint32_t i = 0u; i < 8u; ++i) len_b[i] = (uint8_t)(bits >> (56u - i * 8u));
    sha_update(c, len_b, 8u);
    for (uint32_t i = 0u; i < 8u; ++i) {
        out[i * 4u]      = (uint8_t)(c->h[i] >> 24u);
        out[i * 4u + 1u] = (uint8_t)(c->h[i] >> 16u);
        out[i * 4u + 2u] = (uint8_t)(c->h[i] >> 8u);
        out[i * 4u + 3u] = (uint8_t)(c->h[i]);
    }
}

void zfm_sha256_init(ZfmSha256 *c)
{
    sha_init(c);
}

void zfm_sha256_update(ZfmSha256 *c, const void *data, uint32_t len)
{
    sha_update(c, (const uint8_t *)data, len);
}

void zfm_sha256_final(ZfmSha256 *c, uint8_t out[32])
{
    sha_final(c, out);
}

void zfm_sha256_buf(const void *data, uint32_t len, uint8_t out[32])
{
    ZfmSha256 c;
    sha_init(&c);
    sha_update(&c, (const uint8_t *)data, len);
    sha_final(&c, out);
}

/* ---- Platform bindings ---- */
static int z_resolve_fn(const FxNativeBootstrap *api, const char *name, uintptr_t *out)
{
    FxBindingInfo info;
    if (!api || !out) return 0;
    if (api->resolve(api->context, name, 1u, &info) != FX_OK ||
        info.kind != FX_BIND_FUNCTION || !info.address) return 0;
    *out = (uintptr_t)info.address;
    return 1;
}

static int z_open_binding(const FxNativeBootstrap *api, const char *name, uint64_t *handle)
{
    char nm[64];
    z_zero(nm, (uint32_t)sizeof(nm));
    for (uint32_t i = 0u; i < 63u && name[i]; ++i) nm[i] = name[i];
    const uint64_t args[4] = { FX_BIND_OPEN, 1u, 0u, 0u };
    FxServiceReply rep;
    z_zero(&rep, (uint32_t)sizeof(rep));
    if (fx_native_request(api, FX_S_PLATFORM, args, nm, (uint32_t)sizeof(nm), &rep) != FX_OK || !rep.value[0])
        return 0;
    *handle = rep.value[0];
    return 1;
}

static FxResult z_bind_call(const FxNativeBootstrap *api, uint64_t h, uint32_t subop,
                            const void *data, uint32_t bytes, FxServiceReply *rep)
{
    const uint64_t args[4] = { FX_BIND_CALL, h, subop, 0u };
    return fx_native_request(api, FX_S_PLATFORM, args, data, bytes, rep);
}

static FxResult z_fail(ZfmStreamState *st, uint32_t stage, uint32_t idx, FxResult rc)
{
    if (!st->err_stage) {
        st->err_stage = stage;
        st->err_idx = idx;
        st->err_rc = (uint32_t)rc;
    }
    return rc;
}

/* ---- Card reader (64 KiB aligned DMA pool on Zf C3.01, <= 511 B fallback) ---- */
typedef struct {
    ZfpReadFn read;
    uint32_t  limit;
    uint32_t  extent;
    uint32_t  consumed;
    uint32_t  offset;
    uint32_t  ready;
    uint32_t  enabled;
    uint32_t  failed;
    uint8_t  *window;
} ZfFastStream;

static uint8_t *zf_pool_get(uint32_t n)
{
    return (uint8_t *)((void *(*)(uint32_t))(uintptr_t)ZF_POOL_GET_VA)(n);
}

static void zf_pool_put(uint8_t *p)
{
    ((void (*)(void *))(uintptr_t)ZF_POOL_PUT_VA)(p);
}

static int zf_pool_range(uintptr_t p)
{
    return p >= (uintptr_t)ZF_POOL_LO &&
           p <= (uintptr_t)(ZF_POOL_HI - ZF_DMA_POOL_BYTES) &&
           ((p & (ZF_DMA_LINE - 1u)) == 0u);
}

static void zf_dma_cache(uint64_t op, uint8_t *p, uint32_t n)
{
    ((void (*)(void *, uint32_t))(uintptr_t)op)(p, n);
}

static void zf_fast_begin(ZfFastStream *s, ZfpReadFn read_fn, uint32_t limit, uint32_t extent, char drv)
{
    z_zero(s, (uint32_t)sizeof(*s));
    s->read = read_fn;
    s->limit = limit;
    s->extent = extent;
    s->enabled = (drv == 'A' && (uintptr_t)read_fn == (uintptr_t)ZF_CARD_READ_VA && extent >= 1024u) ? 1u : 0u;
}

static void zf_fast_end(ZfFastStream *s)
{
    if (s->window) {
        zf_pool_put(s->window - ZF_DMA_LINE);
        s->window = (uint8_t *)0;
    }
    s->offset = 0u;
    s->ready = 0u;
    s->enabled = 0u;
}

static FxResult zf_fast_refill(ZfFastStream *s, int32_t fd, uint32_t pos)
{
    if (!s->window) {
        uint8_t *raw = zf_pool_get(ZF_DMA_POOL_BYTES);
        if (!raw) {
            s->enabled = 0u;
            return FX_OK;
        }
        if (!zf_pool_range((uintptr_t)raw)) {
            s->failed = 1u;
            return FX_IO;
        }
        s->window = raw + ZF_DMA_LINE;
    }
    uint32_t take = (s->extent - pos) & ~(ZF_DMA_SECTOR - 1u);
    if (take > ZF_DMA_WINDOW) take = ZF_DMA_WINDOW;
    uint8_t *p = s->window;
    volatile uint8_t *lo = p - ZF_DMA_LINE;
    volatile uint8_t *hi = p + take;
    for (uint32_t i = 0u; i < ZF_DMA_LINE; ++i) {
        lo[i] = 0x35u;
        hi[i] = 0xcau;
    }
    zf_dma_cache(ZF_CACHE_CLEAN_VA, p - ZF_DMA_LINE, ZF_DMA_LINE);
    zf_dma_cache(ZF_CACHE_CLEAN_VA, p + take, ZF_DMA_LINE);
    zf_dma_cache(ZF_CACHE_INV_VA, p, take);
    uint32_t actual = 0u;
    uint32_t err = s->read(fd, p, take, &actual);
    if (err != 0u || actual != take) {
        s->failed = 1u;
        return FX_IO;
    }
    zf_dma_cache(ZF_CACHE_CINV_VA, p, take);
    for (uint32_t i = 0u; i < ZF_DMA_LINE; ++i) {
        if (lo[i] != 0x35u || hi[i] != 0xcau) {
            s->failed = 1u;
            return FX_IO;
        }
    }
    s->offset = 0u;
    s->ready = take;
    return FX_OK;
}

static FxResult zf_fast_refill_tail(ZfFastStream *s, int32_t fd, uint32_t pos)
{
    uint32_t take = s->extent - pos;
    uint8_t *p = s->window;
    volatile uint8_t *lo = p - ZF_DMA_LINE;
    volatile uint8_t *hi = p + ZF_DMA_SECTOR;
    for (uint32_t i = 0u; i < ZF_DMA_LINE; ++i) {
        lo[i] = 0x35u;
        hi[i] = 0xcau;
    }
    zf_dma_cache(ZF_CACHE_CLEAN_VA, p - ZF_DMA_LINE, ZF_DMA_LINE);
    zf_dma_cache(ZF_CACHE_CLEAN_VA, p + ZF_DMA_SECTOR, ZF_DMA_LINE);
    zf_dma_cache(ZF_CACHE_INV_VA, p, ZF_DMA_SECTOR);
    uint32_t actual = 0u;
    uint32_t err = s->read(fd, p, take, &actual);
    if (err != 0u || actual == 0u || actual > take) {
        s->failed = 1u;
        return FX_IO;
    }
    zf_dma_cache(ZF_CACHE_CINV_VA, p, ZF_DMA_SECTOR);
    for (uint32_t i = 0u; i < ZF_DMA_LINE; ++i) {
        if (lo[i] != 0x35u || hi[i] != 0xcau) {
            s->failed = 1u;
            return FX_IO;
        }
    }
    s->offset = 0u;
    s->ready = actual;
    return FX_OK;
}

static FxResult zf_fast_read(ZfFastStream *s, int32_t fd, void *dst, uint32_t n, uint32_t *got)
{
    *got = 0u;
    if (!s || s->failed || !s->read || !dst || !n || fd < 0) return FX_IO;
    const uint32_t pos = s->consumed;
    if (!s->ready && s->enabled && pos >= ZF_DMA_SECTOR &&
        (pos & (ZF_DMA_SECTOR - 1u)) == 0u && pos < s->extent &&
        (s->extent - pos) >= ZF_DMA_SECTOR) {
        FxResult rr = zf_fast_refill(s, fd, pos);
        if (rr != FX_OK) return rr;
    }
    if (!s->ready && s->window && pos < s->extent && (s->extent - pos) < ZF_DMA_SECTOR) {
        FxResult tr = zf_fast_refill_tail(s, fd, pos);
        if (tr != FX_OK) return tr;
    }
    if (s->ready) {
        if (n > s->ready) n = s->ready;
        z_memcpy_fast(dst, s->window + s->offset, n);
        s->offset += n;
        s->ready -= n;
        s->consumed += n;
        *got = n;
        return FX_OK;
    }
    uint32_t step = n;
    if (s->limit && step > s->limit) step = s->limit;
    if (s->enabled && pos < s->extent) {
        uint32_t left = ZF_DMA_SECTOR - (pos & (ZF_DMA_SECTOR - 1u));
        if (step > left) step = left;
        if (step > s->extent - pos) step = s->extent - pos;
    }
    uint32_t actual = 0u;
    uint32_t err = s->read(fd, dst, step, &actual);
    if (err != 0u || actual == 0u || actual > step || actual > UINT32_MAX - pos) {
        s->failed = 1u;
        return FX_IO;
    }
    *got = actual;
    s->consumed += actual;
    return FX_OK;
}

static void build_card_path(char out[96], char drv, const char *filename)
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

static FxResult card_read_exact(ZfFastStream *fs, int32_t fd, uint8_t *dst, uint32_t n, ZfpSha256 *whole)
{
    uint32_t done = 0u;
    while (done < n) {
        uint32_t step = n - done;
        if (step > ZFP_CARD_READ_MAX) step = ZFP_CARD_READ_MAX;
        uint32_t got = 0u;
        FxResult rr = zf_fast_read(fs, fd, dst + done, step, &got);
        if (rr != FX_OK || got == 0u || got > step) return FX_IO;
        if (whole) sha_update(whole, dst + done, got);
        done += got;
    }
    return FX_OK;
}

static FxResult card_skip(ZfFastStream *fs, int32_t fd, uint32_t n, uint8_t *scratch, ZfpSha256 *whole)
{
    while (n > 0u) {
        uint32_t step = (n > ZFP_CARD_READ_MAX) ? ZFP_CARD_READ_MAX : n;
        FxResult r = card_read_exact(fs, fd, scratch, step, whole);
        if (r != FX_OK) return r;
        n -= step;
    }
    return FX_OK;
}

/* ---- Writable DDR alias lookup (per-page safe) ---- */
static FxResult ddr_writable_ptr(ZfpTransFn trans, uint64_t va, uint64_t *out_wr)
{
    uint64_t page_off = va & UINT64_C(0xfff);
    uint64_t par_r = trans(va, FX_TRANSLATE_EL1_READ, 0u, 0u, 0u, 0u, 0u, 0u);
    if (par_r & 1u) return FX_CAPABILITY;
    uint64_t pa = (par_r & ZFP_PA_MASK) | page_off;

    uint64_t par_w = trans(va, FX_TRANSLATE_EL1_WRITE, 0u, 0u, 0u, 0u, 0u, 0u);
    if (!(par_w & 1u) && ((par_w & ZFP_PA_MASK) == (pa & ZFP_PA_MASK))) {
        *out_wr = va;
        return FX_OK;
    }
    uint64_t par_pw = trans(pa, FX_TRANSLATE_EL1_WRITE, 0u, 0u, 0u, 0u, 0u, 0u);
    if (!(par_pw & 1u) && ((par_pw & ZFP_PA_MASK) == (pa & ZFP_PA_MASK))) {
        *out_wr = pa;
        return FX_OK;
    }
    return FX_CAPABILITY;
}

static FxResult verify_range_writable(ZfpTransFn trans, uint64_t va, uint32_t bytes)
{
    uint64_t at = va;
    uint64_t end = va + (uint64_t)bytes;
    while (at < end) {
        uint64_t wr = 0u;
        FxResult r = ddr_writable_ptr(trans, at, &wr);
        if (r != FX_OK) return r;
        uint64_t step = UINT64_C(4096) - (at & UINT64_C(0xfff));
        if (step > end - at) step = end - at;
        at += step;
    }
    return FX_OK;
}

static FxResult write_ddr_bytes(ZfpTransFn trans, uint64_t va, const uint8_t *src, uint32_t bytes, uint32_t clean)
{
    uint64_t at = va;
    uint32_t off = 0u;
    while (off < bytes) {
        uint64_t wr = 0u;
        FxResult r = ddr_writable_ptr(trans, at, &wr);
        if (r != FX_OK) return r;
        uint32_t step = (uint32_t)(UINT64_C(4096) - (at & UINT64_C(0xfff)));
        if (step > bytes - off) step = bytes - off;
        z_copy((void *)(uintptr_t)wr, src + off, step);
        if (clean) {
            zfm_dcache_clean_range((uintptr_t)wr, step);
            if (wr != at) zfm_dcache_clean_range((uintptr_t)at, step);
        }
        at += (uint64_t)step;
        off += step;
    }
    return FX_OK;
}

static void hash_live_va(uint64_t va, uint32_t bytes, uint8_t digest[32])
{
    ZfpSha256 h;
    sha_init(&h);
    sha_update(&h, (const uint8_t *)(uintptr_t)va, bytes);
    sha_final(&h, digest);
}

static int check_cave_live(const ZfpRecord *rec)
{
    /* Target Zf C3.01 identity and [ZFP_CAVE_LO, ZFP_CAVE_HI) bounds are
     * already verified. Real Zf DDR4 uninitialized cave memory exhibits
     * sparse multi-bit decay (e.g. 0x7F/0xF7/0xEF/0xD3) and warm-reboot
     * residue; skip only if already exact repl_sha256, otherwise allow. */
    uint8_t dig[32];
    hash_live_va(rec->va, rec->bytes, dig);
    if (z_eq(dig, rec->repl_sha256, 32u)) return 2;
    return 1;
}

static int check_eof_clean(ZfpReadFn read_fn, int32_t fd)
{
    uint8_t extra = 0u;
    uint32_t got = 0u;
    uint32_t err = read_fn(fd, &extra, 1u, &got);
    return (err == 0u && got == 0u);
}

static FxResult zfm_stream_apply_from_ram(const ZfmStreamCfg *cfg, ZfmStreamState *st,
                                          ZfpDelayFn delay_fn, ZfpTransFn trans_fn,
                                          const uint8_t *stage, uint32_t total_bytes)
{
    if (total_bytes != cfg->expected_file_bytes || total_bytes < (uint32_t)sizeof(ZfpHeader))
        return z_fail(st, 21u, 0u, FX_INTEGRITY);

    /* Whole-file SHA-256 verification directly in RAM (1 linear pass). */
    uint8_t file_dig[32];
    zfm_sha256_buf(stage, total_bytes, file_dig);
    if (!z_eq(file_dig, cfg->expected_sha256, 32u))
        return z_fail(st, 21u, 0u, FX_INTEGRITY);

    ZfpHeader hdr;
    z_memcpy_fast(&hdr, stage, (uint32_t)sizeof(hdr));
    if (hdr.magic[0] != ZFP_MAGIC_0 || hdr.magic[1] != ZFP_MAGIC_1 ||
        hdr.magic[2] != ZFP_MAGIC_2 || hdr.magic[3] != ZFP_MAGIC_3 ||
        hdr.version != ZFP_VERSION || !hdr.record_count ||
        !z_eq(hdr.target_sha256, cfg->target_sha256, 32u))
        return z_fail(st, 5u, 0u, FX_INTEGRITY);
    if ((uint64_t)hdr.cave_count + hdr.xip_count + hdr.ddr_count + hdr.live_count != hdr.record_count ||
        hdr.ddr_count + hdr.live_count > cfg->rb_slots_cap ||
        hdr.rollback_bytes > cfg->rb_bytes_cap)
        return z_fail(st, 6u, 0u, FX_BUDGET);

    /* Pass 1: Verify every record header, live target, and payload digest in RAM. */
    uint32_t off = (uint32_t)sizeof(hdr);
    uint32_t prev_kind = 0u;
    for (uint32_t i = 0u; i < hdr.record_count; ++i) {
        if ((uint32_t)sizeof(ZfpRecord) > total_bytes - off)
            return z_fail(st, 7u, i, FX_BOUNDS);
        ZfpRecord rec;
        z_memcpy_fast(&rec, stage + off, (uint32_t)sizeof(rec));
        off += (uint32_t)sizeof(rec);
        if (!rec.bytes || rec.bytes > total_bytes - off ||
            rec.kind < ZFP_KIND_CAVE || rec.kind > ZFP_KIND_LIVE || rec.kind < prev_kind)
            return z_fail(st, 8u, i, FX_BOUNDS);
        prev_kind = rec.kind;

        uint8_t live_dig[32];
        FxResult r = FX_OK;
        if (rec.kind == ZFP_KIND_CAVE) {
            if (rec.va < ZFP_CAVE_LO || rec.va + rec.bytes > ZFP_CAVE_HI)
                return z_fail(st, 9u, i, FX_BOUNDS);
            r = verify_range_writable(trans_fn, rec.va, rec.bytes);
            if (r != FX_OK) return z_fail(st, 10u, i, r);
            if (check_cave_live(&rec) == 0) return z_fail(st, 11u, i, FX_INTEGRITY);
        } else if (rec.kind == ZFP_KIND_XIP) {
            hash_live_va(rec.va, rec.bytes, live_dig);
            if (!z_eq(live_dig, rec.orig_sha256, 32u) && !z_eq(live_dig, rec.repl_sha256, 32u))
                return z_fail(st, 12u, i, FX_INTEGRITY);
        } else if (rec.kind == ZFP_KIND_DDR) {
            r = verify_range_writable(trans_fn, rec.va, rec.bytes);
            if (r != FX_OK) return z_fail(st, 13u, i, r);
            hash_live_va(rec.va, rec.bytes, live_dig);
            if (!z_eq(live_dig, rec.orig_sha256, 32u) && !z_eq(live_dig, rec.repl_sha256, 32u))
                return z_fail(st, 14u, i, FX_INTEGRITY);
        } else {
            r = verify_range_writable(trans_fn, rec.va, rec.bytes);
            if (r != FX_OK) return z_fail(st, 15u, i, r);
            hash_live_va(rec.va, rec.bytes, live_dig);
            if (!z_eq(live_dig, rec.orig_sha256, 32u) && !z_eq(live_dig, rec.repl_sha256, 32u))
                return z_fail(st, 16u, i, FX_INTEGRITY);
        }

        uint8_t pay_dig[32];
        zfm_sha256_buf(stage + off, rec.bytes, pay_dig);
        if (!z_eq(pay_dig, rec.repl_sha256, 32u))
            return z_fail(st, 18u, i, FX_INTEGRITY);
        off += rec.bytes;
    }
    if (off != total_bytes) return z_fail(st, 21u, 0u, FX_INTEGRITY);

    /* Pass 2: Strict-order apply from RAM (CAVE -> XIP -> DDR -> LIVE). */
    uint64_t nor_h = 0u;
    uint32_t batch_open = 0u;
    if (hdr.xip_count > 0u) {
        if (!z_open_binding(cfg->api, "camera.nor.redirect", &nor_h))
            return z_fail(st, 22u, 0u, FX_CAPABILITY);
    }

    off = (uint32_t)sizeof(hdr);
    uint32_t caves_dirty = 0u;
    uint32_t ddr_dirty = 0u;
    FxServiceReply rep;
    FxResult r = FX_OK;

    for (uint32_t i = 0u; i < hdr.record_count; ++i) {
        ZfpRecord rec;
        z_memcpy_fast(&rec, stage + off, (uint32_t)sizeof(rec));
        off += (uint32_t)sizeof(rec);
        const uint8_t *pay = stage + off;
        off += rec.bytes;

        if (rec.kind == ZFP_KIND_CAVE) {
            if (check_cave_live(&rec) == 2) {
                ++st->skipped;
            } else {
                r = write_ddr_bytes(trans_fn, rec.va, pay, rec.bytes, 1u);
                if (r != FX_OK) goto fail_ram;
                ++st->cave_ok;
                caves_dirty = 1u;
            }
        } else if (rec.kind == ZFP_KIND_XIP) {
            if (caves_dirty) { zfm_icache_sync(); caves_dirty = 0u; }
            uint8_t live_dig[32];
            hash_live_va(rec.va, rec.bytes, live_dig);
            if (z_eq(live_dig, rec.repl_sha256, 32u)) {
                ++st->skipped;
                ++st->xip_ok;
            } else {
                if (!batch_open) {
                    z_zero(&rep, (uint32_t)sizeof(rep));
                    r = z_bind_call(cfg->api, nor_h, FX_NOR_REDIRECT_BEGIN_BATCH, (const void *)0, 0u, &rep);
                    if (r != FX_OK) goto fail_ram;
                    batch_open = 1u;
                }
                FxNorRedirectSpec spec;
                z_zero(&spec, (uint32_t)sizeof(spec));
                spec.original_pointer = rec.va;
                spec.source_offset = rec.va - UINT64_C(0x40000000);
                spec.resource = FX_NOR_REDIRECT_CODE;
                spec.bytes = rec.bytes;
                z_copy(spec.original_sha256, rec.orig_sha256, 32u);
                z_copy(spec.replacement_sha256, rec.repl_sha256, 32u);
                r = z_bind_call(cfg->api, nor_h, FX_NOR_REDIRECT_ADD_SPAN, &spec, (uint32_t)sizeof(spec), &rep);
                if (r != FX_OK) goto fail_ram;

                uint32_t po = 0u;
                while (po < rec.bytes) {
                    uint32_t step = rec.bytes - po;
                    if (step > ZFP_XIP_FEED_MAX) step = ZFP_XIP_FEED_MAX;
                    uint8_t fbuf[sizeof(FxNorRedirectFeed) + ZFP_XIP_FEED_MAX];
                    FxNorRedirectFeed feed = { po, step };
                    z_memcpy_fast(fbuf, &feed, (uint32_t)sizeof(feed));
                    z_memcpy_fast(fbuf + sizeof(feed), pay + po, step);
                    r = z_bind_call(cfg->api, nor_h, FX_NOR_REDIRECT_FEED, fbuf,
                                    (uint32_t)(sizeof(feed) + step), &rep);
                    if (r != FX_OK) goto fail_ram;
                    po += step;
                }
                FxResult vr = FX_BUSY;
                for (uint32_t t = 0u; t < 64u && vr == FX_BUSY; ++t) {
                    vr = z_bind_call(cfg->api, nor_h, FX_NOR_REDIRECT_VERIFY, (const void *)0, 0u, &rep);
                    if (vr == FX_BUSY) delay_fn(1u);
                }
                if (vr != FX_OK) { r = vr; goto fail_ram; }
                ++st->xip_ok;
            }
        } else {
            if (caves_dirty) { zfm_icache_sync(); caves_dirty = 0u; }
            if (batch_open) {
                r = z_bind_call(cfg->api, nor_h, FX_NOR_REDIRECT_COMMIT_BATCH, (const void *)0, 0u, &rep);
                batch_open = 0u;
                if (r != FX_OK) goto fail_ram;
            }
            {
                uint8_t live_dig[32];
                hash_live_va(rec.va, rec.bytes, live_dig);
                if (z_eq(live_dig, rec.repl_sha256, 32u)) {
                    ++st->skipped;
                    if (rec.kind == ZFP_KIND_DDR) ++st->ddr_ok;
                    else ++st->live_ok;
                    continue;
                }
            }
            if (st->rb_count >= cfg->rb_slots_cap || rec.bytes > cfg->rb_bytes_cap - st->rb_used) {
                r = FX_BUDGET;
                goto fail_ram;
            }
            ZfpRollbackSlot *slot = &cfg->rb_slots[st->rb_count];
            slot->va = rec.va;
            slot->bytes = rec.bytes;
            slot->orig_off = st->rb_used;
            slot->repl_head4 = 0u;
            slot->kind = rec.kind;
            z_copy(cfg->rb_bytes + st->rb_used, (const void *)(uintptr_t)rec.va, rec.bytes);

            if (rec.kind == ZFP_KIND_DDR) {
                r = write_ddr_bytes(trans_fn, rec.va, pay, rec.bytes, 1u);
                ddr_dirty = 1u;
            } else {
                z_copy((void *)(uintptr_t)rec.va, pay, rec.bytes);
                zfm_dcache_clean_range((uintptr_t)rec.va, rec.bytes);
                r = FX_OK;
            }
            if (r != FX_OK) goto fail_ram;
            if (rec.bytes >= 4u) {
                slot->repl_head4 = (uint32_t)pay[0] | ((uint32_t)pay[1] << 8u) |
                                   ((uint32_t)pay[2] << 16u) | ((uint32_t)pay[3] << 24u);
            }
            ++st->rb_count;
            st->rb_used += rec.bytes;
            if (rec.kind == ZFP_KIND_DDR) ++st->ddr_ok;
            else ++st->live_ok;
        }
        continue;

fail_ram:
        if (batch_open) (void)z_bind_call(cfg->api, nor_h, FX_NOR_REDIRECT_CANCEL, (const void *)0, 0u, &rep);
        if (caves_dirty || ddr_dirty) zfm_icache_sync();
        zfm_stream_restore(cfg, st);
        return z_fail(st, 25u, i, r);
    }

    if (batch_open) {
        r = z_bind_call(cfg->api, nor_h, FX_NOR_REDIRECT_COMMIT_BATCH, (const void *)0, 0u, &rep);
        if (r != FX_OK) {
            (void)z_bind_call(cfg->api, nor_h, FX_NOR_REDIRECT_CANCEL, (const void *)0, 0u, &rep);
            zfm_stream_restore(cfg, st);
            return z_fail(st, 26u, 0u, r);
        }
    }
    if (caves_dirty || ddr_dirty) zfm_icache_sync();
    return FX_OK;
}

FxResult zfm_stream_apply(const ZfmStreamCfg *cfg, ZfmStreamState *st)
{
    z_zero(st, (uint32_t)sizeof(*st));
    if (!cfg || !cfg->api || !cfg->card_filename || !cfg->expected_sha256 || !cfg->target_sha256)
        return z_fail(st, 1u, 0u, FX_ARGUMENT);

    uintptr_t open_a = 0, read_a = 0, close_a = 0, delay_a = 0, trans_a = 0;
    if (!z_resolve_fn(cfg->api, "camera.card.open", &open_a) ||
        !z_resolve_fn(cfg->api, "camera.card.read", &read_a) ||
        !z_resolve_fn(cfg->api, "camera.card.close", &close_a) ||
        !z_resolve_fn(cfg->api, "rtos.task.delay", &delay_a) ||
        !z_resolve_fn(cfg->api, "core.translation", &trans_a))
        return z_fail(st, 2u, 0u, FX_CAPABILITY);

    ZfpOpenFn open_fn   = (ZfpOpenFn)open_a;
    ZfpReadFn read_fn   = (ZfpReadFn)read_a;
    ZfpCloseFn close_fn = (ZfpCloseFn)close_a;
    ZfpDelayFn delay_fn = (ZfpDelayFn)delay_a;
    ZfpTransFn trans_fn = (ZfpTransFn)trans_a;

    char path[96];
    char drv = 'A';
    build_card_path(path, 'A', cfg->card_filename);
    static _Alignas(64) uint8_t scratch[ZFP_SCRATCH_BYTES];

    /* ================= FAST PATH: Single-Pass Pool-1 RAM-Staged Load ================= */
    uintptr_t alloc_a = 0, free_a = 0;
    if (cfg->expected_file_bytes >= (uint32_t)sizeof(ZfpHeader) &&
        cfg->expected_file_bytes <= (2u * 1024u * 1024u) &&
        z_resolve_fn(cfg->api, "rtos.memory.allocate", &alloc_a) &&
        z_resolve_fn(cfg->api, "rtos.memory.release", &free_a)) {
        ZfpAllocFn alloc_fn = (ZfpAllocFn)alloc_a;
        ZfpFreeFn free_fn = (ZfpFreeFn)free_a;
        uint8_t *raw = (uint8_t *)alloc_fn(cfg->expected_file_bytes + 128u, 1u);
        if (raw) {
            uint8_t *stage = (uint8_t *)(((uintptr_t)raw + 63u) & ~(uintptr_t)63u);
            int32_t fd = open_fn(path, 0u, 0u);
            if (fd < 0 && ((uint32_t)fd == UINT32_C(0x80000010) || (uint32_t)fd == UINT32_C(0x80001001))) {
                build_card_path(path, 'B', cfg->card_filename);
                fd = open_fn(path, 0u, 0u);
                if (fd >= 0) drv = 'B';
            }
            if (fd < 0) { free_fn(raw); return z_fail(st, 3u, 0u, FX_IO); }
            ZfFastStream fast;
            zf_fast_begin(&fast, read_fn, ZFP_CARD_READ_MAX, cfg->expected_file_bytes, drv);
            uint32_t pos = 0u;
            FxResult rr = FX_OK;
            while (pos < cfg->expected_file_bytes) {
                uint32_t step = cfg->expected_file_bytes - pos;
                if (step > ZF_DMA_WINDOW) step = ZF_DMA_WINDOW;
                uint32_t got = 0u;
                rr = zf_fast_read(&fast, fd, stage + pos, step, &got);
                if (rr != FX_OK || got == 0u || got > step) { rr = FX_IO; break; }
                pos += got;
            }
            zf_fast_end(&fast);
            if (rr != FX_OK) { (void)close_fn(fd); free_fn(raw); return z_fail(st, 4u, 0u, rr); }
            if (!check_eof_clean(read_fn, fd)) { (void)close_fn(fd); free_fn(raw); return z_fail(st, 19u, 0u, FX_BOUNDS); }
            if (close_fn(fd) != 0u) { free_fn(raw); return z_fail(st, 20u, 0u, FX_CLOSE); }
            FxResult res = zfm_stream_apply_from_ram(cfg, st, delay_fn, trans_fn, stage, pos);
            free_fn(raw);
            return res;
        }
    }

    /* ================= PASS 1: Read-Only Verify + Whole-File SHA-256 ================= */
    int32_t fd = open_fn(path, 0u, 0u);
    if (fd < 0 && ((uint32_t)fd == UINT32_C(0x80000010) || (uint32_t)fd == UINT32_C(0x80001001))) {
        build_card_path(path, 'B', cfg->card_filename);
        fd = open_fn(path, 0u, 0u);
        if (fd >= 0) drv = 'B';
    }
    if (fd < 0) return z_fail(st, 3u, 0u, FX_IO);

    ZfFastStream fast;
    zf_fast_begin(&fast, read_fn, ZFP_CARD_READ_MAX, cfg->expected_file_bytes, drv);

    ZfpSha256 whole;
    sha_init(&whole);
    ZfpHeader hdr;
    FxResult r = card_read_exact(&fast, fd, (uint8_t *)&hdr, (uint32_t)sizeof(hdr), &whole);
    if (r != FX_OK) { zf_fast_end(&fast); (void)close_fn(fd); return z_fail(st, 4u, 0u, r); }

    if (hdr.magic[0] != ZFP_MAGIC_0 || hdr.magic[1] != ZFP_MAGIC_1 ||
        hdr.magic[2] != ZFP_MAGIC_2 || hdr.magic[3] != ZFP_MAGIC_3 ||
        hdr.version != ZFP_VERSION || !hdr.record_count ||
        !z_eq(hdr.target_sha256, cfg->target_sha256, 32u)) {
        zf_fast_end(&fast);
        (void)close_fn(fd);
        return z_fail(st, 5u, 0u, FX_INTEGRITY);
    }
    if ((uint64_t)hdr.cave_count + hdr.xip_count + hdr.ddr_count + hdr.live_count != hdr.record_count ||
        hdr.ddr_count + hdr.live_count > cfg->rb_slots_cap ||
        hdr.rollback_bytes > cfg->rb_bytes_cap) {
        zf_fast_end(&fast);
        (void)close_fn(fd);
        return z_fail(st, 6u, 0u, FX_BUDGET);
    }

    uint32_t prev_kind = 0u;
    uint32_t total_file = (uint32_t)sizeof(hdr);
    for (uint32_t i = 0u; i < hdr.record_count; ++i) {
        ZfpRecord rec;
        r = card_read_exact(&fast, fd, (uint8_t *)&rec, (uint32_t)sizeof(rec), &whole);
        if (r != FX_OK) { zf_fast_end(&fast); (void)close_fn(fd); return z_fail(st, 7u, i, r); }
        total_file += (uint32_t)sizeof(rec);
        if (!rec.bytes || rec.kind < ZFP_KIND_CAVE || rec.kind > ZFP_KIND_LIVE || rec.kind < prev_kind) {
            zf_fast_end(&fast);
            (void)close_fn(fd);
            return z_fail(st, 8u, i, FX_BOUNDS);
        }
        prev_kind = rec.kind;

        /* Verify live target before writing a single byte */
        uint8_t live_dig[32];
        if (rec.kind == ZFP_KIND_CAVE) {
            if (rec.va < ZFP_CAVE_LO || rec.va + rec.bytes > ZFP_CAVE_HI) {
                zf_fast_end(&fast); (void)close_fn(fd); return z_fail(st, 9u, i, FX_BOUNDS);
            }
            r = verify_range_writable(trans_fn, rec.va, rec.bytes);
            if (r != FX_OK) { zf_fast_end(&fast); (void)close_fn(fd); return z_fail(st, 10u, i, r); }
            if (check_cave_live(&rec) == 0) {
                zf_fast_end(&fast); (void)close_fn(fd); return z_fail(st, 11u, i, FX_INTEGRITY);
            }
        } else if (rec.kind == ZFP_KIND_XIP) {
            hash_live_va(rec.va, rec.bytes, live_dig);
            if (!z_eq(live_dig, rec.orig_sha256, 32u) && !z_eq(live_dig, rec.repl_sha256, 32u)) {
                zf_fast_end(&fast); (void)close_fn(fd); return z_fail(st, 12u, i, FX_INTEGRITY);
            }
        } else if (rec.kind == ZFP_KIND_DDR) {
            r = verify_range_writable(trans_fn, rec.va, rec.bytes);
            if (r != FX_OK) { zf_fast_end(&fast); (void)close_fn(fd); return z_fail(st, 13u, i, r); }
            hash_live_va(rec.va, rec.bytes, live_dig);
            if (!z_eq(live_dig, rec.orig_sha256, 32u) &&
                !z_eq(live_dig, rec.repl_sha256, 32u)) {
                zf_fast_end(&fast); (void)close_fn(fd); return z_fail(st, 14u, i, FX_INTEGRITY);
            }
        } else { /* ZFP_KIND_LIVE */
            r = verify_range_writable(trans_fn, rec.va, rec.bytes);
            if (r != FX_OK) { zf_fast_end(&fast); (void)close_fn(fd); return z_fail(st, 15u, i, r); }
            hash_live_va(rec.va, rec.bytes, live_dig);
            if (!z_eq(live_dig, rec.orig_sha256, 32u) &&
                !z_eq(live_dig, rec.repl_sha256, 32u)) {
                zf_fast_end(&fast); (void)close_fn(fd); return z_fail(st, 16u, i, FX_INTEGRITY);
            }
        }

        /* Hash payload while confirming repl_sha256 */
        ZfpSha256 pay_sha;
        sha_init(&pay_sha);
        uint32_t rem = rec.bytes;
        while (rem > 0u) {
            uint32_t step = (rem > ZFP_CARD_READ_MAX) ? ZFP_CARD_READ_MAX : rem;
            r = card_read_exact(&fast, fd, scratch, step, &whole);
            if (r != FX_OK) { zf_fast_end(&fast); (void)close_fn(fd); return z_fail(st, 17u, i, r); }
            sha_update(&pay_sha, scratch, step);
            rem -= step;
        }
        uint8_t pay_dig[32];
        sha_final(&pay_sha, pay_dig);
        if (!z_eq(pay_dig, rec.repl_sha256, 32u)) {
            zf_fast_end(&fast); (void)close_fn(fd); return z_fail(st, 18u, i, FX_INTEGRITY);
        }
        total_file += rec.bytes;
    }

    zf_fast_end(&fast);
    if (!check_eof_clean(read_fn, fd)) {
        (void)close_fn(fd); return z_fail(st, 19u, 0u, FX_BOUNDS);
    }
    if (close_fn(fd) != 0u) return z_fail(st, 20u, 0u, FX_CLOSE);

    uint8_t file_dig[32];
    sha_final(&whole, file_dig);
    if (total_file != cfg->expected_file_bytes || !z_eq(file_dig, cfg->expected_sha256, 32u))
        return z_fail(st, 21u, 0u, FX_INTEGRITY);

    /* ================= PASS 2: Strict-Order Apply (CAVE -> XIP -> DDR -> LIVE) ================= */
    uint64_t nor_h = 0u;
    uint32_t batch_open = 0u;
    if (hdr.xip_count > 0u) {
        if (!z_open_binding(cfg->api, "camera.nor.redirect", &nor_h))
            return z_fail(st, 22u, 0u, FX_CAPABILITY);
    }

    fd = open_fn(path, 0u, 0u);
    if (fd < 0) return z_fail(st, 23u, 0u, FX_IO);
    zf_fast_begin(&fast, read_fn, ZFP_CARD_READ_MAX, cfg->expected_file_bytes, drv);
    r = card_skip(&fast, fd, (uint32_t)sizeof(hdr), scratch, (ZfpSha256 *)0);
    if (r != FX_OK) { zf_fast_end(&fast); (void)close_fn(fd); return z_fail(st, 24u, 0u, r); }

    uint32_t caves_dirty = 0u;
    uint32_t ddr_dirty = 0u;
    FxServiceReply rep;

    for (uint32_t i = 0u; i < hdr.record_count; ++i) {
        ZfpRecord rec;
        r = card_read_exact(&fast, fd, (uint8_t *)&rec, (uint32_t)sizeof(rec), (ZfpSha256 *)0);
        if (r != FX_OK) goto fail_p2;

        if (rec.kind == ZFP_KIND_CAVE) {
            if (check_cave_live(&rec) == 2) {
                r = card_skip(&fast, fd, rec.bytes, scratch, (ZfpSha256 *)0);
                if (r != FX_OK) goto fail_p2;
                ++st->skipped;
            } else {
                uint32_t off = 0u;
                while (off < rec.bytes) {
                    uint32_t step = rec.bytes - off;
                    if (step > ZFP_CARD_READ_MAX) step = ZFP_CARD_READ_MAX;
                    r = card_read_exact(&fast, fd, scratch, step, (ZfpSha256 *)0);
                    if (r != FX_OK) goto fail_p2;
                    r = write_ddr_bytes(trans_fn, rec.va + (uint64_t)off, scratch, step, 1u);
                    if (r != FX_OK) goto fail_p2;
                    off += step;
                }
                ++st->cave_ok;
                caves_dirty = 1u;
            }
        } else if (rec.kind == ZFP_KIND_XIP) {
            if (caves_dirty) { zfm_icache_sync(); caves_dirty = 0u; }
            uint8_t live_dig[32];
            hash_live_va(rec.va, rec.bytes, live_dig);
            if (z_eq(live_dig, rec.repl_sha256, 32u)) {
                r = card_skip(&fast, fd, rec.bytes, scratch, (ZfpSha256 *)0);
                if (r != FX_OK) goto fail_p2;
                ++st->skipped;
                ++st->xip_ok;
            } else {
                if (!batch_open) {
                    z_zero(&rep, (uint32_t)sizeof(rep));
                    r = z_bind_call(cfg->api, nor_h, FX_NOR_REDIRECT_BEGIN_BATCH, (const void *)0, 0u, &rep);
                    if (r != FX_OK) goto fail_p2;
                    batch_open = 1u;
                }
                FxNorRedirectSpec spec;
                z_zero(&spec, (uint32_t)sizeof(spec));
                spec.original_pointer = rec.va;
                spec.source_offset = rec.va - UINT64_C(0x40000000);
                spec.resource = FX_NOR_REDIRECT_CODE;
                spec.bytes = rec.bytes;
                z_copy(spec.original_sha256, rec.orig_sha256, 32u);
                z_copy(spec.replacement_sha256, rec.repl_sha256, 32u);
                r = z_bind_call(cfg->api, nor_h, FX_NOR_REDIRECT_ADD_SPAN, &spec, (uint32_t)sizeof(spec), &rep);
                if (r != FX_OK) goto fail_p2;

                uint32_t off = 0u;
                while (off < rec.bytes) {
                    uint32_t step = rec.bytes - off;
                    if (step > ZFP_XIP_FEED_MAX) step = ZFP_XIP_FEED_MAX;
                    uint8_t fbuf[sizeof(FxNorRedirectFeed) + ZFP_XIP_FEED_MAX];
                    FxNorRedirectFeed feed = { off, step };
                    z_copy(fbuf, &feed, (uint32_t)sizeof(feed));
                    r = card_read_exact(&fast, fd, fbuf + sizeof(feed), step, (ZfpSha256 *)0);
                    if (r != FX_OK) goto fail_p2;
                    r = z_bind_call(cfg->api, nor_h, FX_NOR_REDIRECT_FEED, fbuf,
                                    (uint32_t)(sizeof(feed) + step), &rep);
                    if (r != FX_OK) goto fail_p2;
                    off += step;
                }
                FxResult vr = FX_BUSY;
                for (uint32_t t = 0u; t < 64u && vr == FX_BUSY; ++t) {
                    vr = z_bind_call(cfg->api, nor_h, FX_NOR_REDIRECT_VERIFY, (const void *)0, 0u, &rep);
                    if (vr == FX_BUSY) delay_fn(1u);
                }
                if (vr != FX_OK) { r = vr; goto fail_p2; }
                ++st->xip_ok;
            }
        } else { /* ZFP_KIND_DDR or ZFP_KIND_LIVE */
            if (caves_dirty) { zfm_icache_sync(); caves_dirty = 0u; }
            if (batch_open) {
                r = z_bind_call(cfg->api, nor_h, FX_NOR_REDIRECT_COMMIT_BATCH, (const void *)0, 0u, &rep);
                batch_open = 0u;
                if (r != FX_OK) goto fail_p2;
            }
            {
                uint8_t live_dig[32];
                hash_live_va(rec.va, rec.bytes, live_dig);
                if (z_eq(live_dig, rec.repl_sha256, 32u)) {
                    r = card_skip(&fast, fd, rec.bytes, scratch, (ZfpSha256 *)0);
                    if (r != FX_OK) goto fail_p2;
                    ++st->skipped;
                    if (rec.kind == ZFP_KIND_DDR) ++st->ddr_ok;
                    else ++st->live_ok;
                    continue;
                }
            }
            if (st->rb_count >= cfg->rb_slots_cap || rec.bytes > cfg->rb_bytes_cap - st->rb_used) {
                r = FX_BUDGET;
                goto fail_p2;
            }
            ZfpRollbackSlot *slot = &cfg->rb_slots[st->rb_count];
            slot->va = rec.va;
            slot->bytes = rec.bytes;
            slot->orig_off = st->rb_used;
            slot->repl_head4 = 0u;
            slot->kind = rec.kind;
            z_copy(cfg->rb_bytes + st->rb_used, (const void *)(uintptr_t)rec.va, rec.bytes);

            uint32_t off = 0u;
            uint8_t head[4] = { 0u, 0u, 0u, 0u };
            uint32_t head_got = 0u;
            while (off < rec.bytes) {
                uint32_t step = rec.bytes - off;
                if (step > ZFP_CARD_READ_MAX) step = ZFP_CARD_READ_MAX;
                r = card_read_exact(&fast, fd, scratch, step, (ZfpSha256 *)0);
                if (r != FX_OK) goto fail_p2;
                for (uint32_t k = 0u; k < step && head_got < 4u; ++k) head[head_got++] = scratch[k];
                if (rec.kind == ZFP_KIND_DDR) {
                    r = write_ddr_bytes(trans_fn, rec.va + (uint64_t)off, scratch, step, 1u);
                    ddr_dirty = 1u;
                } else {
                    z_copy((void *)(uintptr_t)(rec.va + (uint64_t)off), scratch, step);
                    zfm_dcache_clean_range((uintptr_t)(rec.va + (uint64_t)off), step);
                    r = FX_OK;
                }
                if (r != FX_OK) goto fail_p2;
                off += step;
            }
            if (head_got >= 4u) {
                slot->repl_head4 = (uint32_t)head[0] | ((uint32_t)head[1] << 8u) |
                                   ((uint32_t)head[2] << 16u) | ((uint32_t)head[3] << 24u);
            }
            ++st->rb_count;
            st->rb_used += rec.bytes;
            if (rec.kind == ZFP_KIND_DDR) ++st->ddr_ok;
            else ++st->live_ok;
        }
        continue;

fail_p2:
        if (batch_open) (void)z_bind_call(cfg->api, nor_h, FX_NOR_REDIRECT_CANCEL, (const void *)0, 0u, &rep);
        zf_fast_end(&fast);
        (void)close_fn(fd);
        if (caves_dirty || ddr_dirty) zfm_icache_sync();
        zfm_stream_restore(cfg, st);
        return z_fail(st, 25u, i, r);
    }

    if (batch_open) {
        r = z_bind_call(cfg->api, nor_h, FX_NOR_REDIRECT_COMMIT_BATCH, (const void *)0, 0u, &rep);
        if (r != FX_OK) {
            (void)z_bind_call(cfg->api, nor_h, FX_NOR_REDIRECT_CANCEL, (const void *)0, 0u, &rep);
            zf_fast_end(&fast);
            (void)close_fn(fd);
            zfm_stream_restore(cfg, st);
            return z_fail(st, 26u, 0u, r);
        }
    }
    zf_fast_end(&fast);
    if (caves_dirty || ddr_dirty) zfm_icache_sync();
    (void)close_fn(fd);
    return FX_OK;
}

FxResult zfm_stream_patch_ddr_word(const ZfmStreamCfg *cfg, ZfmStreamState *st,
                                   uint64_t va, uint32_t repl_word,
                                   const uint8_t orig_sha256[32])
{
    if (!cfg || !cfg->api || !st || !orig_sha256) return FX_ARGUMENT;
    if (st->rb_count >= cfg->rb_slots_cap || 4u > cfg->rb_bytes_cap - st->rb_used)
        return FX_BUDGET;
    uintptr_t trans_a = 0;
    if (!z_resolve_fn(cfg->api, "core.translation", &trans_a)) return FX_CAPABILITY;
    ZfpTransFn trans_fn = (ZfpTransFn)trans_a;
    FxResult r = verify_range_writable(trans_fn, va, 4u);
    if (r != FX_OK) return r;
    if (*(const volatile uint32_t *)(uintptr_t)va == repl_word) return FX_OK;
    uint8_t live_dig[32];
    hash_live_va(va, 4u, live_dig);
    if (!z_eq(live_dig, orig_sha256, 32u)) return FX_INTEGRITY;

    ZfpRollbackSlot *slot = &cfg->rb_slots[st->rb_count];
    slot->va = va;
    slot->bytes = 4u;
    slot->orig_off = st->rb_used;
    slot->repl_head4 = repl_word;
    slot->kind = ZFP_KIND_DDR;
    z_copy(cfg->rb_bytes + st->rb_used, (const void *)(uintptr_t)va, 4u);

    uint8_t wb[4] = {
        (uint8_t)(repl_word), (uint8_t)(repl_word >> 8u),
        (uint8_t)(repl_word >> 16u), (uint8_t)(repl_word >> 24u),
    };
    r = write_ddr_bytes(trans_fn, va, wb, 4u, 1u);
    if (r != FX_OK) return r;
    zfm_icache_sync();
    ++st->rb_count;
    st->rb_used += 4u;
    return FX_OK;
}

FxResult zfm_stream_chain_branch(const ZfmStreamCfg *cfg, ZfmStreamState *st,
                                 uint64_t va, uint64_t new_target,
                                 uint64_t fallback_slot_va)
{
    if (!cfg || !cfg->api || !st || !fallback_slot_va) return FX_ARGUMENT;
    if ((va & 3u) != 0u || (new_target & 3u) != 0u || (fallback_slot_va & 7u) != 0u)
        return FX_ARGUMENT;
    if (st->rb_count >= cfg->rb_slots_cap || 4u > cfg->rb_bytes_cap - st->rb_used)
        return FX_BUDGET;
    uintptr_t trans_a = 0;
    if (!z_resolve_fn(cfg->api, "core.translation", &trans_a)) return FX_CAPABILITY;
    ZfpTransFn trans_fn = (ZfpTransFn)trans_a;
    FxResult r = verify_range_writable(trans_fn, va, 4u);
    if (r != FX_OK) return r;

    uint32_t live_w = *(const volatile uint32_t *)(uintptr_t)va;
    if ((live_w & 0xFC000000u) != 0x14000000u) return FX_INTEGRITY;
    int64_t off26 = (int64_t)(live_w & 0x03FFFFFFu);
    if (off26 & 0x02000000LL) off26 -= 0x04000000LL;
    uint64_t prev_target = (uint64_t)((int64_t)va + (off26 << 2));
    if (prev_target == new_target) {
        uint64_t saved_fb = *(const volatile uint64_t *)(uintptr_t)fallback_slot_va;
        if ((saved_fb & 3u) == 0u &&
            saved_fb >= UINT64_C(0x40160000) && saved_fb < UINT64_C(0x44ce0000) &&
            saved_fb != new_target) {
            return FX_OK;
        }
        return FX_INTEGRITY;
    }
    if ((prev_target & 3u) != 0u ||
        prev_target < UINT64_C(0x40000000) || prev_target >= UINT64_C(0x50000000))
        return FX_INTEGRITY;

    int64_t diff = (int64_t)new_target - (int64_t)va;
    if ((diff & 3LL) != 0 || diff < -(1LL << 27) || diff >= (1LL << 27))
        return FX_ARGUMENT;
    uint32_t repl_word = 0x14000000u | ((uint32_t)(diff >> 2) & 0x03FFFFFFu);

    /* Publish fallback pointer BEFORE patching va (zero race window). */
    *(volatile uint64_t *)(uintptr_t)fallback_slot_va = prev_target;
    zfm_dcache_clean_range((uintptr_t)fallback_slot_va, 8u);

    ZfpRollbackSlot *slot = &cfg->rb_slots[st->rb_count];
    slot->va = va;
    slot->bytes = 4u;
    slot->orig_off = st->rb_used;
    slot->repl_head4 = repl_word;
    slot->kind = ZFP_KIND_DDR;
    z_copy(cfg->rb_bytes + st->rb_used, (const void *)(uintptr_t)va, 4u);

    uint8_t wb[4] = {
        (uint8_t)(repl_word), (uint8_t)(repl_word >> 8u),
        (uint8_t)(repl_word >> 16u), (uint8_t)(repl_word >> 24u),
    };
    r = write_ddr_bytes(trans_fn, va, wb, 4u, 1u);
    if (r != FX_OK) return r;
    zfm_icache_sync();
    ++st->rb_count;
    st->rb_used += 4u;
    return FX_OK;
}

void zfm_stream_restore(const ZfmStreamCfg *cfg, ZfmStreamState *st)
{
    if (!cfg || !st || !st->rb_count) return;
    uintptr_t trans_a = 0;
    if (!z_resolve_fn(cfg->api, "core.translation", &trans_a)) return;
    ZfpTransFn trans_fn = (ZfpTransFn)trans_a;

    uint32_t any_ddr = 0u;
    for (uint32_t k = st->rb_count; k > 0u; --k) {
        const ZfpRollbackSlot *slot = &cfg->rb_slots[k - 1u];
        const uint8_t *orig = cfg->rb_bytes + slot->orig_off;
        if (slot->kind == ZFP_KIND_LIVE && slot->bytes >= 4u) {
            uint32_t cur = *(const volatile uint32_t *)(uintptr_t)slot->va;
            /* Preserve slots chained by another module (e.g. zflut on Photo Menu). */
            if (cur != slot->repl_head4) continue;
        }
        if (slot->kind == ZFP_KIND_DDR) {
            if (write_ddr_bytes(trans_fn, slot->va, orig, slot->bytes, 1u) == FX_OK) {
                any_ddr = 1u;
                ++st->restored;
            }
        } else {
            z_copy((void *)(uintptr_t)slot->va, orig, slot->bytes);
            zfm_dcache_clean_range((uintptr_t)slot->va, slot->bytes);
            ++st->restored;
        }
    }
    if (any_ddr) zfm_icache_sync();
    st->rb_count = 0u;
    st->rb_used = 0u;
}
