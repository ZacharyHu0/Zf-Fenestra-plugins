/* SPDX-License-Identifier: GPL-3.0-only
 * zfvpmods - Fenestra v1.0 native v4 resident module for Nikon Zf C3.01.
 *
 * Installs 14 RAM shadow pages that the zf-mods Video+Photo (mask03) migration
 * cannot deliver through FNOR overlays (code_begin 0x40200000 limit and the
 * page-level protected-range check):
 *   - 11 all-zero stock pages holding 32-runtime / 15-log / 23-log-nr /
 *     11-nraw / 13-prores code (contents from generated shadow_pages.h);
 *   - 3 existing pages (0x403e4000, 0x40338000, 0x40d6f000) that are copied
 *     from the live VA mapping after Fenestra v1.0 Port routes are installed,
 *     then receive the generated word patches and, on the two hook pages, the
 *     chained branch to the zf-mods handlers.
 *
 * MMU publishing mirrors plugin/zf-c64-slots/src/zf_slots_payload.c: owned
 * 4 KiB-aligned static pages, AT S1E1R translation, walker 0x40172608, leaf
 * CAS through 0, invalidate-all 0x4016f1d0, publish, invalidate-all again.
 * Shadow pages stay pinned until reboot; notify always acknowledges FX_OK.
 */
#include "fenestra.h"
#include "fenestra_native_sdk.h"
#include "fenestra_platform.h"
#include "fenestra_mmu_context.h"
#include "shadow_pages.h"
#include "zfvp_policy.h"
#include "zfvp_sha256.h"

#include <stddef.h>
#include <stdint.h>
#include "zfvp_testcfg.h"

/* Stable Zf C3.01 application identity (targets/zf-c301.json). */
static const uint8_t k_target_sha256[32] = {
    0x68, 0x91, 0xed, 0xd2, 0x2d, 0x9a, 0x40, 0x04,
    0x2e, 0x47, 0x18, 0x48, 0x0d, 0x29, 0x08, 0x26,
    0x82, 0xbb, 0xd1, 0x2a, 0xea, 0x17, 0x2c, 0x51,
    0xf4, 0xf1, 0x64, 0xb9, 0x7f, 0x74, 0xfe, 0x08
};

/* Verified Zf C3.01 (6891edd2...fe08) addresses. */
#define ZFVP_MMU_CONTEXT_ADDR UINT64_C(0xa04d53580) /* tables["rtos.mmu.context"] */
#define ZFVP_MMU_WALK_FN UINT64_C(0x40172608)       /* rtos.mmu.context.walk */
#define ZFVP_MMU_INVALIDATE_ALL_FN UINT64_C(0x4016f1d0) /* rtos.mmu.invalidate-all */
/* PAR_EL1 physical address field: 48-bit mask (FX_MMU_PA_MASK). */
#define ZFVP_PA_MASK UINT64_C(0x0000FFFFFFFFF000)

#define FN(a, t) ((t)(uintptr_t)(a))

typedef void *(*alloc_fn)(uint32_t bytes, uint32_t mode);
typedef void (*free_fn)(void *ptr);
typedef int32_t (*task_create_fn)(const void *task);
typedef int32_t (*task_resume_fn)(int32_t id);
typedef int32_t (*task_delay_fn)(uint32_t ms);
typedef int32_t (*card_open_fn)(const char *path, uint32_t flags, uint32_t attributes);
typedef uint32_t (*card_read_fn)(int32_t fd, void *buffer, uint32_t bytes, uint32_t *done);
typedef uint32_t (*card_close_fn)(int32_t fd);
typedef uint64_t (*mmu_walk_fn)(void *view, uint64_t va, uint64_t **leaf, uint64_t reserved,
                                uint32_t *index, uint64_t *span, int32_t level);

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
/* Static module state (all retained for the module lifetime)          */
/* ------------------------------------------------------------------ */
static const FxNativeBootstrap *g_api;
static task_create_fn g_task_create;
static task_resume_fn g_task_resume;
static task_delay_fn g_task_delay;

static _Alignas(16) uint8_t g_task_stack[32768];
static zf_task_create_record g_task_record;
static int32_t g_task_id;

/* Self-apply state: Phase V read-only verification + Phase A apply. */
static card_open_fn g_card_open;
static card_read_fn g_card_read;
static card_close_fn g_card_close;
static _Alignas(16) uint8_t g_read_buf[256];
static volatile uint32_t g_probe_stage;
static volatile uint32_t g_probe_files_ok;
static volatile uint32_t g_probe_target_ok;
static volatile uint32_t g_probe_body_ok;
static volatile uint32_t g_probe_entries;
static volatile uint32_t g_probe_verify_ok;
static volatile uint32_t g_probe_verify_bad;
static volatile uint32_t g_probe_live_entries;
static volatile uint32_t g_probe_ddr_entries;
static volatile uint32_t g_probe_xip_entries;
static volatile uint32_t g_probe_xip_pages;
static volatile uint32_t g_probe_pa_faults;
static volatile uint32_t g_probe_reads;
static volatile uint32_t g_probe_last_fd;
static volatile uint32_t g_probe_last_read_rc;
static volatile uint32_t g_probe_first_bad_file;
static volatile uint32_t g_probe_first_bad_index;
static volatile uint32_t g_probe_first_bad_live;
static volatile uint32_t g_probe_live_bad;
static volatile uint32_t g_probe_solid_bad;
static volatile uint32_t g_probe_yields;
static volatile uint32_t g_probe_cave_skipped;
static volatile uint32_t g_probe_verify_checked;
static volatile uint32_t g_probe_write_bad;
/* Phase V verified file facts (Phase A re-checks each file against these). */
static uint64_t g_verify_file_bytes[3];
static uint32_t g_verify_entries[3];
static uint8_t g_verify_payload_sha[3][32];
static uint32_t g_verify_ok[3];
/* Phase A apply state. */
#define ZFVP_META_MAX_ENTRIES 2818u
#define ZFVP_SHADOW_MAX 64u
static uint64_t g_meta_off[ZFVP_META_MAX_ENTRIES];
static uint16_t g_meta_len[ZFVP_META_MAX_ENTRIES];
static uint8_t g_meta_flags[ZFVP_META_MAX_ENTRIES];
static uint64_t g_shadow_page_va[ZFVP_SHADOW_MAX];
static uint64_t g_shadow_owned_va[ZFVP_SHADOW_MAX];
static uint32_t g_shadow_count;
static volatile uint32_t g_apply_stage;
static volatile uint32_t g_apply_files_ok;
static volatile uint32_t g_apply_entries;
static volatile uint32_t g_apply_ddr_ok;
static volatile uint32_t g_apply_cave_ok;
static volatile uint32_t g_apply_xip_ok;
static volatile uint32_t g_apply_xip_pages;
static volatile uint32_t g_apply_live_ok;
static volatile uint32_t g_apply_page_errors;
static const char *const k_nor_paths[3] = {
    "A:\\FENESTRA\\zfvpmods-shared.nor",
    "A:\\FENESTRA\\zfvpmods-video.nor",
    "A:\\FENESTRA\\zfvpmods-photo.nor"
};

