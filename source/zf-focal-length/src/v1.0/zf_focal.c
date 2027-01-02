/* zf-focal-length -- native v4 Fenestra 1.0 live focal length display for Nikon Zf C3.01.
 *
 * Port of QHXWL/zf-mods 29-focal-length (docs/01-port-analysis.md).
 * Single EL1 resident module (fenestra_native_entry):
 *   - resolves rtos.task.* / rtos.memory.* and core.translation, allocates a
 *     16 KiB stack and starts one owned RTOS task;
 *   - the task opens the Fenestra v1.0 platform bindings (core.memory,
 *     rtos.mappings, core.machine, camera.nor.redirect, card.files), maps a
 *     module-owned 4 KiB page carrying the cave trampolines + FlState at fixed
 *     VA 0x48300000 (rtos.mappings, MAP_ROOT when the port needs it), and
 *     applies ONE atomic camera.nor.redirect batch of three 4-byte DDR spans
 *     (pinned original/replacement SHA-256) redirecting the stock focal-length
 *     display code into the cave;
 *   - the WonderLantern page "focal length display" owns two switches:
 *     "Focal length display" (default On) and "Hide on prime lens" (default
 *     On). FlState.enabled gates the cave trampolines (0 = exact stock
 *     behaviour); FlState.hide_prime makes the helper suppress the number
 *     when the lens reports shortest == longest focal code (prime lens;
 *     helper reads the stock parsed 0x2870 lens buffer directly, the same
 *     bytes the stock field getter 0x41067d10 returns for fields 0x1fb /
 *     0x1fc). The choices
 *     are persisted in two card records under A:\\FENESTRA\\ (card.files),
 *     never in Nikon NVM.
 *
 * The cave code only reads stock state and never writes stock globals.
 * Zf C3.01 stock firmware addresses only (identity pinned in entry).
 */
#include <stdint.h>
#include <stddef.h>
#include "fenestra_native_sdk.h"
#include "fenestra_native_rtos.h"
#include "fenestra_platform.h"
#include "fenestra_resources.h"
#include "fenestra_mapping.h"
#include "fenestra_machine.h"
#include "fenestra_nor_redirect.h"
#include "focal_patch.h"

#define PTR(a) ((void *)(uintptr_t)(a))

/* ---- cave/State layout (must match src/v1.0/cave.S offsets) -------- */
typedef struct {
    uint32_t magic;                 /* 0x00 FL_STATE_MAGIC */
    volatile uint32_t enabled;      /* 0x04 1 = On (show focal length) */
    volatile uint32_t last;         /* 0x08 cached focal (0.1 mm), 0 none, -1 non-CPU */
    volatile uint32_t a_calls;      /* 0x0c A trampoline calls */
    volatile uint32_t b_calls;      /* 0x10 B trampoline helper calls */
    volatile uint32_t c_calls;      /* 0x14 C trampoline calls */
    volatile uint32_t b_changes;    /* 0x18 cached value stores */
    volatile uint32_t stage;        /* 0x1c helper stage (1 view,2 Q,3 S,4 non-CPU,5 zero,6 ok,7 prime hidden) */
    volatile uint32_t h_calls;      /* 0x20 helper calls */
    volatile uint32_t err_stage;    /* 0x24 module init failure stage (0 none) */
    volatile uint32_t err_rc;       /* 0x28 module init failure FxResult */
    volatile uint32_t progress;     /* 0x2c last setup step reached (diagnostic) */
    volatile uint32_t diag_attrs;   /* 0x30 translate attributes of the cave buffer page */
    volatile uint32_t diag_pa_lo;   /* 0x34 physical address low */
    volatile uint32_t diag_pa_hi;   /* 0x38 physical address high */
    volatile uint32_t hide_prime;   /* 0x3c 1 = hide the display on prime lenses */
    volatile uint32_t lens_class;   /* 0x40 helper: 0 unknown, 1 zoom, 2 prime */
    volatile uint32_t min_code;     /* 0x44 helper: shortest focal code (field 0x1fb) */
    volatile uint32_t max_code;     /* 0x48 helper: longest focal code (field 0x1fc) */
} FlState;
_Static_assert(offsetof(FlState, enabled) == 0x04u, "cave state layout");
_Static_assert(offsetof(FlState, last) == 0x08u, "cave state layout");
_Static_assert(offsetof(FlState, a_calls) == 0x0cu, "cave state layout");
_Static_assert(offsetof(FlState, b_calls) == 0x10u, "cave state layout");
_Static_assert(offsetof(FlState, c_calls) == 0x14u, "cave state layout");
_Static_assert(offsetof(FlState, b_changes) == 0x18u, "cave state layout");
_Static_assert(offsetof(FlState, stage) == 0x1cu, "cave state layout");
_Static_assert(offsetof(FlState, h_calls) == 0x20u, "cave state layout");
_Static_assert(offsetof(FlState, err_stage) == 0x24u, "cave state layout");
_Static_assert(offsetof(FlState, err_rc) == 0x28u, "cave state layout");
_Static_assert(offsetof(FlState, progress) == 0x2cu, "cave state layout");
_Static_assert(offsetof(FlState, diag_attrs) == 0x30u, "cave state layout");
_Static_assert(offsetof(FlState, hide_prime) == 0x3cu, "cave state layout");
_Static_assert(offsetof(FlState, lens_class) == 0x40u, "cave state layout");
_Static_assert(offsetof(FlState, min_code) == 0x44u, "cave state layout");
_Static_assert(offsetof(FlState, max_code) == 0x48u, "cave state layout");
_Static_assert(sizeof(FlState) == 0x4cu, "cave state size");
#define FL_STATE_MAGIC 0x464c5a46u /* "FZLF" little-endian */
/* Zf port attribute word: low two bits carry the permission selector
 * (0 = heap RW no-exec, 2 = RWX, 3 = RX; see native_rtos.c buffer staging).
 * The cave page holds code AND the FlState words, so it must be RWX (2). */
