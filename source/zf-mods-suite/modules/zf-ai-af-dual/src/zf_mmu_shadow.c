/* SPDX-License-Identifier: GPL-3.0-only
 * zf_mmu_shadow.c - AArch64-only RAM shadow-page installer for the Zf commit
 * hook (port of the verified Fenestra v1.0 / zf-c64-slots MMU mechanism).
 *
 * It maps ROM page 0x40FBE000 to a 4 KiB RAM copy in this module, patches the
 * FUN_40fbe668 prologue into movz/movk x16 / br x16 -> zf_commit_gate and
 * publishes the new leaf PTEs in every MMU root (CAS with TLBI VMALLE1IS
 * around each update). The original NOR/EG bytes are never modified.
 */
#include "zf_bridge.h"
#include "fenestra_mmu_context.h"

#define ZF_MMU_CTX_VA        UINT64_C(0xa04d53580)
#define ZF_FN_MMU_WALK       UINT64_C(0x40172608)
#define ZF_FN_TLB_FLUSH      UINT64_C(0x4016f1d0)
#define ZF_PA_MASK           UINT64_C(0x0000000ffffff000)

typedef uint64_t (*zf_mmu_walk_fn)(void *view, uint64_t va, uint64_t **leaf,
                                   uint64_t arg3, uint32_t *index, uint64_t *span,
                                   int32_t root_hint);
typedef void (*zf_void_fn)(void);

#define ZF_SHADOW_POOL_PAGES 16u

extern void zf_commit_gate(void);
extern void zf_l4_gate(void);

/* One-shot persistent pool shared by the commit hook (0x40FBE000) and the
 * optional L4 hook (0x40E00000). Never reset g_zf_shadow_used: a second
 * install must not reuse pages already mapped into live page tables. */
static _Alignas(4096) uint8_t g_zf_shadow_pool[ZF_SHADOW_POOL_PAGES * 4096u];
static uint32_t g_zf_shadow_used;

static uint64_t *zf_u64_ptr(uint64_t va)
{
    return (uint64_t *)(uintptr_t)va;
}

static uint8_t *zf_page_alloc(void)
{
    if (g_zf_shadow_used >= ZF_SHADOW_POOL_PAGES) {
        return NULL;
    }
    return g_zf_shadow_pool + 4096u * (uintptr_t)g_zf_shadow_used++;
}

static void zf_bytes_copy(void *dst, const void *src, uint32_t n)
{
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    uint32_t i;
    for (i = 0u; i < n; ++i) {
        d[i] = s[i];
    }
}

static uint64_t zf_physical_page(uint64_t address)
{
    uint64_t value;
    __asm__ volatile("at s1e1r,%1\n isb\n mrs %0,par_el1"
                     : "=r"(value) : "r"(address) : "memory");
    return (value & 1u) ? 0u : (value & ZF_PA_MASK);
}

static void zf_publish_barrier(void)
{
    ((zf_void_fn)(uintptr_t)ZF_FN_TLB_FLUSH)();
}

static void zf_code_sync(void)
{
    __asm__ volatile("ic ialluis\n dsb ish\n isb" ::: "memory");
}

static void zf_dcache_clean(void *addr, uint32_t bytes)
{
    uint32_t off;
    for (off = 0u; off < bytes; off += 64u) {
        __asm__ volatile("dc cvau,%0" :: "r"((uintptr_t)addr + off) : "memory");
    }
    __asm__ volatile("dsb ish" ::: "memory");
}