/* 96 pool pages: 68 shadow pages (11 blank + 3 existing + 54 XIP) + 9 L3 split tables = 77 used. */
static _Alignas(4096) uint8_t g_pool[ZFVP_POOL_PAGES * ZFVP_PAGE_BYTES];
static uint32_t g_pool_used;

static volatile uint32_t g_stopping;
static volatile uint32_t g_ui_dirty = 1u;
static volatile uint32_t g_stage = ZFVP_STAGE_BOOT;
static volatile uint32_t g_error;
static volatile uint32_t g_error_detail;
static volatile uint32_t g_blank_installed;
static volatile uint32_t g_existing_installed;
static volatile uint32_t g_existing_total;
static volatile uint32_t g_hook_installed;
static volatile uint32_t g_hook_state[ZFVP_HOOK_PAGE_COUNT];

/* Expected Fenestra v1.0 Port route veneers (0x401a0000 + index*24):
 * menu_page route index 27 -> 0x401a0288; menu_text route index 24 -> 0x401a0240. */
static const zfvp_hook_expect k_hook_expected[ZFVP_HOOK_PAGE_COUNT] = {
    { UINT64_C(0x403e4000), UINT64_C(0x403e42b4), UINT64_C(0x401a0288) },
    { UINT64_C(0x40338000), UINT64_C(0x40338ee8), UINT64_C(0x401a0240) }
};
_Static_assert(sizeof(k_hook_expected) / sizeof(k_hook_expected[0]) == ZFVP_HOOK_PAGE_COUNT,
               "hook expectation table size");

/* Original words at each zfvp_page_patches site in the stock Zf C3.01 EG
 * (sha256 6891edd2...fe08).  Pre-check makes the 3 existing-page shadows
 * fail-closed if the live page already differs at a patched word. */
static const uint32_t k_patch_stock_word[ZFVP_PAGE_PATCH_COUNT] = {
    0xd284cf09u, /* 0x40338a1c */
    0xd284cf08u, /* 0x40338aec */
    0xb940010bu, /* 0x40338f6c (28-localization text-count clamp; stock ldr w11,[x8]) */
    0x321e03e0u, /* 0x40d6f01c */
    0x2a1f03e0u  /* 0x40d6f1ec */
};
_Static_assert(sizeof(k_patch_stock_word) / sizeof(k_patch_stock_word[0]) == ZFVP_PAGE_PATCH_COUNT,
               "page patch stock-word table size");

/* UI control ids. */
enum {
    CTL_ROOT = 1u,
    CTL_VERSION = 2u,
    CTL_PAGES = 3u,
    CTL_HOOKS = 4u,
    CTL_ERROR = 5u,
    CTL_STAGE = 6u,
    CTL_LAST = CTL_STAGE
};

/* ------------------------------------------------------------------ */
/* Small local helpers                                                 */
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
static int bytes_equal(const void *a, const void *b, size_t n) {
    const uint8_t *x = (const uint8_t *)a;
    const uint8_t *y = (const uint8_t *)b;
    uint8_t diff = 0u;
    for (size_t i = 0u; i < n; ++i) diff |= (uint8_t)(x[i] ^ y[i]);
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

/* ------------------------------------------------------------------ */
/* Fenestra bindings (entry task creation only)                        */
/* ------------------------------------------------------------------ */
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
/* MMU shadow install (mirrors zf-c64-slots shadow_range/publish)      */
/* ------------------------------------------------------------------ */
static uint64_t physical_page(uint64_t address) {
    uint64_t value;
    __asm__ volatile("at s1e1r,%1\n isb\n mrs %0,par_el1" : "=r"(value) : "r"(address) : "memory");
    return (value & 1u) ? 0u : (value & ZFVP_PA_MASK);
}
static void dsb_ish(void) {
    __asm__ volatile("dsb ish" ::: "memory");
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
static int translation_writable(uint64_t address, uint64_t *pa_page_out) {
    uint64_t value;
    __asm__ volatile("at s1e1w,%1\n isb\n mrs %0,par_el1" : "=r"(value) : "r"(address) : "memory");
    if (value & 1u) return 0;
    if (pa_page_out) *pa_page_out = value & ZFVP_PA_MASK;
    return 1;
}
static void barrier(void) {
    __asm__ volatile("dsb ish\n isb" ::: "memory");
}
static void finish_caches(void) {
    __asm__ volatile("dsb ish\n ic ialluis\n dsb ish\n isb" ::: "memory");
}
static uint64_t pool_alloc(void) {
    if (g_pool_used >= ZFVP_POOL_PAGES) return 0u;
    uint64_t va = (uint64_t)(uintptr_t)&g_pool[(size_t)g_pool_used * (size_t)ZFVP_PAGE_BYTES];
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
        FN(ZFVP_MMU_INVALIDATE_ALL_FN, void (*)(void))();
        __atomic_store_n(leaf, next, __ATOMIC_RELEASE);
        cache_clean_range((uint64_t)(uintptr_t)leaf, 8u);
        dsb_ish();
        FN(ZFVP_MMU_INVALIDATE_ALL_FN, void (*)(void))();
    }
    __asm__ volatile("msr daif,%0" :: "r"(saved) : "memory");
    return ok ? 0 : ZFVP_ERR_PUBLISH;
}
static uint32_t collect_roots(const FxNativeMmuContext *source, uintptr_t roots[ZFVP_ROOT_MAX]) {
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
/* Replace page_va with owned_va in every root; split block leaves as needed. */
static int page_replace(uint64_t page_va, uint64_t owned_va) {
    uint64_t physical = physical_page(owned_va);
    if (!physical) return ZFVP_ERR_PA;
    FxNativeMmuContext source = *(const FxNativeMmuContext *)(uintptr_t)ZFVP_MMU_CONTEXT_ADDR;
    uintptr_t roots[ZFVP_ROOT_MAX] = {0, 0, 0, 0};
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
            if (!(FN(ZFVP_MMU_WALK_FN, mmu_walk_fn)(&view, page_va, &leaf, 0u, &index, &span, -1) & 1u) ||
                !leaf) {
                return ZFVP_ERR_WALK;
            }
            uint64_t old = __atomic_load_n(leaf, __ATOMIC_ACQUIRE);
            if (span == 4096u) {
                uint64_t previous = old & ZFVP_PA_MASK;
                if (previous == physical) { done = 1; break; } /* shared lower-level table */
                int error = publish(leaf, old, (old & ~ZFVP_PA_MASK) | physical);
                if (error) return error;
                done = 1;
                break;
            }
            if (span != UINT64_C(0x40000000) && span != UINT64_C(0x200000)) return ZFVP_ERR_SPAN;
            uint64_t table = pool_alloc();
            if (!table) return ZFVP_ERR_POOL;
            uint64_t table_pa = physical_page(table);
            if (!table_pa ||
                (uint64_t)(uintptr_t)source.pool + (table_pa - (uint64_t)source.physical_pool) != table) {
                return ZFVP_ERR_ALIAS;
            }
            uint64_t stride = span / 512u;
            uint64_t base = old & ZFVP_PA_MASK & ~(span - 1u);
            uint64_t flags = old & ~ZFVP_PA_MASK & ~(UINT64_C(1) << 52);
            flags = (flags & ~UINT64_C(2)) | (stride == 4096u ? UINT64_C(2) : UINT64_C(0));
            for (uint32_t i = 0u; i < 512u; ++i) {
                *(volatile uint64_t *)(uintptr_t)(table + 8u * i) = (base + stride * i) | flags;
            }
            cache_clean_range(table, ZFVP_PAGE_BYTES);
            barrier();
            int error = publish(leaf, old, table_pa | 3u);
            if (error) return error;
        }
        if (!done) return ZFVP_ERR_WALK;
    }
    return ZFVP_ERR_NONE;
}