#define FL_MAP_ATTR(a) (((uint32_t)(a) & ~3u) | 2u)

/* ---- init stages (Status text "E<stage>:<rc>" on failure) ---------- */
enum {
    ST_OK = 0, ST_BIND_MEMORY = 1, ST_BIND_MAPPINGS, ST_BIND_MACHINE, ST_BIND_NOR,
    ST_MAP_QUERY, ST_ALLOC, ST_TRANSLATE_NATIVE, ST_TRANSLATE_ALIAS, ST_MAP,
    ST_CLEAN, ST_ICACHE, ST_PROBE, ST_NOR_BEGIN, ST_NOR_ADD, ST_NOR_FEED,
    ST_NOR_VERIFY, ST_NOR_COMMIT, ST_DONE, ST_PREPARE = 0x20, ST_COPIED, ST_CLEANED,
    ST_TRANSLATED, ST_MAPPED, ST_ICACHED, ST_PROBED
};

/* ---- preference record (two slots, checksum, monotonically numbered)
 * v1: flags field held "index" 0/1 = enabled only (still accepted: migrated
 *     so that hide_prime takes FL_DEFAULT_HIDE_PRIME).
 * v2: flags bit0 = enabled, bit1 = hide_prime. */
typedef struct {
    uint32_t magic, version, sequence, flags, checksum;
} FlPref;
#define FL_PREF_MAGIC 0x46504c46u /* "FLPF" */
#define FL_PREF_VERSION 2u
#define FL_DEFAULT_HIDE_PRIME 1u   /* new switch defaults to On */
static const char *const k_pref_names[2] = { "zf-focal-pref0.bin", "zf-focal-pref1.bin" };

enum { UI_ROOT = 1u << 0, UI_ENABLED = 1u << 1, UI_HIDE = 1u << 2, UI_STATE = 1u << 3, UI_DIAG = 1u << 4 };

#define TASK_PERIOD_TICKS 10u   /* 10 ms */
#define DIAG_TICKS 50u          /* 500 ms diagnostic refresh */
#define TASK_STACK_BYTES 16384u

static const FxNativeBootstrap *g_api;
static int32_t (*g_task_create)(const FxRtosNativeTask *);
static int32_t (*g_task_resume)(int32_t);
static int32_t (*g_task_delay)(uint32_t);
static void *(*g_alloc)(uint32_t, uint32_t);
static void (*g_free)(void *);
static uint64_t (*g_translate)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t);
static volatile uint32_t g_stop;
static FxUiControl g_ctrl;

typedef struct {
    uint32_t enabled;                   /* shadow of FlState.enabled */
    uint32_t hide_prime;                /* shadow of FlState.hide_prime */
    uint32_t err_stage, err_rc;         /* first fatal init failure */
    uint32_t patched;
    uint32_t pref_found, pref_seq, pref_slot, pref_err, pref_rc, pref_dirty;
    uint32_t private_roots, attributes;
    uint32_t ui_pending, ui_error, ui_sig;
    uint64_t memory, mappings, machine, nor, files;
    uint64_t cave_buffer, cave_native, physical;
    FlState *state;
} FlRuntime;
static FlRuntime g;

/* ---- small byte/string helpers (freestanding, no libc) -------------- */
static void copy_bytes(void *dst, const void *src, uint32_t n) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    for (uint32_t i = 0; i < n; ++i) d[i] = s[i];
}
static void zero_bytes(void *dst, uint32_t n) {
    uint8_t *d = (uint8_t *)dst;
    for (uint32_t i = 0; i < n; ++i) d[i] = 0;
}
static uint32_t txt_put(char *d, uint32_t n, uint32_t cap, const char *s) {
    while (*s && n + 1u < cap) d[n++] = *s++;
    d[n] = 0;
    return n;
}
static uint32_t txt_u32(char *d, uint32_t n, uint32_t cap, uint32_t v) {
    char tmp[10];
    uint32_t k = 0u;
    if (v == 0u) tmp[k++] = '0';
    while (v > 0u && k < sizeof(tmp)) { tmp[k++] = (char)('0' + v % 10u); v /= 10u; }
    while (k > 0u && n + 1u < cap) d[n++] = tmp[--k];
    d[n] = 0;
    return n;
}
static void ctrl_zero(FxUiControl *c) { zero_bytes(c, (uint32_t)sizeof(*c)); }
static void ctrl_text(char *d, const char *s) {
    uint32_t i = 0u;
    while (i < 127u && s[i]) { d[i] = s[i]; ++i; }
    d[i] = 0;
}

