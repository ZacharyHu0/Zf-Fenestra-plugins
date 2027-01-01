/* SPDX-License-Identifier: GPL-3.0-only
 * zf-more-ctrl - Fenestra v1.0 native v4 resident module for Nikon Zf C3.01.
 * Strict three-feature bundle: Shutter Shield + QWERTY keyboard + Delete button.
 *
 * Applies the offline-generated strict patch table (src/generated/patch_table.h):
 *   - DDR-backed pages (low/high window) and LIVE RAM cells are written in place
 *     after a preimage check against the embedded originals (cave-window records
 *     skip the check: real hardware reads 0xFF fill there);
 *   - XIP pages are shadowed: copy the live 4 KiB page, apply the patch, replace
 *     the VA mapping through the same MMU walker/publish sequence used by
 *     zf-vpmods / zf-c64-slots;
 *   - page 0x40338000 (Fenestra menu.text route + delete-button glue writes) is
 *     deferred until the Fenestra route branch to 0x401a0240 is observed, then
 *     copied live, patched, and remapped.
 */
#include "fenestra.h"
#include "fenestra_native_sdk.h"
#include "fenestra_platform.h"
#include "fenestra_mmu_context.h"
#include "generated/patch_table.h"

#include <stddef.h>
#include <stdint.h>

#define ZFMC_VERSION_STRING "1.0.0"
#define ZFMC_DIAG_SKIP_ADDR UINT64_C(0xa035b46b8)
#define ZFMC_DIAG_PORT3_ADDR UINT64_C(0x0d15100c)
#define ZFMC_DIAG_WORD_ADDR UINT64_C(0x40396a98)
#define ZFMC_DIAG_PAGE_VA UINT64_C(0x40396000)

static const uint8_t k_target_sha256[32] = {
    0x68, 0x91, 0xed, 0xd2, 0x2d, 0x9a, 0x40, 0x04,
    0x2e, 0x47, 0x18, 0x48, 0x0d, 0x29, 0x08, 0x26,
    0x82, 0xbb, 0xd1, 0x2a, 0xea, 0x17, 0x2c, 0x51,
    0xf4, 0xf1, 0x64, 0xb9, 0x7f, 0x74, 0xfe, 0x08
};

#define ZFMC_MMU_CONTEXT_ADDR UINT64_C(0xa04d53580)
#define ZFMC_MMU_WALK_FN UINT64_C(0x40172608)
#define ZFMC_MMU_INVALIDATE_ALL_FN UINT64_C(0x4016f1d0)
#define ZFMC_PA_MASK UINT64_C(0x0000FFFFFFFFF000)
#define ZFMC_ROOT_MAX 4u

#define ZFMC_ROUTE_RETRY_MS 50u
#define ZFMC_ROUTE_MAX_ATTEMPTS 600u
#define ZFMC_ROUTE_COUNT 2u

#define ZFMC_PROP_GET_FN UINT64_C(0x410a1d54)
#define ZFMC_PROP_SET_FN UINT64_C(0x410a205c)
#define ZFMC_SHIELD_ID_POWEROFF 0x06001e52u
#define ZFMC_SHIELD_ID_LENS 0x06001e53u

typedef struct { uint64_t page; uint64_t site; uint64_t veneer; } zfmc_route;
static const zfmc_route k_routes[ZFMC_ROUTE_COUNT] = {
    { UINT64_C(0x40338000), UINT64_C(0x40338ee8), UINT64_C(0x401a0240) },
    { UINT64_C(0x403e4000), UINT64_C(0x403e42b4), UINT64_C(0x401a0288) }
};

#define ZFMC_PAGE_BYTES 4096u
#define ZFMC_POOL_PAGES 64u

#define FN(a, t) ((t)(uintptr_t)(a))

typedef void *(*alloc_fn)(uint32_t bytes, uint32_t mode);
typedef void (*free_fn)(void *ptr);
typedef int32_t (*task_create_fn)(const void *task);
typedef int32_t (*task_resume_fn)(int32_t id);
typedef int32_t (*task_delay_fn)(uint32_t ms);
typedef uint64_t (*mmu_walk_fn)(void *view, uint64_t va, uint64_t **leaf, uint64_t reserved,
                                uint32_t *index, uint64_t *span, int32_t level);

typedef struct {
    uint32_t attributes, reserved;
    uintptr_t context, entry;
    uint32_t priority, reserved2;
    uint64_t stack_bytes;
    uintptr_t stack;
    uint32_t processor, affinity;
} zfmc_task_create_record;
_Static_assert(sizeof(zfmc_task_create_record) == 56u, "EXPEED 7 task record size");

static const FxNativeBootstrap *g_api;
static task_create_fn g_task_create;
static task_resume_fn g_task_resume;
static task_delay_fn g_task_delay;