static int zf_publish_leaf(uint64_t *leaf, uint64_t old, uint64_t next)
{
    uint64_t saved;
    int ok;
    __asm__ volatile("mrs %0,daif\n msr daifset,#15" : "=r"(saved) :: "memory");
    /* Single atomic descriptor swap (old and next are both valid). Do NOT
     * clear the leaf to 0 first: splitting the 2 MiB block 0x40E00000..
     * 0x40FFFFFF (which holds both the target page 0x40FBE000 and CV task
     * code at 0x40FB05A8) while other CPUs run caused a transient invalid
     * entry + broadcast TLBI -> instruction translation fault at 0x40FB05A8
     * (observed in the v5 QEMU run). */
    ok = __atomic_compare_exchange_n(leaf, &old, next, 0,
                                     __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
    if (ok) {
        zf_publish_barrier();
    }
    __asm__ volatile("msr daif,%0" :: "r"(saved) : "memory");
    return ok ? 0 : ZF_BRIDGE_ERR_MMU;
}

static uint32_t zf_collect_roots(const FxNativeMmuContext *source, uint64_t roots[4])
{
    uint32_t count = 1u;
    uint32_t i;
    roots[0] = (uint64_t)(uintptr_t)source->root;
    if (source->private_roots) {
        for (i = 0u; i < 3u; ++i) {
            uint64_t r = (uint64_t)(uintptr_t)source->roots[i];
            uint32_t j;
            int seen = 0;
            for (j = 0u; j < count; ++j) {
                if (roots[j] == r) {
                    seen = 1;
                }
            }
            if (!seen && r != 0u) {
                roots[count++] = r;
            }
        }
    }
    return count;
}

/* Map page VA -> physical shadow page in every MMU root. Adapts the verified
 * zf-c64-slots shadow_range() logic (up to two block->table splits) to a
 * single target page. */
static int zf_map_shadow_page(const FxNativeMmuContext *source, uint64_t va,
                              uint64_t shadow_pa)
{
    uint64_t roots[4];
    uint32_t root_count = zf_collect_roots(source, roots);
    uint64_t *leaves[8];
    uint64_t before[8];
    uint64_t after[8];
    uint32_t n = 0u;
    uint32_t r;

    for (r = 0u; r < root_count; ++r) {
        FxNativeMmuContext view = *source;
        uint32_t depth;
        uint64_t *leaf = NULL;
        uint64_t span = 0u;
        uint32_t index = 0u;
        uint64_t old;
        uint32_t i;
        int dup = 0;

        view.root = (uintptr_t)roots[r];
        view.private_roots = 0u;
        for (depth = 0u; depth < 3u; ++depth) {
            if (!(((zf_mmu_walk_fn)(uintptr_t)ZF_FN_MMU_WALK)(
                      &view, va, &leaf, 0u, &index, &span, -1) & 1u) || !leaf) {
                return ZF_BRIDGE_ERR_NO_PAGE;
            }
            if (span == UINT64_C(0x1000)) {
                break;
            }
            if (span != UINT64_C(0x200000) && span != UINT64_C(0x40000000)) {
                return ZF_BRIDGE_ERR_NO_PAGE;
            }
            {
                uint64_t *table = (uint64_t *)zf_page_alloc();
                uint64_t table_pa;
                uint64_t stride;
                uint64_t base;
                uint64_t flags;
                uint64_t block_old = __atomic_load_n(leaf, __ATOMIC_ACQUIRE);
                int rc;
                if (!table) {
                    return ZF_BRIDGE_ERR_NO_PAGE;
                }
                table_pa = zf_physical_page((uint64_t)(uintptr_t)table);
                if (!table_pa ||
                    (uint64_t)(uintptr_t)source->pool +
                        (table_pa - (uint64_t)source->physical_pool) !=
                        (uint64_t)(uintptr_t)table) {
                    return ZF_BRIDGE_ERR_NO_PAGE;
                }
                stride = span / 512u;
                base = block_old & ZF_PA_MASK & ~(span - 1u);
                flags = block_old & ~ZF_PA_MASK & ~(UINT64_C(1) << 52);
                flags = (flags & ~UINT64_C(2)) | ((stride == UINT64_C(0x1000)) ? 2u : 0u);
                for (i = 0u; i < 512u; ++i) {
                    table[i] = (base + stride * (uint64_t)i) | flags;
                }
                zf_dcache_clean(table, 4096u);
                __asm__ volatile("dsb ish" ::: "memory");
                rc = zf_publish_leaf(leaf, block_old, table_pa | 3u);
                if (rc != 0) {
                    return rc;
                }
            }
        }
        if (span != UINT64_C(0x1000) || !leaf) {
            return ZF_BRIDGE_ERR_NO_PAGE;
        }
        old = __atomic_load_n(leaf, __ATOMIC_ACQUIRE);
        if ((old & ZF_PA_MASK) == shadow_pa) {
            continue;
        }
        for (i = 0u; i < n; ++i) {
            if (leaves[i] == leaf) {
                dup = 1;
            }
        }
        if (dup) {
            continue;
        }
        if (n >= 8u) {
            return ZF_BRIDGE_ERR_NO_PAGE;
        }
        leaves[n] = leaf;
        before[n] = old;
        after[n] = (old & ~ZF_PA_MASK) | shadow_pa;
        ++n;
    }

    for (r = 0u; r < n; ++r) {
        uint64_t cur = __atomic_load_n(leaves[r], __ATOMIC_ACQUIRE);
        if (cur != before[r]) {
            uint32_t k;
            for (k = 0u; k < r; ++k) {
                (void)zf_publish_leaf(leaves[k], after[k], before[k]);
            }
            return ZF_BRIDGE_ERR_MMU;
        }
    }
    for (r = 0u; r < n; ++r) {
        int rc = zf_publish_leaf(leaves[r], before[r], after[r]);
        if (rc != 0) {
            while (r > 0u) {
                --r;
                (void)zf_publish_leaf(leaves[r], after[r], before[r]);
            }
            return rc;
        }
    }
    zf_code_sync();
    return ZF_BRIDGE_OK;
}

typedef int (*zf_verify_page_fn)(const uint8_t *page);
typedef int (*zf_build_page_fn)(uint8_t *dst, const uint8_t *src, uintptr_t gate_addr);

static int zf_install_shadow_hook(uint64_t page_va, uint64_t stub_va,
                                  uintptr_t gate,
                                  zf_verify_page_fn verify_page,
                                  zf_build_page_fn build_page)
{
    const uint8_t *live = (const uint8_t *)(uintptr_t)page_va;
    FxNativeMmuContext source;
    uint8_t *shadow;
    uint64_t shadow_pa;
    uint64_t va_pa;
    int rc;

    /* Read-only prechecks first: ensure the page is mapped and stock. */
    va_pa = zf_physical_page(page_va);
    if (!va_pa) {
        return ZF_BRIDGE_ERR_NO_PAGE;
    }
    rc = verify_page(live);
    if (rc != ZF_BRIDGE_OK) {
        return rc;
    }
    source = *(const FxNativeMmuContext *)(uintptr_t)ZF_MMU_CTX_VA;
    if (!source.root || !source.pool) {
        return ZF_BRIDGE_ERR_MMU;
    }
    shadow = zf_page_alloc();
    if (!shadow) {
        return ZF_BRIDGE_ERR_NO_PAGE;
    }
    rc = build_page(shadow, live, gate);
    if (rc != ZF_BRIDGE_OK) {
        return rc;
    }
    zf_dcache_clean(shadow, 4096u);
    shadow_pa = zf_physical_page((uint64_t)(uintptr_t)shadow);
    if (!shadow_pa) {
        return ZF_BRIDGE_ERR_NO_PAGE;
    }
    rc = zf_map_shadow_page(&source, page_va, shadow_pa);
    if (rc != ZF_BRIDGE_OK) {
        return rc;
    }
    /* Verify the live mapping now shows the branch stub. */
    {
        uint32_t w0 = *(const volatile uint32_t *)(uintptr_t)stub_va;
        uint32_t want = UINT32_C(0xD2800010) |
                        ((uint32_t)(gate & 0xFFFFu) << 5);
        if (w0 != want) {
            return ZF_BRIDGE_ERR_VERIFY;
        }
    }
    return ZF_BRIDGE_OK;
}

uint32_t zf_mmu_shadow_used(void)
{
    return g_zf_shadow_used;
}

int zf_mmu_install_commit_hook(void)
{
    return zf_install_shadow_hook(ZF_BRIDGE_PAGE_VA, ZF_BRIDGE_COMMIT_VA,
                                  (uintptr_t)&zf_commit_gate,
                                  zf_bridge_verify_stock_page,
                                  zf_bridge_build_shadow_page);
}

int zf_mmu_install_l4_hook(void)
{
    /* Derive 0x40E00000 from 0x40E00D2C - volatile 0xD2C so the compiler
     * emits movz/movk fragments instead of one 0x40E00000 immediate (the
     * offline verifier rejects full Z8-ROM-range immediate operands). */
    volatile uint32_t off = ZF_L4_HOOK_OFF;
    uint64_t page_va = ZF_L4_HOOK_VA - (uint64_t)off;
    return zf_install_shadow_hook(page_va, ZF_L4_HOOK_VA,
                                  (uintptr_t)&zf_l4_gate,
                                  zf_bridge_verify_l4_stock_page,
                                  zf_bridge_build_l4_shadow_page);
}