/* ---- Fenestra v1.0 platform binding helpers ------------------------- */
static int open_binding(const char *name, uint64_t *handle) {
    char nm[64];
    zero_bytes(nm, (uint32_t)sizeof(nm));
    uint32_t i = 0u;
    while (i < 63u && name[i]) { nm[i] = name[i]; ++i; }
    const uint64_t args[4] = { FX_BIND_OPEN, 1u, 0u, 0u };
    FxServiceReply rep;
    zero_bytes(&rep, (uint32_t)sizeof(rep));
    FxResult rc = fx_native_request(g_api, FX_S_PLATFORM, args, nm, (uint32_t)sizeof(nm), &rep);
    if (rc != FX_OK || !rep.value[0]) return 0;
    *handle = rep.value[0];
    return 1;
}
static FxResult bind_call(uint64_t binding, uint32_t subop, const void *data, uint32_t bytes,
                          FxServiceReply *rep) {
    const uint64_t args[4] = { FX_BIND_CALL, binding, subop, 0u };
    return fx_native_request(g_api, FX_S_PLATFORM, args, data, bytes, rep);
}
static FxResult machine_instructions(uint64_t address) {
    FxMachineRequest mr;
    mr.address = address;
    mr.value = 0u;
    mr.bytes = FL_PAGE_BYTES;
    mr.reserved = 0u;
    FxServiceReply rep;
    return bind_call(g.machine, FX_MACHINE_INSTRUCTIONS, &mr, (uint32_t)sizeof(mr), &rep);
}
static FxResult map_op(uint32_t op, uint64_t address, uint64_t physical, FxServiceReply *rep) {
    FxMappingRootRequest rq;
    zero_bytes(&rq, (uint32_t)sizeof(rq));
    rq.mapping.address = address;
    uint32_t subop = op;
    uint32_t len = (uint32_t)sizeof(FxMappingRequest);
    if (op == FX_MAPPING_MAP) {
        rq.mapping.physical = physical;
        rq.mapping.bytes = FL_PAGE_BYTES;
        rq.mapping.attributes = FL_MAP_ATTR(g.attributes);
    }
    if (g.private_roots) {
        subop = op == FX_MAPPING_MAP ? FX_MAPPING_MAP_ROOT : FX_MAPPING_TRANSLATE_ROOT;
        len = (uint32_t)sizeof(rq);
    }
    return bind_call(g.mappings, subop, &rq, len, rep);
}