static _Alignas(16) uint8_t g_task_stack[32768];
static zfmc_task_create_record g_task_record;
static int32_t g_task_id;
typedef uint32_t (*prop_get_fn)(uint32_t key);
typedef void (*prop_set_fn)(uint32_t key, uint32_t value);
static prop_get_fn g_prop_get;
static prop_set_fn g_prop_set;
static uint32_t shield_get(uint32_t key) { return g_prop_get ? (g_prop_get(key) & 1u) : 0u; }
static void shield_set(uint32_t key, uint32_t value) { if (g_prop_set) g_prop_set(key, value & 1u); }

static _Alignas(4096) uint8_t g_pool[ZFMC_POOL_PAGES * ZFMC_PAGE_BYTES];
static uint32_t g_pool_used;

static volatile uint32_t g_stopping;
static volatile uint32_t g_ui_dirty = 1u;
static volatile uint32_t g_stage;
static volatile uint32_t g_error;
static volatile uint32_t g_error_detail;
static volatile uint32_t g_applied;
static volatile uint32_t g_failed;
static volatile uint32_t g_shadow_pages;
static volatile uint32_t g_route_state;
static volatile uint32_t g_early_applied;
static volatile uint32_t g_early_phase;
static volatile uint32_t g_deferred_done;
static volatile uint32_t g_entry_skip;
static volatile uint32_t g_entry_port3;
static volatile uint32_t g_entry_word;
static volatile uint64_t g_entry_pa;

enum {
    ZFMC_STAGE_BOOT = 0,
    ZFMC_STAGE_ROUTE = 1,
    ZFMC_STAGE_APPLY = 2,
    ZFMC_STAGE_DONE = 3
};

enum {
    ZFMC_ERR_NONE = 0,
    ZFMC_ERR_TABLE = 1,
    ZFMC_ERR_ROUTE_TIMEOUT = 2,
    ZFMC_ERR_PA = 3,
    ZFMC_ERR_WALK = 4,
    ZFMC_ERR_SPAN = 5,
    ZFMC_ERR_PUBLISH = 6,
    ZFMC_ERR_POOL = 7,
    ZFMC_ERR_ALIAS = 8,
    ZFMC_ERR_PRECHECK = 9,
    ZFMC_ERR_WRITE = 10,
    ZFMC_ERR_ROUTE_CHANGED = 11
};

enum {
    CTL_ROOT = 1u,
    CTL_VERSION = 2u,
    CTL_PATCHES = 3u,
    CTL_PAGES = 4u,
    CTL_ERROR = 5u,
    CTL_STAGE = 6u,
    CTL_SHIELD_OFF = 7u,
    CTL_SHIELD_LENS = 8u,
    CTL_ENTRY_SKIP = 9u,
    CTL_ENTRY_PORT3 = 10u,
    CTL_ENTRY_WORD = 11u,
    CTL_ENTRY_PAGE = 12u,
    CTL_LAST = CTL_ENTRY_PAGE
};