/* ------------------------------------------------------------------ */
/* Generated table validation                                          */
/* ------------------------------------------------------------------ */
static void add_page(uint64_t *pages, uint32_t *count, uint64_t page_va) {
    for (uint32_t i = 0u; i < *count; ++i) if (pages[i] == page_va) return;
    if (*count < (uint32_t)(ZFVP_HOOK_PAGE_COUNT + ZFVP_PAGE_PATCH_COUNT)) {
        pages[(*count)++] = page_va;
    }
}
static uint32_t collect_existing_pages(uint64_t pages[ZFVP_HOOK_PAGE_COUNT + ZFVP_PAGE_PATCH_COUNT]) {
    uint32_t count = 0u;
    for (uint32_t k = 0u; k < ZFVP_HOOK_PAGE_COUNT; ++k) add_page(pages, &count, zfvp_hook_pages[k].page_va);
    for (uint32_t i = 0u; i < ZFVP_PAGE_PATCH_COUNT; ++i) add_page(pages, &count, zfvp_page_patches[i].page_va);
    return count;
}
static int validate_generated_tables(void) {
    for (uint32_t k = 0u; k < ZFVP_HOOK_PAGE_COUNT; ++k) {
        const zfvp_hook_page *h = &zfvp_hook_pages[k];
        const zfvp_hook_expect *e = &k_hook_expected[k];
        uint32_t off = (uint32_t)(h->site_va & UINT64_C(0xfff));
        if (h->page_va != e->page_va || h->site_va != e->site_va ||
            (h->site_va & ~UINT64_C(0xfff)) != h->page_va || (h->site_va & 3u) != 0u ||
            off > ZFVP_PAGE_BYTES - 4u ||
            zfvp_encode_b(h->site_va, h->target_va) != h->opcode) {
            return ZFVP_ERR_HEADER;
        }
    }
    for (uint32_t i = 0u; i < ZFVP_PAGE_PATCH_COUNT; ++i) {
        const zfvp_page_patch *p = &zfvp_page_patches[i];
        if (p->offset > ZFVP_PAGE_BYTES - 4u || (p->offset & 3u) != 0u) return ZFVP_ERR_HEADER;
        for (uint32_t k = 0u; k < ZFVP_HOOK_PAGE_COUNT; ++k) {
            const zfvp_hook_page *h = &zfvp_hook_pages[k];
            if (p->page_va == h->page_va && p->offset == (uint32_t)(h->site_va & UINT64_C(0xfff))) {
                return ZFVP_ERR_HEADER;
            }
        }
    }
    return ZFVP_ERR_NONE;
}
static int find_hook_for_page(uint64_t page_va) {
    for (uint32_t k = 0u; k < ZFVP_HOOK_PAGE_COUNT; ++k) {
        if (zfvp_hook_pages[k].page_va == page_va) return (int)k;
    }
    return -1;
}

/* ------------------------------------------------------------------ */
/* Phase 1: 11 all-zero stock pages                                    */
/* ------------------------------------------------------------------ */
static int install_blank_pages(uint32_t *detail) {
    for (uint32_t i = 0u; i < ZFVP_SHADOW_PAGE_COUNT; ++i) {
        uint64_t va = zfvp_shadow_pages[i].va;
        const uint8_t *cur = (const uint8_t *)(uintptr_t)va;
        if (!zfvp_page_all_zero(cur, ZFVP_PAGE_BYTES)) {
            *detail = i;
            return ZFVP_ERR_BLANK_NOT_ZERO;
        }
    }
    for (uint32_t i = 0u; i < ZFVP_SHADOW_PAGE_COUNT; ++i) {
        uint64_t va = zfvp_shadow_pages[i].va;
        uint64_t owned = pool_alloc();
        if (!owned) { *detail = i; return ZFVP_ERR_POOL; }
        copy_bytes((void *)(uintptr_t)owned, zfvp_shadow_pages[i].words, ZFVP_PAGE_BYTES);
        cache_clean_range(owned, ZFVP_PAGE_BYTES);
        dsb_ish();
        int error = page_replace(va, owned);
        if (error) { *detail = i; return error; }
        g_blank_installed++;
    }
    finish_caches();
    return ZFVP_ERR_NONE;
}

/* ------------------------------------------------------------------ */
/* Phase 2: 3 existing pages (2 hook pages + 1 patch-only page)        */
/* ------------------------------------------------------------------ */
static int install_existing_page(uint64_t page_va, int hook_idx, uint32_t *detail) {
    if (hook_idx >= 0) {
        const zfvp_hook_page *h = &zfvp_hook_pages[hook_idx];
        const zfvp_hook_expect *e = &k_hook_expected[hook_idx];
        uint32_t attempt = 0u;
        for (;;) {
            uint32_t word = *(const volatile uint32_t *)(uintptr_t)h->site_va;
            int present = zfvp_hook_route_present(word, h->site_va, e->expected_veneer_va);
            int step = zfvp_route_poll_step(attempt, ZFVP_HOOK_MAX_ATTEMPTS, present);
            if (step == ZFVP_ROUTE_READY) break;
            if (step == ZFVP_ROUTE_TIMEOUT) { *detail = (uint32_t)hook_idx; return ZFVP_ERR_HOOK_TIMEOUT; }
            ++attempt;
            (void)g_task_delay(ZFVP_HOOK_RETRY_MS);
        }
    }
    /* Pre-check every patched word on this page against its stock original. */
    for (uint32_t i = 0u; i < ZFVP_PAGE_PATCH_COUNT; ++i) {
        const zfvp_page_patch *p = &zfvp_page_patches[i];
        if (p->page_va != page_va) continue;
        uint32_t cur = *(const volatile uint32_t *)(uintptr_t)(page_va + (uint64_t)p->offset);
        if (cur != k_patch_stock_word[i]) { *detail = i; return ZFVP_ERR_PAGE_PRECHECK; }
    }
    uint64_t owned = pool_alloc();
    if (!owned) return ZFVP_ERR_POOL;
    copy_bytes((void *)(uintptr_t)owned, (const void *)(uintptr_t)page_va, ZFVP_PAGE_BYTES);
    /* Re-validate the owned copy before mutating/publishing (fail-closed). */
    for (uint32_t i = 0u; i < ZFVP_PAGE_PATCH_COUNT; ++i) {
        const zfvp_page_patch *p = &zfvp_page_patches[i];
        if (p->page_va != page_va) continue;
        uint32_t cur = *(const volatile uint32_t *)(uintptr_t)(owned + (uint64_t)p->offset);
        if (cur != k_patch_stock_word[i]) { *detail = i; return ZFVP_ERR_PAGE_PRECHECK; }
    }
    if (hook_idx >= 0) {
        const zfvp_hook_page *h = &zfvp_hook_pages[hook_idx];
        const zfvp_hook_expect *e = &k_hook_expected[hook_idx];
        uint32_t off = (uint32_t)(h->site_va & UINT64_C(0xfff));
        uint32_t copied = *(const volatile uint32_t *)(uintptr_t)(owned + (uint64_t)off);
        if (!zfvp_hook_route_present(copied, h->site_va, e->expected_veneer_va)) {
            *detail = (uint32_t)hook_idx;
            return ZFVP_ERR_HOOK_COPY;
        }
    }
    /* Apply generated page patches, then the chained hook branch. */
    for (uint32_t i = 0u; i < ZFVP_PAGE_PATCH_COUNT; ++i) {
        const zfvp_page_patch *p = &zfvp_page_patches[i];
        if (p->page_va != page_va) continue;
        *(volatile uint32_t *)(uintptr_t)(owned + (uint64_t)p->offset) = p->word;
    }
    if (hook_idx >= 0) {
        const zfvp_hook_page *h = &zfvp_hook_pages[hook_idx];
        uint32_t off = (uint32_t)(h->site_va & UINT64_C(0xfff));
        *(volatile uint32_t *)(uintptr_t)(owned + (uint64_t)off) = h->opcode;
    }
    cache_clean_range(owned, ZFVP_PAGE_BYTES);
    barrier();
    return page_replace(page_va, owned);
}