/* ---- card.files preference helpers ---------------------------------- */
static FxResult file_open_small(const char *name, uint32_t mode, uint64_t *handle) {
    FxFileRequest r;
    zero_bytes(&r, (uint32_t)sizeof(r));
    r.mode = mode;
    for (uint32_t i = 0u; i < 63u && name[i]; ++i) r.name[i] = name[i];
    FxServiceReply rep;
    FxResult rc = bind_call(g.files, FX_FILE_OPEN, &r, (uint32_t)sizeof(r), &rep);
    if (rc == FX_OK) *handle = rep.value[0];
    return rc;
}
static FxResult file_close_small(uint64_t handle) {
    FxFileRequest r;
    zero_bytes(&r, (uint32_t)sizeof(r));
    r.handle = handle;
    FxServiceReply rep;
    return bind_call(g.files, FX_FILE_CLOSE, &r, (uint32_t)sizeof(r), &rep);
}
static FxResult file_read_small(uint64_t handle, void *dst, uint32_t bytes, uint32_t *got) {
    FxFileRequest r;
    zero_bytes(&r, (uint32_t)sizeof(r));
    r.handle = handle;
    r.bytes = bytes;
    FxServiceReply rep;
    *got = 0u;
    FxResult rc = bind_call(g.files, FX_FILE_READ, &r, (uint32_t)sizeof(r), &rep);
    if (rc != FX_OK) return rc;
    uint32_t n = rep.bytes < bytes ? rep.bytes : bytes;
    copy_bytes(dst, rep.data, n);
    *got = n;
    return FX_OK;
}
static FxResult file_write_small(uint64_t handle, const void *src, uint32_t bytes, uint32_t *done) {
    uint8_t pkt[sizeof(FxFileRequest) + sizeof(FlPref)] __attribute__((aligned(8)));
    zero_bytes(pkt, (uint32_t)sizeof(pkt));
    FxFileRequest r;
    zero_bytes(&r, (uint32_t)sizeof(r));
    r.handle = handle;
    r.bytes = bytes;
    copy_bytes(pkt, &r, (uint32_t)sizeof(r));
    copy_bytes(pkt + sizeof(r), src, bytes);
    FxServiceReply rep;
    FxResult rc = bind_call(g.files, FX_FILE_WRITE, pkt, (uint32_t)sizeof(r) + bytes, &rep);
    *done = (uint32_t)rep.value[0];
    return rc;
}
static uint32_t pref_checksum(const FlPref *p) {
    const uint8_t *b = (const uint8_t *)p;
    uint32_t h = 2166136261u;
    for (uint32_t i = 0u; i < (uint32_t)offsetof(FlPref, checksum); ++i) {
        h ^= b[i];
        h *= 16777619u;
    }
    return h;
}
static FxResult pref_read_slot(uint32_t slot, FlPref *out, uint32_t *present) {
    *present = 0u;
    if (!g.files) return FX_CAPABILITY;
    uint64_t h = 0u;
    FxResult rc = file_open_small(k_pref_names[slot], FX_FILE_READ_ONLY, &h);
    if (rc == FX_EMPTY) return FX_OK;              /* no file: no record */
    if (rc != FX_OK) return rc;
    uint8_t buf[sizeof(FlPref) + 1u];
    uint32_t got = 0u;
    FxResult rr = file_read_small(h, buf, (uint32_t)sizeof(buf), &got);
    FxResult rc2 = file_close_small(h);
    if (rr != FX_OK) return rr;
    if (rc2 != FX_OK) return rc2;
    if (got != (uint32_t)sizeof(FlPref)) return FX_OK;
    FlPref p;
    copy_bytes(&p, buf, (uint32_t)sizeof(p));
    if (p.magic != FL_PREF_MAGIC || p.sequence == 0u || p.checksum != pref_checksum(&p)) return FX_OK;
    uint32_t flags;
    if (p.version == 1u && p.flags <= 1u) {
        flags = p.flags | (FL_DEFAULT_HIDE_PRIME << 1);   /* v1: enabled only; new switch takes default */
    } else if (p.version == FL_PREF_VERSION && p.flags <= 3u) {
        flags = p.flags;
    } else {
        return FX_OK;
    }
    p.version = FL_PREF_VERSION;
    p.flags = flags;
    *out = p;
    *present = 1u;
    return FX_OK;
}
static void load_prefs(void) {
    g.pref_found = 0u;
    g.pref_seq = 0u;
    g.pref_slot = 0u;
    g.pref_err = 0u;
    g.pref_rc = 0u;
    g.enabled = 1u;                                /* default On */
    g.hide_prime = FL_DEFAULT_HIDE_PRIME;          /* default On */
    if (!g.files) { g.pref_err = 1u; return; }
    for (uint32_t i = 0u; i < 2u; ++i) {
        FlPref p;
        uint32_t present = 0u;
        FxResult rc = pref_read_slot(i, &p, &present);
        if (rc != FX_OK) { g.pref_err = 2u; g.pref_rc = (uint32_t)rc; continue; }
        if (!present) continue;
        if (!g.pref_found || p.sequence > g.pref_seq) {
            g.pref_found = 1u;
            g.pref_seq = p.sequence;
            g.pref_slot = i;
            g.enabled = p.flags & 1u;
            g.hide_prime = (p.flags >> 1) & 1u;
        }
    }
}
static void save_prefs(void) {
    if (!g.files) { g.pref_err = 1u; return; }
    if (g.pref_seq >= 0xfffffff0u) { g.pref_err = 3u; return; }
    uint32_t slot = g.pref_found ? (g.pref_slot ^ 1u) : 0u;
    FlPref p;
    p.magic = FL_PREF_MAGIC;
    p.version = FL_PREF_VERSION;
    p.sequence = g.pref_seq + 1u;
    p.flags = (g.enabled & 1u) | ((g.hide_prime & 1u) << 1);
    p.checksum = pref_checksum(&p);
    uint64_t h = 0u;
    FxResult rc = file_open_small(k_pref_names[slot], FX_FILE_WRITE_TRUNCATE, &h);
    if (rc != FX_OK) { g.pref_err = 4u; g.pref_rc = (uint32_t)rc; return; }
    uint32_t done = 0u;
    FxResult rw = file_write_small(h, &p, (uint32_t)sizeof(p), &done);
    FxResult rc2 = file_close_small(h);
    if (rw != FX_OK) { g.pref_err = 5u; g.pref_rc = (uint32_t)rw; return; }
    if (rc2 != FX_OK) { g.pref_err = 6u; g.pref_rc = (uint32_t)rc2; return; }
    if (done != (uint32_t)sizeof(p)) { g.pref_err = 7u; g.pref_rc = done; return; }
    FlPref back;
    uint32_t present = 0u;
    FxResult rv = pref_read_slot(slot, &back, &present);
    if (rv != FX_OK || !present || back.sequence != p.sequence || back.flags != p.flags) {
        g.pref_err = 8u;
        g.pref_rc = (uint32_t)rv;
        return;
    }
    g.pref_found = 1u;
    g.pref_seq = p.sequence;
    g.pref_slot = slot;
    g.pref_err = 0u;
    g.pref_rc = 0u;
}