/* ------------------------------------------------------------------ */
/* Small helpers                                                        */
/* ------------------------------------------------------------------ */
static void zero_bytes(void *dst, uint32_t n) {
    uint8_t *p = (uint8_t *)dst;
    for (uint32_t i = 0u; i < n; ++i) p[i] = 0u;
}
static void copy_bytes(void *dst, const void *src, uint32_t n) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    for (uint32_t i = 0u; i < n; ++i) d[i] = s[i];
}
static int bytes_equal(const void *a, const void *b, uint32_t n) {
    const uint8_t *x = (const uint8_t *)a;
    const uint8_t *y = (const uint8_t *)b;
    uint8_t diff = 0u;
    for (uint32_t i = 0u; i < n; ++i) diff |= (uint8_t)(x[i] ^ y[i]);
    return diff == 0u;
}
static void text_set(char *dst, uint32_t cap, const char *src) {
    uint32_t i = 0u;
    if (!dst || cap == 0u) return;
    if (src) {
        while (i + 1u < cap && src[i] != '\0') { dst[i] = src[i]; ++i; }
    }
    dst[i] = '\0';
}
static uint32_t text_len(const char *s) {
    uint32_t n = 0u;
    if (!s) return 0u;
    while (s[n] != '\0') ++n;
    return n;
}
static void text_append(char *dst, uint32_t cap, const char *src) {
    if (!dst || cap == 0u || !src) return;
    uint32_t n = text_len(dst);
    if (n >= cap) return;
    text_set(dst + n, cap - n, src);
}
static void text_u32(char *dst, uint32_t cap, uint32_t value) {
    char tmp[16];
    uint32_t n = 0u;
    if (!dst || cap == 0u) return;
    if (value == 0u) { text_append(dst, cap, "0"); return; }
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
static void text_hex32(char *dst, uint32_t cap, uint32_t value) {
    static const char hex[] = "0123456789abcdef";
    char tmp[9];
    for (uint32_t i = 0u; i < 8u; ++i) {
        uint32_t shift = (7u - i) * 4u;
        tmp[i] = hex[(value >> shift) & 0xFu];
    }
    tmp[8] = '\0';
    text_append(dst, cap, tmp);
}
static void text_hex32_lebytes(char *dst, uint32_t cap, uint32_t value) {
    static const char hex[] = "0123456789abcdef";
    char tmp[9];
    for (uint32_t i = 0u; i < 4u; ++i) {
        uint32_t byte = (value >> (i * 8u)) & 0xFFu;
        tmp[i * 2u] = hex[byte >> 4];
        tmp[i * 2u + 1u] = hex[byte & 0xFu];
    }
    tmp[8] = '\0';
    text_append(dst, cap, tmp);
}
static void text_hex64_min(char *dst, uint32_t cap, uint64_t value) {
    static const char hex[] = "0123456789abcdef";
    char tmp[17];
    char out[17];
    uint32_t n = 0u, m = 0u;
    if (value == 0u) {
        text_append(dst, cap, "0");
        return;
    }
    while (value != 0u && n < (uint32_t)sizeof(tmp)) {
        tmp[n++] = hex[(uint32_t)(value & 0xFu)];
        value >>= 4;
    }
    while (n > 0u && m + 1u < (uint32_t)sizeof(out)) out[m++] = tmp[--n];
    out[m] = '\0';
    text_append(dst, cap, out);
}
static int resolve_fn(const char *name, uintptr_t *out) {
    FxBindingInfo info;
    if (!g_api || !g_api->resolve || !name || !out) return 0;
    zero_bytes(&info, sizeof(info));
    if (g_api->resolve(g_api->context, name, 1u, &info) != FX_OK) return 0;
    if (info.kind != FX_BIND_FUNCTION || info.address == 0u) return 0;
    *out = (uintptr_t)info.address;
    return 1;
}

/* ------------------------------------------------------------------ */
/* MMU helpers (mirrors plugin/zf-vpmods and zf-c64-slots)             */
/* ------------------------------------------------------------------ */
static uint64_t physical_page(uint64_t address) {
    uint64_t value;
    __asm__ volatile("at s1e1r,%1\n isb\n mrs %0,par_el1" : "=r"(value) : "r"(address) : "memory");
    return (value & 1u) ? 0u : (value & ZFMC_PA_MASK);
}
static void capture_entry_snapshot(void) {
    g_entry_skip = *(const volatile uint32_t *)(uintptr_t)ZFMC_DIAG_SKIP_ADDR;
    g_entry_port3 = *(const volatile uint32_t *)(uintptr_t)ZFMC_DIAG_PORT3_ADDR;
    g_entry_word = *(const volatile uint32_t *)(uintptr_t)ZFMC_DIAG_WORD_ADDR;
    g_entry_pa = physical_page(ZFMC_DIAG_PAGE_VA);
}
static int translation_writable(uint64_t address, uint64_t *pa_page_out) {
    uint64_t value;
    __asm__ volatile("at s1e1w,%1\n isb\n mrs %0,par_el1" : "=r"(value) : "r"(address) : "memory");
    if (value & 1u) return 0;
    if (pa_page_out) *pa_page_out = value & ZFMC_PA_MASK;
    return 1;
}
static void dsb_ish(void) {
    __asm__ volatile("dsb ish" ::: "memory");
}
static void barrier(void) {
    __asm__ volatile("dsb ish\n isb" ::: "memory");
}
static void finish_caches(void) {
    __asm__ volatile("dsb ish\n ic ialluis\n dsb ish\n isb" ::: "memory");
}
static void cache_clean_range(uint64_t address, uint32_t bytes) {
    if (!bytes) return;
    uint64_t ctr;
    __asm__ volatile("mrs %0, ctr_el0" : "=r"(ctr));
    uint32_t line = 4u << ((uint32_t)((ctr >> 16u) & 0xFu));
    if (line < 16u || line > 256u) line = 64u;
    uint64_t start = address & ~((uint64_t)line - 1u);
    uint64_t end = address + (uint64_t)bytes;
    for (uint64_t at = start; at < end; at += (uint64_t)line) {
        __asm__ volatile("dc cvac, %0" :: "r"(at) : "memory");
    }
}
static uint64_t pool_alloc(void) {
    if (g_pool_used >= ZFMC_POOL_PAGES) return 0u;
    uint64_t va = (uint64_t)(uintptr_t)&g_pool[(size_t)g_pool_used * (size_t)ZFMC_PAGE_BYTES];
    g_pool_used++;
    return va;
}
static int publish(uint64_t *leaf, uint64_t old, uint64_t next) {
    uint64_t saved;
    __asm__ volatile("mrs %0,daif\n msr daifset,#15" : "=r"(saved) :: "memory");
    int ok = __atomic_compare_exchange_n(leaf, &old, 0u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
    if (ok) {
        cache_clean_range((uint64_t)(uintptr_t)leaf, 8u);
        dsb_ish();
        FN(ZFMC_MMU_INVALIDATE_ALL_FN, void (*)(void))();
        __atomic_store_n(leaf, next, __ATOMIC_RELEASE);
        cache_clean_range((uint64_t)(uintptr_t)leaf, 8u);
        dsb_ish();
        FN(ZFMC_MMU_INVALIDATE_ALL_FN, void (*)(void))();
    }
    __asm__ volatile("msr daif,%0" :: "r"(saved) : "memory");
    return ok ? 0 : ZFMC_ERR_PUBLISH;
}
static uint32_t collect_roots(const FxNativeMmuContext *source, uintptr_t roots[ZFMC_ROOT_MAX]) {
    uint32_t count = 1u;
    roots[0] = source->root;
    if (source->private_roots) {
        for (uint32_t i = 0u; i < 3u; ++i) {
            int seen = 0;
            for (uint32_t j = 0u; j < count; ++j) if (roots[j] == source->roots[i]) seen = 1;
            if (!seen) roots[count++] = source->roots[i];
        }
    }
    return count;
}
static int page_replace(uint64_t page_va, uint64_t owned_va) {
    uint64_t physical = physical_page(owned_va);
    if (!physical) return ZFMC_ERR_PA;
    FxNativeMmuContext source = *(const FxNativeMmuContext *)(uintptr_t)ZFMC_MMU_CONTEXT_ADDR;
    uintptr_t roots[ZFMC_ROOT_MAX] = {0, 0, 0, 0};
    uint32_t count = collect_roots(&source, roots);
    for (uint32_t r = 0u; r < count; ++r) {
        FxNativeMmuContext view = source;
        view.root = roots[r];
        view.private_roots = 0;
        int done = 0;
        for (uint32_t depth = 0u; depth < 3u; ++depth) {
            uint64_t *leaf = 0;
            uint64_t span = 0;
            uint32_t index = 0u;
            if (!(FN(ZFMC_MMU_WALK_FN, mmu_walk_fn)(&view, page_va, &leaf, 0u, &index, &span, -1) & 1u) ||
                !leaf) {
                return ZFMC_ERR_WALK;
            }
            uint64_t old = __atomic_load_n(leaf, __ATOMIC_ACQUIRE);
            if (span == 4096u) {
                uint64_t previous = old & ZFMC_PA_MASK;
                if (previous == physical) { done = 1; break; }
                int error = publish(leaf, old, (old & ~ZFMC_PA_MASK) | physical);
                if (error) return error;
                done = 1;
                break;
            }
            if (span != UINT64_C(0x40000000) && span != UINT64_C(0x200000)) return ZFMC_ERR_SPAN;
            uint64_t table = pool_alloc();
            if (!table) return ZFMC_ERR_POOL;
            uint64_t table_pa = physical_page(table);
            if (!table_pa ||
                (uint64_t)(uintptr_t)source.pool + (table_pa - (uint64_t)source.physical_pool) != table) {
                return ZFMC_ERR_ALIAS;
            }
            uint64_t stride = span / 512u;
            uint64_t base = old & ZFMC_PA_MASK & ~(span - 1u);
            uint64_t flags = old & ~ZFMC_PA_MASK & ~(UINT64_C(1) << 52);
            flags = (flags & ~UINT64_C(2)) | (stride == 4096u ? UINT64_C(2) : UINT64_C(0));
            for (uint32_t i = 0u; i < 512u; ++i) {
                *(volatile uint64_t *)(uintptr_t)(table + 8u * i) = (base + stride * i) | flags;
            }
            cache_clean_range(table, ZFMC_PAGE_BYTES);
            barrier();
            int error = publish(leaf, old, table_pa | 3u);
            if (error) return error;
        }
        if (!done) return ZFMC_ERR_WALK;
    }
    return ZFMC_ERR_NONE;
}

/* ------------------------------------------------------------------ */
/* Record helpers                                                       */
/* ------------------------------------------------------------------ */
static void record_error(uint32_t error, uint32_t detail) {
    if (g_error == 0u) {
        g_error = error;
        g_error_detail = detail;
    }
    g_ui_dirty = 1u;
}
static int validate_table(void) {
    uint64_t prev_end = 0u;
    for (uint32_t i = 0u; i < ZFMC_RECORD_COUNT; ++i) {
        const zfmc_record *r = &zfmc_records[i];
        if (r->len == 0u || r->orig_off + r->len > ZFMC_ORIG_BYTES ||
            r->patch_off + r->len > ZFMC_PATCH_BYTES) return 0;
        if (i > 0u && r->va < prev_end) return 0;
        prev_end = r->va + (uint64_t)r->len;
        uint32_t allowed = ZFMC_FLAG_ROUTE_PAGE | ZFMC_FLAG_CAVE | ZFMC_FLAG_LIVE;
        if (r->flags & ~allowed) return 0;
    }
    return 1;
}
static int branch_is(uint32_t word, uint64_t site, uint64_t target) {
    if ((word & 0xFC000000u) != 0x14000000u) return 0;
    int32_t imm = (int32_t)(word & 0x03FFFFFFu);
    if (imm & 0x02000000) imm |= (int32_t)0xFC000000u;
    uint64_t dst = site + (uint64_t)((int64_t)imm * 4);
    return dst == target;
}
static uint64_t direct_write_pointer(uint64_t at) {
    uint64_t pa_page = physical_page(at);
    if (!pa_page) return 0u;
    uint64_t tpa = 0u;
    if (translation_writable(at, &tpa) && tpa == pa_page) return at;
    uint64_t identity = (pa_page & ZFMC_PA_MASK) | (at & UINT64_C(0xfff));
    if (translation_writable(identity, &tpa) && tpa == pa_page) return identity;
    return 0u;
}
static int precheck_direct(const zfmc_record *r) {
    if (r->flags & ZFMC_FLAG_CAVE) return 1;
    const volatile uint8_t *src = (const volatile uint8_t *)(uintptr_t)r->va;
    for (uint32_t i = 0u; i < r->len; ++i) {
        if (src[i] != zfmc_orig[r->orig_off + i]) return 0;
    }
    return 1;
}
static int apply_direct(uint32_t idx, const zfmc_record *r) {
    if (!precheck_direct(r)) return ZFMC_ERR_PRECHECK;
    uint32_t done = 0u;
    while (done < r->len) {
        uint64_t at = r->va + done;
        uint32_t off = (uint32_t)(at & UINT64_C(0xfff));
        uint32_t step = ZFMC_PAGE_BYTES - off;
        if (step > r->len - done) step = r->len - done;
        uint64_t wr = direct_write_pointer(at);
        if (!wr) return ZFMC_ERR_WRITE;
        volatile uint8_t *dst = (volatile uint8_t *)(uintptr_t)wr;
        for (uint32_t i = 0u; i < step; ++i) dst[i] = zfmc_patch[r->patch_off + done + i];
        cache_clean_range(wr, step);
        cache_clean_range(at, step);
        __asm__ volatile("dsb sy" ::: "memory");
        done += step;
    }
    (void)idx;
    return ZFMC_ERR_NONE;
}
static int apply_xip_page(uint64_t page_va, uint32_t first, uint32_t end) {
    const volatile uint8_t *live = (const volatile uint8_t *)(uintptr_t)page_va;
    for (uint32_t i = first; i < end; ++i) {
        const zfmc_record *r = &zfmc_records[i];
        uint32_t off = (uint32_t)(r->va - page_va);
        if (off + r->len > ZFMC_PAGE_BYTES) return ZFMC_ERR_TABLE;
        if (r->flags & ZFMC_FLAG_CAVE) continue;
        for (uint32_t k = 0u; k < r->len; ++k) {
            if (live[off + k] != zfmc_orig[r->orig_off + k]) return ZFMC_ERR_PRECHECK;
        }
    }
    uint64_t owned = pool_alloc();
    if (!owned) return ZFMC_ERR_POOL;
    volatile uint8_t *dst = (volatile uint8_t *)(uintptr_t)owned;
    for (uint32_t i = 0u; i < ZFMC_PAGE_BYTES; ++i) dst[i] = live[i];
    for (uint32_t i = first; i < end; ++i) {
        const zfmc_record *r = &zfmc_records[i];
        uint32_t off = (uint32_t)(r->va - page_va);
        for (uint32_t k = 0u; k < r->len; ++k) dst[off + k] = zfmc_patch[r->patch_off + k];
    }
    cache_clean_range(owned, ZFMC_PAGE_BYTES);
    dsb_ish();
    int err = page_replace(page_va, owned);
    if (err) return err;
    finish_caches();
    g_shadow_pages++;
    return ZFMC_ERR_NONE;
}
static int routes_ready(void) {
    for (uint32_t k = 0u; k < ZFMC_ROUTE_COUNT; ++k) {
        uint32_t word = *(const volatile uint32_t *)(uintptr_t)k_routes[k].site;
        if (!branch_is(word, k_routes[k].site, k_routes[k].veneer)) return 0;
    }
    return 1;
}
static int wait_route(void) {
    for (uint32_t attempt = 0u; attempt < ZFMC_ROUTE_MAX_ATTEMPTS; ++attempt) {
        if (routes_ready()) return 1;
        (void)g_task_delay(ZFMC_ROUTE_RETRY_MS);
    }
    return 0;
}
static int apply_route_pages(void) {
    for (uint32_t rk = 0u; rk < ZFMC_ROUTE_COUNT; ++rk) {
        const zfmc_route *rt = &k_routes[rk];
        uint32_t word = *(const volatile uint32_t *)(uintptr_t)rt->site;
        if (!branch_is(word, rt->site, rt->veneer)) return ZFMC_ERR_ROUTE_CHANGED;
        uint32_t first = 0u, end = 0u; int have = 0;
        for (uint32_t i = 0u; i < ZFMC_RECORD_COUNT; ++i) {
            if ((zfmc_records[i].flags & ZFMC_FLAG_ROUTE_PAGE) &&
                (zfmc_records[i].va & ~UINT64_C(0xfff)) == rt->page) {
                if (!have) { first = i; have = 1; }
                end = i + 1u;
            }
        }
        if (!have) continue;
        const volatile uint8_t *live = (const volatile uint8_t *)(uintptr_t)rt->page;
        for (uint32_t i = first; i < end; ++i) {
            const zfmc_record *r = &zfmc_records[i];
            uint32_t off = (uint32_t)(r->va - rt->page);
            if (off + r->len > ZFMC_PAGE_BYTES) return ZFMC_ERR_TABLE;
            if (r->va == rt->site) continue;
            if (!(r->flags & ZFMC_FLAG_CAVE)) {
                for (uint32_t k = 0u; k < r->len; ++k) {
                    if (live[off + k] != zfmc_orig[r->orig_off + k]) return ZFMC_ERR_PRECHECK;
                }
            }
        }
        uint64_t owned = pool_alloc();
        if (!owned) return ZFMC_ERR_POOL;
        volatile uint8_t *dst = (volatile uint8_t *)(uintptr_t)owned;
        for (uint32_t i = 0u; i < ZFMC_PAGE_BYTES; ++i) dst[i] = live[i];
        for (uint32_t i = first; i < end; ++i) {
            const zfmc_record *r = &zfmc_records[i];
            uint32_t off = (uint32_t)(r->va - rt->page);
            for (uint32_t k = 0u; k < r->len; ++k) dst[off + k] = zfmc_patch[r->patch_off + k];
        }
        cache_clean_range(owned, ZFMC_PAGE_BYTES);
        dsb_ish();
        int err = page_replace(rt->page, owned);
        if (err) return err;
        finish_caches();
        g_shadow_pages++;
        g_applied += (end - first);
    }
    return ZFMC_ERR_NONE;
}

static void run_apply(void) {
    g_stage = ZFMC_STAGE_ROUTE;
    g_ui_dirty = 1u;
    if (!wait_route()) {
        record_error(ZFMC_ERR_ROUTE_TIMEOUT, 0u);
        return;
    }
    g_route_state = 1u;
    g_stage = ZFMC_STAGE_APPLY;
    g_ui_dirty = 1u;
    uint32_t i = 0u;
    while (i < ZFMC_RECORD_COUNT) {
        const zfmc_record *r = &zfmc_records[i];
        if (r->flags & ZFMC_FLAG_ROUTE_PAGE) { ++i; continue; }
        if (g_early_phase && r->va == UINT64_C(0xa028cd3c0)) { ++i; continue; }
        uint64_t page_va = r->va & ~UINT64_C(0xfff);
        uint64_t pa = physical_page(page_va);
        if (!pa) { g_failed++; record_error(ZFMC_ERR_PA, i); return; }
        if (pa == page_va && !(r->flags & ZFMC_FLAG_LIVE)) {
            uint32_t j = i;
            while (j < ZFMC_RECORD_COUNT &&
                   !(zfmc_records[j].flags & ZFMC_FLAG_ROUTE_PAGE) &&
                   (zfmc_records[j].va & ~UINT64_C(0xfff)) == page_va) ++j;
            int err = apply_xip_page(page_va, i, j);
            if (err) { g_failed += (j - i); record_error((uint32_t)err, i); return; }
            g_applied += (j - i);
            i = j;
        } else {
            int err = apply_direct(i, r);
            if (err) { g_failed++; record_error((uint32_t)err, i); return; }
            g_applied++;
            ++i;
        }
    }
    int err = apply_route_pages();
    if (err) { record_error((uint32_t)err, 0u); return; }
    finish_caches();
    g_stage = ZFMC_STAGE_DONE;
    g_ui_dirty = 1u;
}

/* ------------------------------------------------------------------ */
/* Native UI page                                                       */
/* ------------------------------------------------------------------ */
static FxResult ui_put(uint32_t id, uint32_t parent, uint32_t kind, uint32_t flags,
                       uint32_t value, const char *label, const char *text) {
    FxUiControl c;
    zero_bytes(&c, (uint32_t)sizeof(c));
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
static const char *stage_name(uint32_t stage) {
    switch (stage) {
    case ZFMC_STAGE_BOOT: return "boot";
    case ZFMC_STAGE_ROUTE: return "wait-route";
    case ZFMC_STAGE_APPLY: return "applying";
    case ZFMC_STAGE_DONE: return "done";
    default: return "?";
    }
}
static void handle_ui_event(const FxUiEvent *e) {
    if (!e) return;
    if (e->event != FX_INPUT_CHANGE || e->value > 1u) return;
    if (e->control == CTL_SHIELD_OFF) {
        shield_set(ZFMC_SHIELD_ID_POWEROFF, e->value);
        g_ui_dirty = 1u;
    } else if (e->control == CTL_SHIELD_LENS) {
        shield_set(ZFMC_SHIELD_ID_LENS, e->value);
        g_ui_dirty = 1u;
    }
}
static void put_all_controls(void) {
    static const char *const labels[CTL_LAST] = {
        "", "Version", "Patches", "Pages", "Error", "Stage",
        "Power-off shutter", "Lens-change shutter",
        "E skip", "E port3", "E word", "E page"
    };
    char text[FX_UI_TEXT];
    if (!g_api || !g_api->request) return;
    text_set(text, (uint32_t)sizeof(text), "zf-more-ctrl v" ZFMC_VERSION_STRING);
    if (ui_put(CTL_ROOT, 0u, FX_UI_PAGE, FX_UI_ROOT | FX_UI_VISIBLE | FX_UI_ENABLED, 0u,
               "ZF More Ctrl diag1", text) != FX_OK) {
        g_ui_dirty = 1u;
        return;
    }
    for (uint32_t id = CTL_VERSION; id <= CTL_LAST; ++id) {
        uint32_t kind = FX_UI_ACTION;
        uint32_t value = 0u;
        switch (id) {
        case CTL_VERSION:
            text_set(text, (uint32_t)sizeof(text), "zf-more-ctrl " ZFMC_VERSION_STRING);
            break;
        case CTL_PATCHES:
            text_set(text, (uint32_t)sizeof(text), "ok ");
            text_u32(text, (uint32_t)sizeof(text), g_applied);
            text_append(text, (uint32_t)sizeof(text), "/");
            text_u32(text, (uint32_t)sizeof(text), ZFMC_RECORD_COUNT);
            text_append(text, (uint32_t)sizeof(text), " fail ");
            text_u32(text, (uint32_t)sizeof(text), g_failed);
            break;
        case CTL_PAGES:
            text_set(text, (uint32_t)sizeof(text), "shadow ");
            text_u32(text, (uint32_t)sizeof(text), g_shadow_pages);
            text_append(text, (uint32_t)sizeof(text), " pool ");
            text_u32(text, (uint32_t)sizeof(text), g_pool_used);
            break;
        case CTL_ERROR:
            if (g_error == 0u) text_set(text, (uint32_t)sizeof(text), "none");
            else {
                text_set(text, (uint32_t)sizeof(text), "code ");
                text_u32(text, (uint32_t)sizeof(text), g_error);
                text_append(text, (uint32_t)sizeof(text), " detail ");
                text_u32(text, (uint32_t)sizeof(text), g_error_detail);
            }
            break;
        case CTL_STAGE:
            text_set(text, (uint32_t)sizeof(text), stage_name(g_stage));
            break;
        case CTL_SHIELD_OFF:
            kind = FX_UI_SWITCH;
            value = shield_get(ZFMC_SHIELD_ID_POWEROFF);
            text_set(text, (uint32_t)sizeof(text), "");
            break;
        case CTL_SHIELD_LENS:
            kind = FX_UI_SWITCH;
            value = shield_get(ZFMC_SHIELD_ID_LENS);
            text_set(text, (uint32_t)sizeof(text), "");
            break;
        case CTL_ENTRY_SKIP:
            text_set(text, (uint32_t)sizeof(text), "flag ");
            text_u32(text, (uint32_t)sizeof(text), g_entry_skip);
            break;
        case CTL_ENTRY_PORT3:
            text_set(text, (uint32_t)sizeof(text), "");
            text_hex32(text, (uint32_t)sizeof(text), g_entry_port3);
            text_append(text, (uint32_t)sizeof(text), (g_entry_port3 & 0x40u) ? " b6=1" : " b6=0");
            break;
        case CTL_ENTRY_WORD:
            text_set(text, (uint32_t)sizeof(text), "");
            text_hex32_lebytes(text, (uint32_t)sizeof(text), g_entry_word);
            break;
        case CTL_ENTRY_PAGE:
            text_set(text, (uint32_t)sizeof(text), "pa ");
            text_hex64_min(text, (uint32_t)sizeof(text), g_entry_pa);
            text_append(text, (uint32_t)sizeof(text), (g_entry_pa == ZFMC_DIAG_PAGE_VA) ? " eq1" : " eq0");
            break;
        default:
            text_set(text, (uint32_t)sizeof(text), "");
            break;
        }
        if (ui_put(id, CTL_ROOT, kind, FX_UI_VISIBLE | FX_UI_ENABLED, value,
                   labels[id - 1u], text) != FX_OK) {
            g_ui_dirty = 1u;
            return;
        }
    }
    g_ui_dirty = 0u;
}
static void poll_ui_events(void) {
    if (!g_api || !g_api->request) return;
    for (uint32_t n = 0u; n < 16u; ++n) {
        const uint64_t args[4] = {FX_UI_POLL, 0u, 0u, 0u};
        FxServiceReply reply;
        zero_bytes(&reply, (uint32_t)sizeof(reply));
        FxResult r = fx_native_request(g_api, FX_S_UI, args, NULL, 0u, &reply);
        if (r != FX_OK) break;
        if (reply.bytes < (uint32_t)sizeof(FxUiEvent)) break;
        FxUiEvent e;
        zero_bytes(&e, (uint32_t)sizeof(e));
        copy_bytes(&e, reply.data, (uint32_t)sizeof(e));
        handle_ui_event(&e);
    }
}

/* ------------------------------------------------------------------ */
/* Resident task                                                        */
/* ------------------------------------------------------------------ */
static void zfmc_task_main(void *arg) {
    (void)arg;
    if (g_early_applied) {
        /* Defer stock Setup descriptor redirect until Fenestra has installed its own Setup menu. */
        (void)g_task_delay(1500u);
        if (!g_deferred_done) {
            for (uint32_t i = 0u; i < ZFMC_RECORD_COUNT; ++i) {
                const zfmc_record *r = &zfmc_records[i];
                if (r->va == UINT64_C(0xa028cd3c0)) {
                    int err = apply_direct(i, r);
                    if (err) {
                        g_failed++;
                        record_error((uint32_t)err, i);
                    } else {
                        g_applied++;
                        g_ui_dirty = 1u;
                    }
                    g_deferred_done = 1u;
                    break;
                }
            }
        }
    } else {
        (void)g_task_delay(300u);
        if (!validate_table()) {
            record_error(ZFMC_ERR_TABLE, 0u);
            g_stage = ZFMC_STAGE_DONE;
            g_ui_dirty = 1u;
        } else {
            run_apply();
        }
    }
    for (;;) {
        if (!g_stopping) {
            if (g_ui_dirty) put_all_controls();
            poll_ui_events();
        }
        (void)g_task_delay(250u);
    }
}

static FxResult zfmc_notify(void *context, uint32_t event) {
    (void)context;
    if (event == FX_RESIDENT_SHUTDOWN || event == FX_RESIDENT_PANIC) g_stopping = 1u;
    return FX_OK;
}

int fenestra_native_entry(const FxNativeBootstrap *api, FxNativeExports *exports) {
    uintptr_t addr;
    int32_t tid;
    if (!api || !exports || api->abi != FX_RESIDENT_ABI || api->bytes < sizeof(*api) ||
        exports->bytes < FX_NATIVE_EXPORTS_V1_BYTES ||
        !bytes_equal(api->target, k_target_sha256, sizeof(k_target_sha256))) {
        return FX_CAPABILITY;
    }
    g_api = api;
    if (!resolve_fn("rtos.task.create", &addr)) return FX_CAPABILITY;
    g_task_create = (task_create_fn)addr;
    if (!resolve_fn("rtos.task.resume", &addr)) return FX_CAPABILITY;
    g_task_resume = (task_resume_fn)addr;
    if (!resolve_fn("rtos.task.delay", &addr)) return FX_CAPABILITY;
    g_task_delay = (task_delay_fn)addr;
    g_prop_get = (prop_get_fn)(uintptr_t)ZFMC_PROP_GET_FN;
    g_prop_set = (prop_set_fn)(uintptr_t)ZFMC_PROP_SET_FN;
    capture_entry_snapshot();
    if (validate_table()) {
        g_early_phase = 1u;
        run_apply();
        g_early_phase = 0u;
        g_early_applied = 1u;
    } else {
        record_error(ZFMC_ERR_TABLE, 0u);
        g_stage = ZFMC_STAGE_DONE;
        g_ui_dirty = 1u;
        g_early_applied = 1u;
        g_deferred_done = 1u;
    }

    zero_bytes(&g_task_record, (uint32_t)sizeof(g_task_record));
    g_task_record.context = 0u;
    g_task_record.entry = (uintptr_t)(void (*)(void *))zfmc_task_main;
    g_task_record.priority = 28u;
    g_task_record.stack_bytes = (uint64_t)sizeof(g_task_stack);
    g_task_record.stack = (uintptr_t)g_task_stack;
    g_task_record.processor = 1u;
    g_task_record.affinity = UINT32_MAX;
    tid = g_task_create(&g_task_record);
    if (tid < 1) return FX_IO;
    if (g_task_resume(tid) != 0) return FX_IO;
    g_task_id = tid;

    exports->abi = FX_RESIDENT_ABI;
    exports->bytes = (uint32_t)sizeof(*exports);
    exports->purpose = FX_MODULE_EXTENSION;
    exports->flags = 0u;
    exports->context = NULL;
    exports->notify = zfmc_notify;
    return 0;
}