static void put_all_controls(void);

static void record_error(uint32_t error, uint32_t detail) {
    if (g_error == 0u) {
        g_error = error;
        g_error_detail = detail; /* first error wins; UI shows it */
    }
    g_ui_dirty = 1u;
}

static int page_error_is_fatal(int error) {
    return error == ZFVP_ERR_POOL || error == ZFVP_ERR_PA || error == ZFVP_ERR_WALK ||
           error == ZFVP_ERR_SPAN || error == ZFVP_ERR_PUBLISH || error == ZFVP_ERR_ALIAS;
}

static void install_existing_pages(void) {
    uint64_t pages[ZFVP_HOOK_PAGE_COUNT + ZFVP_PAGE_PATCH_COUNT];
    uint32_t count = collect_existing_pages(pages);
    g_existing_total = count;
    for (uint32_t idx = 0u; idx < count; ++idx) {
        uint64_t page_va = pages[idx];
        int hook_idx = find_hook_for_page(page_va);
        uint32_t detail = idx;
        int error = install_existing_page(page_va, hook_idx, &detail);
        if (error == ZFVP_ERR_NONE) {
            g_existing_installed++;
            if (hook_idx >= 0) {
                g_hook_state[hook_idx] = ZFVP_HOOK_STATE_OK;
                g_hook_installed++;
            }
        } else {
            record_error((uint32_t)error, detail);
            if (hook_idx >= 0) {
                g_hook_state[hook_idx] = (error == ZFVP_ERR_HOOK_TIMEOUT)
                                             ? ZFVP_HOOK_STATE_TIMEOUT
                                             : ZFVP_HOOK_STATE_ERROR;
            }
            if (page_error_is_fatal(error)) break;
        }
        g_ui_dirty = 1u;
        put_all_controls();
    }
}