/* ---- init sequence: bindings, cave page, mapping, atomic patch ------ */
static int fail(uint32_t stage, FxResult rc) {
    if (!g.err_stage) {
        g.err_stage = stage;
        g.err_rc = (uint32_t)rc;
        if (g.state) {
            g.state->err_stage = stage;
            g.state->err_rc = (uint32_t)rc;
        }
    }
    return 0;
}
static void setup(void) {
    if (!open_binding("core.memory", &g.memory)) { fail(ST_BIND_MEMORY, FX_CAPABILITY); return; }
    if (!open_binding("rtos.mappings", &g.mappings)) { fail(ST_BIND_MAPPINGS, FX_CAPABILITY); return; }
    if (!open_binding("core.machine", &g.machine)) { fail(ST_BIND_MACHINE, FX_CAPABILITY); return; }
    if (!open_binding("camera.nor.redirect", &g.nor)) { fail(ST_BIND_NOR, FX_CAPABILITY); return; }
    if (!open_binding("card.files", &g.files)) { g.files = 0u; g.pref_err = 1u; }
    load_prefs();

    FxServiceReply rep;
    zero_bytes(&rep, (uint32_t)sizeof(rep));
    FxResult rc = bind_call(g.mappings, FX_MAPPING_QUERY, 0, 0u, &rep);
    if (rc != FX_OK) { fail(ST_MAP_QUERY, rc); return; }
    if (rep.bytes != sizeof(FxMappingInfo)) { fail(ST_MAP_QUERY, FX_INTEGRITY); return; }
    FxMappingInfo info;
    copy_bytes(&info, rep.data, (uint32_t)sizeof(info));
    g.private_roots = info.private_roots ? 1u : 0u;
    if (g.private_roots && !(info.operations & (1u << FX_MAPPING_MAP_ROOT))) {
        fail(ST_MAP_QUERY, FX_CAPABILITY);
        return;
    }

    FxMemoryRequest mem;
    zero_bytes(&mem, (uint32_t)sizeof(mem));
    mem.bytes = FL_PAGE_BYTES + 4095u;
    rc = bind_call(g.memory, FX_MEMORY_ALLOCATE, &mem, (uint32_t)sizeof(mem), &rep);
    if (rc != FX_OK) { fail(ST_ALLOC, rc); return; }
    g.cave_buffer = rep.value[0];
    uint64_t raw = rep.value[1];
    g.cave_native = (raw + 4095u) & ~(uint64_t)4095u;
    if (!g.cave_buffer || !raw || g.cave_native < raw ||
        g.cave_native - raw + FL_PAGE_BYTES > mem.bytes) {
        fail(ST_ALLOC, FX_INTEGRITY);
        return;
    }
    copy_bytes((void *)(uintptr_t)g.cave_native, FL_TEMPLATE, FL_TEMPLATE_BYTES);
    FlState *st = (FlState *)(uintptr_t)(g.cave_native + FL_STATE_OFF);
    zero_bytes(st, (uint32_t)sizeof(*st));
    st->magic = FL_STATE_MAGIC;
    st->enabled = g.enabled;
    st->hide_prime = g.hide_prime;
    g.state = st;
    st->progress = ST_COPIED;

    rc = machine_instructions(g.cave_native);          /* clean data to PoU */
    if (rc != FX_OK) { fail(ST_CLEAN, rc); return; }
    st->progress = ST_CLEANED;

    rc = map_op(FX_MAPPING_TRANSLATE, g.cave_native, 0u, &rep);
    if (rc != FX_OK) { fail(ST_TRANSLATE_NATIVE, rc); return; }
    uint64_t pa = rep.value[0];
    g.attributes = (uint32_t)rep.value[1];
    if ((pa & 4095u) || !pa) { fail(ST_TRANSLATE_NATIVE, FX_INTEGRITY); return; }
    g.physical = pa;
    st->diag_attrs = g.attributes;
    st->diag_pa_lo = (uint32_t)(pa & 0xffffffffu);
    st->diag_pa_hi = (uint32_t)(pa >> 32);
    st->progress = ST_TRANSLATED;

    rc = map_op(FX_MAPPING_TRANSLATE, FL_CAVE_VA, 0u, &rep);
    if (rc == FX_IO) {
        rc = map_op(FX_MAPPING_MAP, FL_CAVE_VA, g.physical, &rep);
        if (rc != FX_OK) { fail(ST_MAP, rc); return; }
    } else if (rc == FX_OK) {
        if (rep.value[0] != g.physical || rep.value[1] != (uint64_t)FL_MAP_ATTR(g.attributes)) {
            fail(ST_TRANSLATE_ALIAS, FX_STATE);
            return;
        }
    } else {
        fail(ST_TRANSLATE_ALIAS, rc);
        return;
    }

    st->progress = ST_MAPPED;
    rc = machine_instructions(FL_CAVE_VA);             /* clean+invalidate icache at alias */
    if (rc != FX_OK) { fail(ST_ICACHE, rc); return; }
    st->progress = ST_ICACHED;

    /* AT probe: bit0 clear = mapped; translated page must equal our physical page. */
    uint64_t par = g_translate(FL_CAVE_VA, 0u, 0u, 0u, 0u, 0u, 0u, 0u);
    if ((par & 1u) || (par & UINT64_C(0x0000FFFFFFFFF000)) != g.physical) {
        fail(ST_PROBE, FX_STATE);
        return;
    }
    st->progress = ST_PROBED;

    rc = bind_call(g.nor, FX_NOR_REDIRECT_BEGIN_BATCH, 0, 0u, &rep);
    if (rc == FX_OK) st->progress = ST_NOR_BEGIN;
    if (rc != FX_OK) { fail(ST_NOR_BEGIN, rc); return; }
    for (uint32_t i = 0u; i < FL_SITE_COUNT; ++i) {
        const FlSitePatch *site = &FL_SITES[i];
        FxNorRedirectSpec spec;
        zero_bytes(&spec, (uint32_t)sizeof(spec));
        spec.resource = FX_NOR_REDIRECT_CODE;
        spec.original_pointer = site->va;
        spec.source_offset = site->source_offset;
        spec.bytes = 4u;
        copy_bytes(spec.original_sha256, site->original_sha256, 32u);
        copy_bytes(spec.replacement_sha256, site->replacement_sha256, 32u);
        rc = bind_call(g.nor, FX_NOR_REDIRECT_ADD_SPAN, &spec, (uint32_t)sizeof(spec), &rep);
        if (rc != FX_OK) { fail(ST_NOR_ADD, rc); return; }
        uint8_t feed[sizeof(FxNorRedirectFeed) + 4u];
        FxNorRedirectFeed f;
        f.offset = 0u;
        f.bytes = 4u;
        copy_bytes(feed, &f, (uint32_t)sizeof(f));
        for (uint32_t k = 0u; k < 4u; ++k)
            feed[sizeof(f) + k] = (uint8_t)((site->replacement_word >> (8u * k)) & 0xffu);
        rc = bind_call(g.nor, FX_NOR_REDIRECT_FEED, feed, (uint32_t)sizeof(feed), &rep);
        if (rc != FX_OK) { fail(ST_NOR_FEED, rc); return; }
        uint32_t tries = 0u;
        do {
            rc = bind_call(g.nor, FX_NOR_REDIRECT_VERIFY, 0, 0u, &rep);
        } while (rc == FX_BUSY && ++tries < 64u);
        if (rc != FX_OK) { fail(ST_NOR_VERIFY, rc); return; }
    }
    st->progress = ST_NOR_VERIFY;
    rc = bind_call(g.nor, FX_NOR_REDIRECT_COMMIT_BATCH, 0, 0u, &rep);
    if (rc != FX_OK) { fail(ST_NOR_COMMIT, rc); return; }
    st->progress = ST_DONE;
    g.patched = 1u;
}