/* ------------------------------------------------------------------ */
/* Native UI page (diagnostics)                                        */
/* ------------------------------------------------------------------ */
static FxResult ui_put(uint32_t id, uint32_t parent, uint32_t kind, uint32_t flags,
                       const char *label, const char *text) {
    FxUiControl c;
    zero_bytes(&c, (uint32_t)sizeof(c));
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

static const char *stage_name(uint32_t stage) {
    switch (stage) {
    case ZFVP_STAGE_BOOT: return "boot";
    case ZFVP_STAGE_BLANK: return "blank-pages";
    case ZFVP_STAGE_HOOK_WAIT: return "wait-route";
    case ZFVP_STAGE_DONE: return "done";
    case ZFVP_STAGE_NOR_VERIFY: return "nor-verify";
    case ZFVP_STAGE_NOR_APPLY: return "nor-apply";
    case ZFVP_STAGE_T1_LEAF: return "t1-leaf";
    case ZFVP_STAGE_T2_SPLIT: return "t2-split";
    case ZFVP_STAGE_APPLY_CAVE: return "apply-cave";
    case ZFVP_STAGE_APPLY_MAIN: return "apply-main";
    default: return "?";
    }
}
static const char *hook_state_name(uint32_t state) {
    switch (state) {
    case ZFVP_HOOK_STATE_OK: return "ok";
    case ZFVP_HOOK_STATE_TIMEOUT: return "timeout";
    case ZFVP_HOOK_STATE_ERROR: return "error";
    default: return "pending";
    }
}
static void build_pages_text(char *out, uint32_t cap) {
    text_set(out, cap, "blank ");
    text_u32(out, cap, g_blank_installed);
    text_append(out, cap, "/");
    text_u32(out, cap, ZFVP_SHADOW_PAGE_COUNT);
    text_append(out, cap, " | existing ");
    text_u32(out, cap, g_existing_installed);
    text_append(out, cap, "/");
    text_u32(out, cap, g_existing_total);
}
static void build_hooks_text(char *out, uint32_t cap) {
    text_set(out, cap, "menu_page ");
    text_append(out, cap, hook_state_name(g_hook_state[0]));
    if (ZFVP_HOOK_PAGE_COUNT > 1u) {
        text_append(out, cap, "; menu_text ");
        text_append(out, cap, hook_state_name(g_hook_state[1]));
    }
}
static void build_error_text(char *out, uint32_t cap) {
    if (g_error == 0u) {
        text_set(out, cap, "none");
        return;
    }
    text_set(out, cap, "code ");
    text_u32(out, cap, g_error);
    text_append(out, cap, " detail ");
    text_u32(out, cap, g_error_detail);
}

static void put_all_controls(void) {
    static const char *const labels[CTL_LAST] = {
        "", "Version", "Pages", "Hooks", "Error", "Stage"
    };
    char text[FX_UI_TEXT];
    if (!g_api || !g_api->request) return;
    text_set(text, (uint32_t)sizeof(text), "zfvpmods v" ZFVP_UI_VERSION);
    if (ui_put(CTL_ROOT, 0u, FX_UI_PAGE, FX_UI_ROOT | FX_UI_VISIBLE | FX_UI_ENABLED,
               "ZF VP Mods", text) != FX_OK) {
        g_ui_dirty = 1u;
        return;
    }
    for (uint32_t id = CTL_VERSION; id <= CTL_LAST; ++id) {
        switch (id) {
        case CTL_VERSION:
            text_set(text, (uint32_t)sizeof(text), "zfvpmods " ZFVP_UI_VERSION);
            break;
        case CTL_PAGES:
            build_pages_text(text, (uint32_t)sizeof(text));
            break;
        case CTL_HOOKS:
            build_hooks_text(text, (uint32_t)sizeof(text));
            break;
        case CTL_ERROR:
            build_error_text(text, (uint32_t)sizeof(text));
            break;
        case CTL_STAGE:
            text_set(text, (uint32_t)sizeof(text), stage_name(g_stage));
            break;
        default:
            text_set(text, (uint32_t)sizeof(text), "");
            break;
        }
        if (ui_put(id, CTL_ROOT, FX_UI_ACTION, FX_UI_VISIBLE | FX_UI_ENABLED,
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
        if (r != FX_OK) break; /* FX_EMPTY / FX_BUSY ends the drain */
    }
}

/* ------------------------------------------------------------------ */
/* Resident task                                                       */
/* ------------------------------------------------------------------ */
typedef struct {
    int32_t fd;
    uint32_t pos, len, total, reads;
} zfvp_reader;

static int probe_reader_fill(zfvp_reader *r) {
    uint32_t done = 0u;
    if (!g_card_read || r->fd < 0) return 0;
    uint32_t rc = g_card_read(r->fd, g_read_buf, (uint32_t)sizeof(g_read_buf), &done);
    g_probe_last_read_rc = rc;
    r->reads++;
    g_probe_reads = r->reads;
    if (rc != 0u || done == 0u || done > (uint32_t)sizeof(g_read_buf)) return 0;
    r->pos = 0u;
    r->len = done;
    return 1;
}
static uint32_t probe_reader_read(zfvp_reader *r, uint8_t *dst, uint32_t bytes) {
    uint32_t got = 0u;
    while (got < bytes) {
        if (r->pos >= r->len) {
            if (!probe_reader_fill(r)) return got;
        }
        uint32_t take = r->len - r->pos;
        if (take > bytes - got) take = bytes - got;
        for (uint32_t i = 0u; i < take; ++i) dst[got + i] = g_read_buf[r->pos + i];
        r->pos += take;
        got += take;
        r->total += take;
    }
    return got;
}
static void probe_hash_memory(uint64_t va, uint32_t bytes, uint8_t out[32]) {
    zfvp_sha256 s;
    uint8_t chunk[64];
    zfvp_sha256_init(&s);
    uint32_t off = 0u;
    while (off < bytes) {
        uint32_t take = bytes - off;
        if (take > (uint32_t)sizeof(chunk)) take = (uint32_t)sizeof(chunk);
        const volatile uint8_t *src = (const volatile uint8_t *)(uintptr_t)(va + off);
        for (uint32_t i = 0u; i < take; ++i) chunk[i] = src[i];
        zfvp_sha256_update(&s, chunk, take);
        off += take;
    }
    zfvp_sha256_final(&s, out);
}
static uint64_t direct_write_pointer(uint64_t at, uint64_t *pa_page_out) {
    uint32_t offset = (uint32_t)(at & UINT64_C(0xfff));
    uint64_t pa_page = physical_page(at);
    if (!pa_page) return 0u;
    if (pa_page_out) *pa_page_out = pa_page;
    uint64_t tpa = 0u;
    if (translation_writable(at, &tpa) && tpa == pa_page) return at;
    uint64_t identity = pa_page | (uint64_t)offset;
    if (translation_writable(identity, &tpa) && tpa == pa_page) return identity;
    return 0u;
}
static int preflight_direct(uint64_t va, uint32_t bytes) {
    uint32_t done = 0u;
    while (done < bytes) {
        uint64_t at = va + done;
        uint32_t off = (uint32_t)(at & UINT64_C(0xfff));
        uint32_t step = ZFVP_PAGE_BYTES - off;
        if (step > bytes - done) step = bytes - done;
        if (!direct_write_pointer(at, 0)) return 0;
        done += step;
    }
    return 1;
}
static int probe_one_file(uint32_t file_idx, const char *path) {
    uint32_t detail = file_idx + 1u;
    int32_t fd = g_card_open(path, 0u, 0u);
    g_probe_last_fd = (uint32_t)fd;
    if (fd < 0) { record_error((uint32_t)ZFVP_ERR_CARD_OPEN, detail); return 0; }
    zfvp_reader r;
    r.fd = fd; r.pos = 0u; r.len = 0u; r.total = 0u; r.reads = 0u;
    uint8_t raw[ZFVP_FNOR_HEADER_BYTES];
    if (probe_reader_read(&r, raw, ZFVP_FNOR_HEADER_BYTES) != ZFVP_FNOR_HEADER_BYTES) {
        (void)g_card_close(fd);
        record_error((uint32_t)ZFVP_ERR_CARD_READ, detail);
        return 0;
    }
    zfvp_fnor_header h;
    if (!zfvp_fnor_parse_header(raw, &h)) {
        (void)g_card_close(fd);
        record_error((uint32_t)ZFVP_ERR_NOR_HEADER, detail);
        return 0;
    }
    if (!bytes_equal(h.target_sha256, k_target_sha256, sizeof(k_target_sha256))) {
        (void)g_card_close(fd);
        record_error((uint32_t)ZFVP_ERR_NOR_TARGET, detail);
        return 0;
    }
    if (h.entry_count > ZFVP_META_MAX_ENTRIES) {
        (void)g_card_close(fd);
        record_error((uint32_t)ZFVP_ERR_NOR_META, detail);
        return 0;
    }
    g_probe_target_ok++;
    zfvp_sha256 body;
    zfvp_sha256_init(&body);
    uint64_t cursor = (uint64_t)ZFVP_FNOR_HEADER_BYTES +
                      (uint64_t)h.entry_count * (uint64_t)ZFVP_FNOR_ENTRY_BYTES;
    uint64_t prev_end = 0u;
    uint32_t prev_kind = 0u;
    uint64_t last_xip_page = UINT64_MAX;
    for (uint32_t i = 0u; i < h.entry_count; ++i) {
        uint8_t eraw[ZFVP_FNOR_ENTRY_BYTES];
        if (probe_reader_read(&r, eraw, ZFVP_FNOR_ENTRY_BYTES) != ZFVP_FNOR_ENTRY_BYTES) {
            (void)g_card_close(fd);
            record_error((uint32_t)ZFVP_ERR_CARD_READ, detail);
            return 0;
        }
        zfvp_sha256_update(&body, eraw, ZFVP_FNOR_ENTRY_BYTES);
        zfvp_fnor_entry e;
        if (!zfvp_fnor_parse_entry(eraw, &e)) {
            (void)g_card_close(fd);
            record_error((uint32_t)ZFVP_ERR_NOR_META, (detail << 24) | (i & 0xFFFFFFu));
            return 0;
        }
        uint32_t kind = (e.flags & ZFVP_FNOR_FLAG_LIVE_DATA) ? 1u : 0u;
        if (kind < prev_kind || (kind == prev_kind && e.nor_offset < prev_end) ||
            (kind == 1u && h.version < 2u)) {
            (void)g_card_close(fd);
            record_error((uint32_t)ZFVP_ERR_NOR_META, (detail << 24) | (i & 0xFFFFFFu));
            return 0;
        }
        prev_kind = kind;
        prev_end = e.nor_offset + (uint64_t)e.bytes;
        if (e.payload_offset != cursor) {
            (void)g_card_close(fd);
            record_error((uint32_t)ZFVP_ERR_NOR_META, (detail << 24) | (i & 0xFFFFFFu));
            return 0;
        }
        cursor += (uint64_t)e.bytes;
        uint64_t va = zfvp_fnor_target_va(&e);
        uint64_t pa = physical_page(va);
        uint64_t end_page = physical_page(va + (uint64_t)e.bytes - 1u);
        if (pa == 0u || end_page == 0u) {
            g_probe_pa_faults++;
            (void)g_card_close(fd);
            record_error((uint32_t)ZFVP_ERR_NOR_META, (detail << 24) | (i & 0xFFFFFFu));
            return 0;
        }
        g_probe_entries++;
        int is_live = (kind == 1u);
        int is_cave = (!is_live) && zfvp_va_in_cave(va, e.bytes);
        if (is_cave) {
            g_probe_cave_skipped++;
        } else {
            uint8_t digest[32];
            probe_hash_memory(va, e.bytes, digest);
            g_probe_verify_checked++;
            if (bytes_equal(digest, e.original_sha256, 32u)) {
                g_probe_verify_ok++;
            } else {
                g_probe_verify_bad++;
                if (is_live) g_probe_live_bad++; else g_probe_solid_bad++;
                if (g_probe_first_bad_file == 0u) {
                    g_probe_first_bad_file = detail;
                    g_probe_first_bad_index = i;
                    g_probe_first_bad_live = kind;
                }
            }
        }
        if (is_live) {
            g_probe_live_entries++;
            if (!preflight_direct(va, e.bytes)) {
                g_probe_write_bad++;
                (void)g_card_close(fd);
                record_error((uint32_t)ZFVP_ERR_WRITE, (detail << 24) | (i & 0xFFFFFFu));
                return 0;
            }
        } else {
            uint64_t page_va = va & ~UINT64_C(0xfff);
            if (pa == page_va) {
                g_probe_xip_entries++;
                if (page_va != last_xip_page) { g_probe_xip_pages++; last_xip_page = page_va; }
            } else {
                g_probe_ddr_entries++;
                if (!preflight_direct(va, e.bytes)) {
                    g_probe_write_bad++;
                    (void)g_card_close(fd);
                    record_error((uint32_t)ZFVP_ERR_WRITE, (detail << 24) | (i & 0xFFFFFFu));
                    return 0;
                }
            }
        }
        if ((i & 63u) == 63u) {
            g_probe_yields++;
            (void)g_task_delay(1u);
        }
    }
    uint64_t payload_start = (uint64_t)ZFVP_FNOR_HEADER_BYTES +
                             (uint64_t)h.entry_count * (uint64_t)ZFVP_FNOR_ENTRY_BYTES;
    if (cursor != h.file_bytes) {
        (void)g_card_close(fd);
        record_error((uint32_t)ZFVP_ERR_NOR_META, detail);
        return 0;
    }
    uint64_t left = h.file_bytes - payload_start;
    uint8_t chunk[64];
    uint32_t chunk_no = 0u;
    while (left > 0u) {
        uint32_t take = (left > (uint64_t)sizeof(chunk)) ? (uint32_t)sizeof(chunk) : (uint32_t)left;
        if (probe_reader_read(&r, chunk, take) != take) {
            (void)g_card_close(fd);
            record_error((uint32_t)ZFVP_ERR_CARD_READ, detail);
            return 0;
        }
        zfvp_sha256_update(&body, chunk, take);
        left -= take;
        if ((++chunk_no & 63u) == 0u) {
            g_probe_yields++;
            (void)g_task_delay(1u);
        }
    }
    uint8_t body_digest[32];
    zfvp_sha256_final(&body, body_digest);
    if (!bytes_equal(body_digest, h.payload_sha256, 32u)) {
        (void)g_card_close(fd);
        record_error((uint32_t)ZFVP_ERR_NOR_BODY, detail);
        return 0;
    }
    g_probe_body_ok++;
    if (g_card_close(fd) != 0u) {
        record_error((uint32_t)ZFVP_ERR_CARD_CLOSE, detail);
        return 0;
    }
    g_probe_files_ok++;
    if (file_idx < 3u) {
        g_verify_file_bytes[file_idx] = h.file_bytes;
        g_verify_entries[file_idx] = h.entry_count;
        for (uint32_t k = 0u; k < 32u; ++k) g_verify_payload_sha[file_idx][k] = h.payload_sha256[k];
        g_verify_ok[file_idx] = 1u;
    }
    return 1;
}
__attribute__((used)) static void probe_run(void) {
    for (uint32_t i = 0u; i < 3u; ++i) {
        if (!probe_one_file(i, k_nor_paths[i])) return;
    }
    if (g_probe_verify_bad != 0u) {
        record_error((uint32_t)ZFVP_ERR_NOR_ORIG,
                     (g_probe_first_bad_file << 24) | (g_probe_first_bad_index & 0xFFFFFFu));
    }
}

static int shadow_lookup(uint64_t page_va, uint64_t *owned_out) {
    for (uint32_t i = 0u; i < g_shadow_count; ++i) {
        if (g_shadow_page_va[i] == page_va) { *owned_out = g_shadow_owned_va[i]; return 1; }
    }
    return 0;
}
static int apply_direct_entry(uint64_t va, const uint8_t *payload, uint32_t bytes, uint32_t detail, int is_live) {
    uint32_t done = 0u;
    while (done < bytes) {
        uint64_t at = va + done;
        uint32_t off = (uint32_t)(at & UINT64_C(0xfff));
        uint32_t step = ZFVP_PAGE_BYTES - off;
        if (step > bytes - done) step = bytes - done;
        uint64_t wr = direct_write_pointer(at, 0u);
        if (!wr) {
            g_apply_page_errors++;
            record_error((uint32_t)ZFVP_ERR_WRITE, detail);
            return 0;
        }
        volatile uint8_t *dst = (volatile uint8_t *)(uintptr_t)wr;
        for (uint32_t i = 0u; i < step; ++i) dst[i] = payload[done + i];
        cache_clean_range(wr, step);
        cache_clean_range(at, step);
        __asm__ volatile("dsb sy" ::: "memory");
        done += step;
    }
    if (is_live) g_apply_live_ok++; else g_apply_ddr_ok++;
    return 1;
}
static int apply_xip_entry(uint64_t va, const uint8_t *payload, uint32_t bytes, uint32_t detail) {
    uint64_t page_va = va & ~UINT64_C(0xfff);
    uint32_t off = (uint32_t)(va & UINT64_C(0xfff));
    uint64_t owned = 0u;
    if (!shadow_lookup(page_va, &owned)) {
        if (g_shadow_count >= ZFVP_SHADOW_MAX) {
            g_apply_page_errors++;
            record_error((uint32_t)ZFVP_ERR_POOL, detail);
            return 0;
        }
        owned = pool_alloc();
        if (!owned) {
            g_apply_page_errors++;
            record_error((uint32_t)ZFVP_ERR_POOL, detail);
            return 0;
        }
        const volatile uint8_t *src = (const volatile uint8_t *)(uintptr_t)page_va;
        volatile uint8_t *dst = (volatile uint8_t *)(uintptr_t)owned;
        for (uint32_t i = 0u; i < ZFVP_PAGE_BYTES; ++i) dst[i] = src[i];
        volatile uint8_t *at = (volatile uint8_t *)(uintptr_t)(owned + off);
        for (uint32_t i = 0u; i < bytes; ++i) at[i] = payload[i];
        cache_clean_range(owned, ZFVP_PAGE_BYTES);
        dsb_ish();
        int err = page_replace(page_va, owned);
        if (err) {
            g_apply_page_errors++;
            record_error((uint32_t)err, detail);
            return 0;
        }
        g_shadow_page_va[g_shadow_count] = page_va;
        g_shadow_owned_va[g_shadow_count] = owned;
        g_shadow_count++;
        g_apply_xip_pages++;
        finish_caches();
    } else {
        volatile uint8_t *at = (volatile uint8_t *)(uintptr_t)(owned + off);
        for (uint32_t i = 0u; i < bytes; ++i) at[i] = payload[i];
        cache_clean_range(owned + off, bytes);
        dsb_ish();
        finish_caches();
    }
    g_apply_xip_ok++;
    return 1;
}
static int apply_patch_solid(uint64_t va, const uint8_t *payload, uint32_t bytes, uint32_t detail) {
    uint64_t page_va = va & ~UINT64_C(0xfff);
    uint64_t owned = 0u;
    if (shadow_lookup(page_va, &owned)) {
        if ((va >> 12) != ((va + bytes - 1u) >> 12)) {
            g_apply_page_errors++;
            record_error((uint32_t)ZFVP_ERR_NOR_META, detail);
            return 0;
        }
        uint32_t off = (uint32_t)(va & UINT64_C(0xfff));
        volatile uint8_t *at = (volatile uint8_t *)(uintptr_t)(owned + off);
        for (uint32_t i = 0u; i < bytes; ++i) at[i] = payload[i];
        cache_clean_range(owned + off, bytes);
        dsb_ish();
        finish_caches();
        g_apply_xip_ok++;
        return 1;
    }
    uint64_t pa = physical_page(va);
    if (!pa) {
        g_apply_page_errors++;
        record_error((uint32_t)ZFVP_ERR_PA, detail);
        return 0;
    }
    if (pa == page_va) {
        if ((va >> 12) != ((va + bytes - 1u) >> 12)) {
            g_apply_page_errors++;
            record_error((uint32_t)ZFVP_ERR_NOR_META, detail);
            return 0;
        }
        return apply_xip_entry(va, payload, bytes, detail);
    }
    int is_cave = zfvp_va_in_cave(va, bytes);
    if (!apply_direct_entry(va, payload, bytes, detail, 0)) return 0;
    if (is_cave) g_apply_cave_ok++;
    return 1;
}
static int apply_one_file(uint32_t file_idx, const char *path, uint32_t pass) {
    uint32_t fdetail = file_idx + 1u;
    if (file_idx >= 3u || !g_verify_ok[file_idx]) {
        record_error((uint32_t)ZFVP_ERR_NOR_BODY, fdetail);
        return 0;
    }
    int32_t fd = g_card_open(path, 0u, 0u);
    g_probe_last_fd = (uint32_t)fd;
    if (fd < 0) { record_error((uint32_t)ZFVP_ERR_CARD_OPEN, fdetail); return 0; }
    zfvp_reader r;
    r.fd = fd; r.pos = 0u; r.len = 0u; r.total = 0u; r.reads = 0u;
    uint8_t raw[ZFVP_FNOR_HEADER_BYTES];
    if (probe_reader_read(&r, raw, ZFVP_FNOR_HEADER_BYTES) != ZFVP_FNOR_HEADER_BYTES) {
        (void)g_card_close(fd);
        record_error((uint32_t)ZFVP_ERR_CARD_READ, fdetail);
        return 0;
    }
    zfvp_fnor_header h;
    if (!zfvp_fnor_parse_header(raw, &h) ||
        !bytes_equal(h.target_sha256, k_target_sha256, sizeof(k_target_sha256)) ||
        h.entry_count > ZFVP_META_MAX_ENTRIES ||
        h.file_bytes != g_verify_file_bytes[file_idx] ||
        h.entry_count != g_verify_entries[file_idx]) {
        (void)g_card_close(fd);
        record_error((uint32_t)ZFVP_ERR_NOR_BODY, fdetail);
        return 0;
    }
    zfvp_sha256 body;
    zfvp_sha256_init(&body);
    uint64_t cursor = (uint64_t)ZFVP_FNOR_HEADER_BYTES +
                      (uint64_t)h.entry_count * (uint64_t)ZFVP_FNOR_ENTRY_BYTES;
    uint64_t prev_end = 0u;
    uint32_t prev_kind = 0u;
    for (uint32_t i = 0u; i < h.entry_count; ++i) {
        uint8_t eraw[ZFVP_FNOR_ENTRY_BYTES];
        if (probe_reader_read(&r, eraw, ZFVP_FNOR_ENTRY_BYTES) != ZFVP_FNOR_ENTRY_BYTES) {
            (void)g_card_close(fd);
            record_error((uint32_t)ZFVP_ERR_CARD_READ, fdetail);
            return 0;
        }
        zfvp_sha256_update(&body, eraw, ZFVP_FNOR_ENTRY_BYTES);
        zfvp_fnor_entry e;
        if (!zfvp_fnor_parse_entry(eraw, &e)) {
            (void)g_card_close(fd);
            record_error((uint32_t)ZFVP_ERR_NOR_META, (fdetail << 24) | (i & 0xFFFFFFu));
            return 0;
        }
        uint32_t kind = (e.flags & ZFVP_FNOR_FLAG_LIVE_DATA) ? 1u : 0u;
        if (kind < prev_kind || (kind == prev_kind && e.nor_offset < prev_end) ||
            (kind == 1u && h.version < 2u) || e.payload_offset != cursor) {
            (void)g_card_close(fd);
            record_error((uint32_t)ZFVP_ERR_NOR_META, (fdetail << 24) | (i & 0xFFFFFFu));
            return 0;
        }
        prev_kind = kind;
        prev_end = e.nor_offset + (uint64_t)e.bytes;
        cursor += (uint64_t)e.bytes;
        g_meta_off[i] = e.nor_offset;
        g_meta_len[i] = (uint16_t)e.bytes;
        g_meta_flags[i] = (uint8_t)e.flags;
    }
    if (cursor != h.file_bytes) {
        (void)g_card_close(fd);
        record_error((uint32_t)ZFVP_ERR_NOR_META, fdetail);
        return 0;
    }
    for (uint32_t i = 0u; i < h.entry_count; ++i) {
        uint32_t nb = (uint32_t)g_meta_len[i];
        uint8_t pb[ZFVP_FNOR_MAX_ENTRY_BYTES];
        if (probe_reader_read(&r, pb, nb) != nb) {
            (void)g_card_close(fd);
            record_error((uint32_t)ZFVP_ERR_CARD_READ, fdetail);
            return 0;
        }
        zfvp_sha256_update(&body, pb, nb);
        uint32_t detail = (fdetail << 24) | (i & 0xFFFFFFu);
        int is_live = (g_meta_flags[i] & ZFVP_FNOR_FLAG_LIVE_DATA) ? 1 : 0;
        uint64_t va = is_live ? g_meta_off[i] : (ZFVP_FNOR_WINDOW_BASE + g_meta_off[i]);
        int is_cave = (!is_live) && zfvp_va_in_cave(va, nb);
        int do_apply = (pass == 0u) ? is_cave : !is_cave;
        if (do_apply) {
            int ok = is_live ? apply_direct_entry(va, pb, nb, detail, 1)
                             : apply_patch_solid(va, pb, nb, detail);
            if (!ok) { (void)g_card_close(fd); return 0; }
            g_apply_entries++;
        }
        if ((i & 63u) == 63u) { g_probe_yields++; (void)g_task_delay(1u); }
    }
    uint8_t body_digest[32];
    zfvp_sha256_final(&body, body_digest);
    if (!bytes_equal(body_digest, g_verify_payload_sha[file_idx], 32u)) {
        (void)g_card_close(fd);
        record_error((uint32_t)ZFVP_ERR_NOR_BODY, fdetail);
        return 0;
    }
    if (g_card_close(fd) != 0u) {
        record_error((uint32_t)ZFVP_ERR_CARD_CLOSE, fdetail);
        return 0;
    }
    g_apply_files_ok++;
    return 1;
}
__attribute__((used)) static void apply_cave_run(void) {
    g_apply_stage = 1u;
    for (uint32_t i = 0u; i < 3u; ++i) {
        if (!apply_one_file(i, k_nor_paths[i], 0u)) { g_apply_stage = 3u; return; }
    }
    finish_caches();
    g_apply_stage = 4u;
}
__attribute__((used)) static void apply_main_run(void) {
    g_apply_stage = 1u;
    for (uint32_t i = 0u; i < 3u; ++i) {
        if (!apply_one_file(i, k_nor_paths[i], 1u)) { g_apply_stage = 3u; return; }
    }
    finish_caches();
    g_apply_stage = 2u;
}
__attribute__((used)) static void apply_run(void) {
    apply_cave_run();
    if (g_error == 0u) apply_main_run();
}

static void t1_leaf_noop_run(void) {
    for (uint32_t i = 0u; i < ZFVP_SHADOW_PAGE_COUNT; ++i) {
        uint64_t va = zfvp_shadow_pages[i].va;
        uint64_t owned = pool_alloc();
        if (!owned) { record_error((uint32_t)ZFVP_ERR_POOL, i); return; }
        copy_bytes((void *)(uintptr_t)owned, (const void *)(uintptr_t)va, ZFVP_PAGE_BYTES);
        cache_clean_range(owned, ZFVP_PAGE_BYTES);
        dsb_ish();
        int error = page_replace(va, owned);
        if (error) { record_error((uint32_t)error, i); return; }
        g_blank_installed++;
    }
    uint64_t pages[ZFVP_HOOK_PAGE_COUNT + ZFVP_PAGE_PATCH_COUNT];
    uint32_t count = collect_existing_pages(pages);
    g_existing_total = count;
    for (uint32_t idx = 0u; idx < count; ++idx) {
        uint64_t owned = pool_alloc();
        if (!owned) { record_error((uint32_t)ZFVP_ERR_POOL, idx); return; }
        copy_bytes((void *)(uintptr_t)owned, (const void *)(uintptr_t)pages[idx], ZFVP_PAGE_BYTES);
        cache_clean_range(owned, ZFVP_PAGE_BYTES);
        dsb_ish();
        int error = page_replace(pages[idx], owned);
        if (error) { record_error((uint32_t)error, idx); return; }
        g_existing_installed++;
    }
    finish_caches();
}
static void t2_split_noop_run(void) {
#if ZFVP_TEST_XIP_PAGE_COUNT > 0u
    for (uint32_t i = 0u; i < ZFVP_TEST_XIP_PAGE_COUNT; ++i) {
        uint64_t page_va = k_test_xip_pages[i];
        uint64_t owned = pool_alloc();
        if (!owned) { record_error((uint32_t)ZFVP_ERR_POOL, i); return; }
        copy_bytes((void *)(uintptr_t)owned, (const void *)(uintptr_t)page_va, ZFVP_PAGE_BYTES);
        cache_clean_range(owned, ZFVP_PAGE_BYTES);
        dsb_ish();
        int error = page_replace(page_va, owned);
        if (error) { record_error((uint32_t)error, i); return; }
        g_apply_xip_pages++;
    }
    finish_caches();
    g_apply_stage = 2u;
#endif
}

static void zfvp_task_main(void *arg) {
    (void)arg;
    (void)g_task_delay(ZFVP_TASK_DELAY_MS);
#if ZFVP_TEST_MODE == 1u
    g_stage = ZFVP_STAGE_T1_LEAF;
    g_ui_dirty = 1u;
    put_all_controls();
    t1_leaf_noop_run();
    g_stage = ZFVP_STAGE_DONE;
    g_ui_dirty = 1u;
    put_all_controls();
#elif ZFVP_TEST_MODE == 2u
    g_stage = ZFVP_STAGE_T2_SPLIT;
    g_ui_dirty = 1u;
    put_all_controls();
    t2_split_noop_run();
    g_stage = ZFVP_STAGE_DONE;
    g_ui_dirty = 1u;
    put_all_controls();
#else
    int table_error = validate_generated_tables();
    if (table_error != ZFVP_ERR_NONE) {
        record_error((uint32_t)table_error, 0u);
        g_stage = ZFVP_STAGE_DONE;
    } else if (!g_card_open || !g_card_read || !g_card_close) {
        record_error((uint32_t)ZFVP_ERR_CARD_API, 0u);
        g_stage = ZFVP_STAGE_DONE;
    } else {
        g_stage = ZFVP_STAGE_NOR_VERIFY;
        g_probe_stage = 1u;
        g_ui_dirty = 1u;
        put_all_controls();
        probe_run();
        g_probe_stage = 2u;
        if (g_error == 0u) {
            g_stage = ZFVP_STAGE_APPLY_CAVE;
            g_ui_dirty = 1u;
            put_all_controls();
            apply_cave_run();
        }
        if (g_error == 0u) {
            uint32_t detail = 0u;
            g_stage = ZFVP_STAGE_BLANK;
            g_ui_dirty = 1u;
            put_all_controls();
            int error = install_blank_pages(&detail);
            if (error != ZFVP_ERR_NONE) {
                record_error((uint32_t)error, detail);
            }
        }
        if (g_error == 0u) {
            g_stage = ZFVP_STAGE_APPLY_MAIN;
            g_ui_dirty = 1u;
            put_all_controls();
            apply_main_run();
        }
        if (g_error == 0u) {
            g_stage = ZFVP_STAGE_HOOK_WAIT;
            g_ui_dirty = 1u;
            put_all_controls();
            install_existing_pages();
            finish_caches();
        }
        g_stage = ZFVP_STAGE_DONE;
        g_ui_dirty = 1u;
    }
#endif
    for (;;) {
        if (!g_stopping) {
            if (g_ui_dirty) put_all_controls();
            poll_ui_events();
        }
        (void)g_task_delay(250u);
    }
}

static FxResult zfvp_notify(void *context, uint32_t event) {
    (void)context;
    if (event == FX_RESIDENT_SHUTDOWN || event == FX_RESIDENT_PANIC) g_stopping = 1u;
    /* Shadow pages are pinned until reboot; nothing is restored. */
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
    addr = 0u;
    if (resolve_fn("camera.card.open", &addr)) g_card_open = (card_open_fn)addr;
    addr = 0u;
    if (resolve_fn("camera.card.read", &addr)) g_card_read = (card_read_fn)addr;
    addr = 0u;
    if (resolve_fn("camera.card.close", &addr)) g_card_close = (card_close_fn)addr;

    zero_bytes(&g_task_record, (uint32_t)sizeof(g_task_record));
    g_task_record.context = 0u;
    g_task_record.entry = (uintptr_t)(void (*)(void *))zfvp_task_main;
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
    exports->notify = zfvp_notify;
    return 0;
}