/* ---- UI ------------------------------------------------------------- */
static void state_text(char *out) {
    if (g.err_stage) {
        uint32_t n = txt_put(out, 0u, 127u, "E");
        n = txt_u32(out, n, 127u, g.err_stage);
        n = txt_put(out, n, 127u, ":");
        (void)txt_u32(out, n, 127u, g.err_rc);
        return;
    }
    uint32_t n = txt_put(out, 0u, 127u, g.enabled ? "On" : "Off");
    if (g.enabled && g.state) {
        uint32_t last = g.state->last;
        if (g.state->stage == 7u && g.hide_prime) {
            n = txt_put(out, n, 127u, " prime hidden");
            return;
        }
        n = txt_put(out, n, 127u, " ");
        if (last == 0xffffffffu) n = txt_put(out, n, 127u, "non-CPU");
        else if (last == 0u) n = txt_put(out, n, 127u, "-");
        else {
            n = txt_u32(out, n, 127u, last / 10u);
            n = txt_put(out, n, 127u, ".");
            n = txt_u32(out, n, 127u, last % 10u);
            n = txt_put(out, n, 127u, "mm");
        }
        n = txt_put(out, n, 127u, " st");
        (void)txt_u32(out, n, 127u, g.state->stage);
    }
}
static void diag_text(char *out) {
    uint32_t n = txt_put(out, 0u, 127u, "A");
    n = txt_u32(out, n, 127u, g.state ? g.state->a_calls : 0u);
    n = txt_put(out, n, 127u, " B");
    n = txt_u32(out, n, 127u, g.state ? g.state->b_calls : 0u);
    n = txt_put(out, n, 127u, " C");
    n = txt_u32(out, n, 127u, g.state ? g.state->c_calls : 0u);
    n = txt_put(out, n, 127u, " H");
    n = txt_u32(out, n, 127u, g.state ? g.state->h_calls : 0u);
    n = txt_put(out, n, 127u, " X");
    n = txt_u32(out, n, 127u, g.state ? g.state->b_changes : 0u);
    if (g.pref_err) {
        n = txt_put(out, n, 127u, " PE");
        n = txt_u32(out, n, 127u, g.pref_err);
        n = txt_put(out, n, 127u, ":");
        (void)txt_u32(out, n, 127u, g.pref_rc);
    } else {
        n = txt_put(out, n, 127u, " P");
        n = txt_u32(out, n, 127u, g.pref_seq);
    }
    uint32_t cls = g.state ? g.state->lens_class : 0u;
    n = txt_put(out, n, 127u, cls == 2u ? " Lprime" : (cls == 1u ? " Lzoom" : " L-"));
    if (cls == 1u || cls == 2u) {
        n = txt_put(out, n, 127u, " ");
        n = txt_u32(out, n, 127u, g.state->min_code);
        n = txt_put(out, n, 127u, "/");
        (void)txt_u32(out, n, 127u, g.state->max_code);
    }
}
static FxResult put_control(uint32_t bit) {
    FxUiControl *c = &g_ctrl;
    ctrl_zero(c);
    c->abi = FX_UI_CONTROL_ABI;
    c->bytes = (uint32_t)sizeof(*c);
    c->flags = FX_UI_VISIBLE | FX_UI_ENABLED;
    if (bit == UI_ROOT) {
        c->id = 1u;
        c->kind = FX_UI_PAGE;
        c->flags |= FX_UI_ROOT;
        ctrl_text(c->label, "focal length display");
        return fx_native_ui_put(g_api, c);
    }
    c->parent = 1u;
    if (bit == UI_ENABLED) {
        c->id = 2u;
        c->kind = FX_UI_SWITCH;
        c->value = g.enabled;
        ctrl_text(c->label, "Focal length display");
    } else if (bit == UI_HIDE) {
        c->id = 3u;
        c->kind = FX_UI_SWITCH;
        c->value = g.hide_prime;
        ctrl_text(c->label, "Hide on prime lens");
    } else if (bit == UI_STATE) {
        c->id = 4u;
        c->kind = FX_UI_ACTION;
        ctrl_text(c->label, "State");
        state_text(c->text);
    } else {
        c->id = 5u;
        c->kind = FX_UI_ACTION;
        ctrl_text(c->label, "Diag");
        diag_text(c->text);
    }
    return fx_native_ui_put(g_api, c);
}
static void publish_pending_ui(void) {
    for (uint32_t n = 0u; n < 8u && g.ui_pending; ++n) {
        uint32_t bit;
        if (g.ui_pending & UI_ROOT) bit = UI_ROOT;
        else if (g.ui_pending & UI_ENABLED) bit = UI_ENABLED;
        else if (g.ui_pending & UI_HIDE) bit = UI_HIDE;
        else if (g.ui_pending & UI_STATE) bit = UI_STATE;
        else bit = UI_DIAG;
        FxResult r = put_control(bit);
        if (r == FX_BUSY || r == FX_STATE) return;
        if (r == FX_OK) { g.ui_pending &= ~bit; continue; }
        if (!g.ui_error) g.ui_error = (uint32_t)r;
        g.ui_pending &= ~bit;
    }
}
static void handle_event(const FxUiEvent *ev) {
    if (ev->control == 2u && ev->event == FX_INPUT_CHANGE && ev->value < 2u) {
        uint32_t v = (uint32_t)ev->value;
        if (v != g.enabled) {
            g.enabled = v;
            if (g.state) {
                g.state->enabled = v;
                __asm__ volatile("dmb ish" ::: "memory");
            }
            g.pref_dirty = 1u;
        }
        g.ui_pending |= UI_ENABLED | UI_STATE | UI_DIAG;
    } else if (ev->control == 3u && ev->event == FX_INPUT_CHANGE && ev->value < 2u) {
        uint32_t v = (uint32_t)ev->value;
        if (v != g.hide_prime) {
            g.hide_prime = v;
            if (g.state) {
                g.state->hide_prime = v;
                __asm__ volatile("dmb ish" ::: "memory");
            }
            g.pref_dirty = 1u;
        }
        g.ui_pending |= UI_HIDE | UI_STATE | UI_DIAG;
    } else if ((ev->control == 4u || ev->control == 5u) && ev->event == FX_INPUT_ACTIVATE) {
        g.ui_pending |= UI_STATE | UI_DIAG;
    }
}
static void poll_ui_events(void) {
    for (uint32_t n = 0u; n < 8u; ++n) {
        FxServiceReply reply;
        const uint64_t args[4] = { FX_UI_POLL, 0u, 0u, 0u };
        FxResult r = fx_native_request(g_api, FX_S_UI, args, 0, 0u, &reply);
        if (r == FX_EMPTY) return;
        if (r != FX_OK) return;
        if (reply.bytes != sizeof(FxUiEvent)) continue;
        FxUiEvent ev;
        copy_bytes(&ev, reply.data, (uint32_t)sizeof(ev));
        handle_event(&ev);
    }
}
static uint32_t ui_sig_now(void) {
    uint32_t h = 2166136261u;
#define MIX(v) do { h ^= (uint32_t)(v); h *= 16777619u; } while (0)
    MIX(g.enabled);
    MIX(g.hide_prime);
    MIX(g.err_stage);
    MIX(g.err_rc);
    MIX(g.pref_err);
    MIX(g.pref_seq);
    MIX(g.pref_rc);
    if (g.state) {
        MIX(g.state->last);
        MIX(g.state->stage);
        MIX(g.state->a_calls);
        MIX(g.state->b_calls);
        MIX(g.state->c_calls);
        MIX(g.state->h_calls);
        MIX(g.state->b_changes);
        MIX(g.state->lens_class);
        MIX(g.state->min_code);
        MIX(g.state->max_code);
    }
#undef MIX
    return h;
}

/* ---- owned RTOS task ------------------------------------------------ */
static void focal_task(void *arg) {
    (void)arg;
    setup();
    g.ui_sig = ui_sig_now();
    g.ui_pending = UI_ROOT | UI_ENABLED | UI_HIDE | UI_STATE | UI_DIAG;
    uint32_t refresh = DIAG_TICKS;
    for (;;) {
        if (g_stop) { (void)g_task_delay(100u); continue; }
        publish_pending_ui();
        poll_ui_events();
        if (g.pref_dirty) {
            g.pref_dirty = 0u;
            save_prefs();
            g.ui_pending |= UI_STATE | UI_DIAG;
        }
        if (refresh == 0u) {
            refresh = DIAG_TICKS;
            uint32_t sig = ui_sig_now();
            if (sig != g.ui_sig) { g.ui_sig = sig; g.ui_pending |= UI_STATE | UI_DIAG; }
        } else {
            --refresh;
        }
        (void)g_task_delay(TASK_PERIOD_TICKS);
    }
}
static FxResult notify_shutdown(void *context, uint32_t event) {
    (void)context;
    (void)event;
    g_stop = 1u;
    return FX_OK;
}
static int resolve_addr(const char *name, uintptr_t *out) {
    FxBindingInfo info;
    if (!g_api || !out) return 0;
    FxResult r = g_api->resolve(g_api->context, name, 1u, &info);
    if (r != FX_OK || info.kind != FX_BIND_FUNCTION || !info.address) return 0;
    *out = (uintptr_t)info.address;
    return 1;
}
static int same_bytes(const uint8_t *a, const uint8_t *b, uint32_t n) {
    for (uint32_t i = 0u; i < n; ++i) if (a[i] != b[i]) return 0;
    return 1;
}
static const uint8_t target_identity[32] = {
    0x68,0x91,0xed,0xd2,0x2d,0x9a,0x40,0x04,0x2e,0x47,0x18,0x48,0x0d,0x29,0x08,0x26,
    0x82,0xbb,0xd1,0x2a,0xea,0x17,0x2c,0x51,0xf4,0xf1,0x64,0xb9,0x7f,0x74,0xfe,0x08
};
int fenestra_native_entry(const FxNativeBootstrap *api, FxNativeExports *exports) {
    if (!api || api->abi != FX_RESIDENT_ABI || api->bytes < sizeof(*api) || !exports)
        return FX_CAPABILITY;
    if (!same_bytes(api->target, target_identity, 32u)) return FX_INTEGRITY;
    g_api = api;
    uintptr_t create = 0, resume = 0, delay = 0, alloc = 0, release = 0, translate = 0;
    if (!resolve_addr("rtos.task.create", &create) ||
        !resolve_addr("rtos.task.resume", &resume) ||
        !resolve_addr("rtos.task.delay", &delay) ||
        !resolve_addr("rtos.memory.allocate", &alloc) ||
        !resolve_addr("rtos.memory.release", &release) ||
        !resolve_addr("core.translation", &translate)) return FX_CAPABILITY;
    g_task_create = (int32_t (*)(const FxRtosNativeTask *))create;
    g_task_resume = (int32_t (*)(int32_t))resume;
    g_task_delay = (int32_t (*)(uint32_t))delay;
    g_alloc = (void *(*)(uint32_t, uint32_t))alloc;
    g_free = (void (*)(void *))release;
    g_translate = (uint64_t (*)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t))translate;
    void *raw = g_alloc(TASK_STACK_BYTES + 16u, 0u);
    if (!raw) return FX_BUDGET;
    uintptr_t stack = ((uintptr_t)raw + 15u) & ~(uintptr_t)15u;
    FxRtosNativeTask task = { 0u, 0u, 0u, (uintptr_t)&focal_task, 28u, 0u,
                              TASK_STACK_BYTES, stack, 1u, UINT32_MAX };
    int32_t id = g_task_create(&task);
    if (id < 1) { g_free(raw); return FX_BUDGET; }
    if (g_task_resume(id) != 0) return FX_STATE;
    exports->abi = FX_RESIDENT_ABI;
    exports->bytes = (uint32_t)sizeof(FxNativeExports);
    exports->purpose = FX_MODULE_SERVICE;
    exports->flags = 0u;
    exports->context = 0;
    exports->notify = notify_shutdown;
    return 0;
}
