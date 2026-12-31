/* Fenestra v1.0 lite companion (mapped-cave design).
 *
 * A module-owned core.memory page (8191 B allocation -> 4 KiB aligned) carries
 * the 248 B helper, 64 B threshold and two pointer slots; it is mapped
 * executable at fixed VA LITE_CAVE_VA (0x48200000) in every active RTOS mmu
 * root through rtos.mappings (same protocol as the v0.x native companion).
 * Only the four stock code sites are patched, via one atomic
 * camera.nor.redirect/v1 batch of four 4-byte DDR in-place spans.
 * State lives in a separate core.memory buffer (state_native); threshold and
 * helper dereference it through the slot at cave+0x100.
 */
#include "native_sdk.h"
#include "native_policy.h"
#include "fenestra_mapping.h"
#include "fenestra_machine.h"
#include "fenestra_nor_redirect.h"
#include "lite_patch.h"
#include "lite_config.h"

enum {
    ID = 0, OPEN_MEMORY, OPEN_MACHINE, OPEN_MAPPINGS, OPEN_TRANSLATOR, OPEN_TASKS,
    MAP_INFO, ALLOC_CAVE, ALLOC_STATE, WRITE_CAVE, PATCH_CAVE_STATE, COPY_STATE,
    CLEAN, PHYSICAL, ALIAS, MAP, ICACHE, PROBE,
    OPEN_NOR, BEGIN_BATCH, ADD_SPAN, FEED_SPAN, VERIFY_SPAN, COMMIT_BATCH,
    TRACE_OPEN_BIND, TRACE_FILE_OPEN, TRACE_FILE_WRITE, TRACE_FILE_CLOSE,
    READY
};

#define LITE_SPAN_COUNT 4u
#define LITE_VERIFY_RETRY_LIMIT 128u

static uint32_t phase, error_code, failed_phase, span_index, verify_attempts, ready;
static uint32_t private_roots, root;
static uint32_t write_state, write_inflight, write_value, requested;
static uint64_t memory, machine, mappings, translator, tasks, nor_handle;
static uint64_t cave_buffer, cave_native, state_buffer, state_native;
static uint32_t cave_offset;
static uint64_t physical, attributes;
static FxNorRedirectSpec span_spec;
static uint8_t span_data[4];
static uint8_t feed_buf[sizeof(FxNorRedirectFeed) + 4u];
static uint32_t feed_len;
static FmState initial;
#if LITE_TRACE_ENABLED
static uint64_t trace_handle, trace_file;
static char logbuf[192];
static uint32_t loglen;
#endif
static const char target[] = "6891edd22d9a40042e4718480d29082682bbd12aea172c51f4f164b97f74fe08";

static void copy_bytes(void *to0, const void *from0, uint32_t n) {
    uint8_t *to = (uint8_t *)to0;
    const uint8_t *from = (const uint8_t *)from0;
    for (uint32_t i = 0; i < n; ++i) to[i] = from[i];
}
static void zero_bytes(void *to0, uint32_t n) {
    uint8_t *to = (uint8_t *)to0;
    for (uint32_t i = 0; i < n; ++i) to[i] = 0u;
}
static void put_u32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xffu);
    p[1] = (uint8_t)((v >> 8) & 0xffu);
    p[2] = (uint8_t)((v >> 16) & 0xffu);
    p[3] = (uint8_t)((v >> 24) & 0xffu);
}
static void put_u64(uint8_t *p, uint64_t v) {
    for (uint32_t i = 0; i < 8u; ++i) p[i] = (uint8_t)((v >> (8u * i)) & 0xffu);
}
static uint8_t hex_digit(char c) {
    return (uint8_t)(c <= '9' ? c - '0' : c - 'a' + 10);
}

uint32_t fm_native_error(void) { return error_code; }
uint32_t fm_native_phase(void) { return error_code ? failed_phase : phase; }
uint64_t fm_native_observation(void) { return 0u; }

static void fail(uint32_t code) {
    if (!error_code) {
        error_code = code;
        failed_phase = phase;
    }
    phase = READY;
}

#if LITE_TRACE_ENABLED
static void put_str(const char *s) {
    while (*s && loglen + 1u < (uint32_t)sizeof(logbuf)) logbuf[loglen++] = *s++;
}
static void put_hex32(uint64_t v) {
    const char h[] = "0123456789abcdef";
    for (uint32_t i = 0; i < 8u; ++i) logbuf[loglen++] = h[(v >> (28u - 4u * i)) & 15u];
}
static void put_hex64(uint64_t v) {
    const char h[] = "0123456789abcdef";
    for (uint32_t i = 0; i < 16u; ++i) logbuf[loglen++] = h[(v >> (60u - 4u * i)) & 15u];
}
static void build_trace(void) {
    loglen = 0u;
    put_str("MFLITE03 e="); put_hex32(error_code);
    put_str(" ep="); put_hex32(failed_phase);
    put_str(" si="); put_hex32(span_index);
    put_str(" vf="); put_hex32(verify_attempts);
    put_str(" sv="); put_hex64(state_native);
    put_str(" cv="); put_hex64(cave_native);
    put_str(" cb="); put_hex64(cave_buffer);
    put_str("\n");
}
static void begin_trace(void) {
    if (phase == READY && !error_code) {
#if defined(LITE_TRACE_ALWAYS)
        build_trace();
        phase = TRACE_OPEN_BIND;
#else
        return;
#endif
        return;
    }
    build_trace();
    phase = TRACE_OPEN_BIND;
}
#else
static void begin_trace(void) { }
#endif

static void prepare_span(uint32_t index) {
    const LiteSitePatch *site = &LITE_SITES[index];
    zero_bytes(&span_spec, (uint32_t)sizeof(span_spec));
    span_spec.caller = 0u;
    span_spec.resource = FX_NOR_REDIRECT_CODE;
    span_spec.original_pointer = site->va;
    span_spec.source_offset = site->source_offset;
    span_spec.bytes = 4u;
    copy_bytes(span_spec.original_sha256, site->original_sha256, 32u);
    copy_bytes(span_spec.replacement_sha256, site->replacement_sha256, 32u);
    put_u32(span_data, site->replacement_word);
    {
        FxNorRedirectFeed f = {0u, 4u};
        copy_bytes(feed_buf, &f, (uint32_t)sizeof(f));
        copy_bytes(feed_buf + sizeof(f), span_data, 4u);
        feed_len = (uint32_t)sizeof(f) + 4u;
    }
}

static void init_state_template(void) {
    zero_bytes(&initial, (uint32_t)sizeof(initial));
    initial.magic = FM_MAGIC;
    initial.code_base = LITE_CAVE_VA;
    initial.prepared = 1u;
    initial.installed = 1u;
    initial.enabled = 1u;
    initial.error = 0u;
}

void fm_native_request(uint32_t enable) {
    if (phase == READY && ready) {
        error_code = 0u;
        write_value = enable ? 1u : 0u;
        write_state = 1u;
    }
}

static FxResult mapping_call(FxSdkClient *c, const FxServiceModule *a, uint32_t op, uint64_t address) {
    FxMappingRootRequest r;
    zero_bytes(&r, (uint32_t)sizeof(r));
    r.mapping.address = address;
    r.root = root;
    if (op == FX_MAPPING_MAP) {
        r.mapping.physical = physical;
        r.mapping.bytes = LITE_CAVE_PAGE_BYTES;
        r.mapping.attributes = (uint32_t)attributes | 3u;
    }
    return fx_sdk_platform(c, a, FX_BIND_CALL, mappings,
                           private_roots ? (op == FX_MAPPING_MAP ? FX_MAPPING_MAP_ROOT : FX_MAPPING_TRANSLATE_ROOT) : op,
                           0u, &r, private_roots ? (uint32_t)sizeof(r) : (uint32_t)sizeof(r.mapping));
}

static FxResult probe_call(FxSdkClient *c, const FxServiceModule *a, uint64_t address) {
    uint64_t args[8] = {address, 0u, 0u, 0u, 0u, 0u, 0u, 0u};
    return fx_sdk_platform(c, a, FX_BIND_CALL, translator, 0u, 0u, args, (uint32_t)sizeof(args));
}

static FxResult machine_instructions(FxSdkClient *c, const FxServiceModule *a, uint64_t address) {
    FxMachineRequest r;
    r.address = address;
    r.value = 0u;
    r.bytes = LITE_CAVE_PAGE_BYTES;
    r.reserved = 0u;
    return fx_sdk_platform(c, a, FX_BIND_CALL, machine, FX_MACHINE_INSTRUCTIONS, 0u, &r, (uint32_t)sizeof(r));
}

static FxResult issue_init(FxSdkClient *c, const FxServiceModule *a) {
    switch (phase) {
    case ID:
        return fx_sdk_platform(c, a, FX_BIND_INFO, 0u, 0u, 0u, 0, 0u);
    case OPEN_MEMORY:
        return fx_sdk_open(c, a, "core.memory", 1u);
    case OPEN_MACHINE:
        return fx_sdk_open(c, a, "core.machine", 1u);
    case OPEN_MAPPINGS:
        return fx_sdk_open(c, a, "rtos.mappings", 1u);
    case OPEN_TRANSLATOR:
        return fx_sdk_open(c, a, "core.translation", 1u);
    case OPEN_TASKS:
        return fx_sdk_open(c, a, "core.tasks", 1u);
    case MAP_INFO:
        return fx_sdk_platform(c, a, FX_BIND_CALL, mappings, FX_MAPPING_QUERY, 0u, 0, 0u);
    case ALLOC_CAVE:
        return fx_sdk_memory_allocate(c, a, memory, LITE_CAVE_PAGE_BYTES + 4095u, 1u);
    case ALLOC_STATE:
        return fx_sdk_memory_allocate(c, a, memory, (uint32_t)sizeof(initial), 1u);
    case WRITE_CAVE:
        return fx_sdk_memory_module(c, a, memory, cave_buffer, cave_offset,
                                    (void *)(uintptr_t)&LITE_CAVE_TEMPLATE[0], LITE_CAVE_BYTES, 0u);
    case PATCH_CAVE_STATE: {
        uint8_t payload[sizeof(FxMemoryRequest) + 8u];
        FxMemoryRequest req;
        req.handle = cave_buffer;
        req.bytes = 8u;
        req.offset = cave_offset + 0x100u;
        copy_bytes(payload, &req, (uint32_t)sizeof(req));
        put_u64(payload + sizeof(req), state_native);
        return fx_sdk_platform(c, a, FX_BIND_CALL, memory, FX_MEMORY_WRITE, 0u,
                               payload, (uint32_t)sizeof(payload));
    }
    case COPY_STATE:
        return fx_sdk_memory_module(c, a, memory, state_buffer, 0u, &initial,
                                    (uint32_t)sizeof(initial), 0u);
    case CLEAN:
        return machine_instructions(c, a, cave_native);
    case PHYSICAL:
        return mapping_call(c, a, FX_MAPPING_TRANSLATE, cave_native);
    case ALIAS:
        return mapping_call(c, a, FX_MAPPING_TRANSLATE, LITE_CAVE_VA);
    case MAP:
        return mapping_call(c, a, FX_MAPPING_MAP, LITE_CAVE_VA);
    case ICACHE:
        return machine_instructions(c, a, LITE_CAVE_VA);
    case PROBE:
        return probe_call(c, a, LITE_CAVE_VA);
    case OPEN_NOR:
        return fx_sdk_open(c, a, "camera.nor.redirect", 1u);
    case BEGIN_BATCH:
        return fx_sdk_platform(c, a, FX_BIND_CALL, nor_handle, FX_NOR_REDIRECT_BEGIN_BATCH, 0u, 0, 0u);
    case ADD_SPAN:
        return fx_sdk_platform(c, a, FX_BIND_CALL, nor_handle, FX_NOR_REDIRECT_ADD_SPAN, 0u,
                               &span_spec, (uint32_t)sizeof(span_spec));
    case FEED_SPAN:
        return fx_sdk_platform(c, a, FX_BIND_CALL, nor_handle, FX_NOR_REDIRECT_FEED, 0u,
                               feed_buf, feed_len);
    case VERIFY_SPAN:
        return fx_sdk_platform(c, a, FX_BIND_CALL, nor_handle, FX_NOR_REDIRECT_VERIFY, 0u, 0, 0u);
    case COMMIT_BATCH:
        return fx_sdk_platform(c, a, FX_BIND_CALL, nor_handle, FX_NOR_REDIRECT_COMMIT_BATCH, 0u, 0, 0u);
#if LITE_TRACE_ENABLED
    case TRACE_OPEN_BIND:
        return fx_sdk_open(c, a, "card.files", 1u);
    case TRACE_FILE_OPEN: {
        FxFilePathRequest f;
        zero_bytes(&f, (uint32_t)sizeof(f));
        f.mode = FX_FILE_WRITE_TRUNCATE;
        {
            const char *name = "MFLITE03.LOG";
            for (uint32_t i = 0; name[i]; ++i) f.name[i] = name[i];
        }
        return fx_sdk_platform(c, a, FX_BIND_CALL, trace_handle, FX_FILE_OPEN_EXT, 0u, &f, (uint32_t)sizeof(f));
    }
    case TRACE_FILE_WRITE: {
        FxFileModuleRequest w;
        w.handle = trace_file;
        w.address = (uint64_t)(uintptr_t)logbuf;
        w.bytes = loglen;
        w.reserved = 0u;
        return fx_sdk_platform(c, a, FX_BIND_CALL, trace_handle, FX_FILE_WRITE_MODULE, 0u, &w, (uint32_t)sizeof(w));
    }
    case TRACE_FILE_CLOSE: {
        FxFileRequest cf;
        zero_bytes(&cf, (uint32_t)sizeof(cf));
        cf.handle = trace_file;
        return fx_sdk_platform(c, a, FX_BIND_CALL, trace_handle, FX_FILE_CLOSE, 0u, &cf, (uint32_t)sizeof(cf));
    }
#endif
    default:
        return FX_OK;
    }
}

static void consume_init(const FxServiceReply *r) {
    switch (phase) {
    case ID: {
        FxResult bad = FX_OK;
        for (uint32_t i = 0u; i < 32u; ++i) {
            const uint8_t *v = (const uint8_t *)(const void *)r->value;
            uint8_t want = (uint8_t)((hex_digit(target[2u * i]) << 4) | hex_digit(target[2u * i + 1u]));
            if (v[i] != want) bad = FX_INTEGRITY;
        }
        if (bad != FX_OK) { fail((uint32_t)bad); return; }
        phase = OPEN_MEMORY;
        break;
    }
    case OPEN_MEMORY:
        memory = r->value[0];
        phase = OPEN_MACHINE;
        break;
    case OPEN_MACHINE:
        machine = r->value[0];
        phase = OPEN_MAPPINGS;
        break;
    case OPEN_MAPPINGS:
        mappings = r->value[0];
        phase = OPEN_TRANSLATOR;
        break;
    case OPEN_TRANSLATOR:
        translator = r->value[0];
        phase = OPEN_TASKS;
        break;
    case OPEN_TASKS:
        tasks = r->value[0];
        phase = MAP_INFO;
        break;
    case MAP_INFO: {
        FxMappingInfo info;
        if (r->bytes != sizeof(info)) { fail(FX_INTEGRITY); break; }
        copy_bytes(&info, r->data, (uint32_t)sizeof(info));
        private_roots = info.private_roots ? 1u : 0u;
        if (private_roots && !(info.operations & (1u << FX_MAPPING_MAP_ROOT))) { fail(FX_CAPABILITY); break; }
        phase = ALLOC_CAVE;
        break;
    }
    case ALLOC_CAVE:
        cave_buffer = r->value[0];
        cave_native = (r->value[1] + 4095u) & ~UINT64_C(4095);
        cave_offset = (uint32_t)(cave_native - r->value[1]);
        phase = ALLOC_STATE;
        break;
    case ALLOC_STATE:
        state_buffer = r->value[0];
        state_native = r->value[1];
        init_state_template();
        phase = WRITE_CAVE;
        break;
    case WRITE_CAVE:
        phase = PATCH_CAVE_STATE;
        break;
    case PATCH_CAVE_STATE:
        phase = COPY_STATE;
        break;
    case COPY_STATE:
        phase = CLEAN;
        break;
    case CLEAN:
        phase = PHYSICAL;
        break;
    case PHYSICAL:
        physical = r->value[0];
        attributes = r->value[1];
        if (physical & 4095u) { fail(FX_INTEGRITY); break; }
        phase = ALIAS;
        break;
    case ALIAS:
        if (r->result == FX_IO) { phase = MAP; break; }
        if (r->value[0] != physical || r->value[1] != (attributes | 3u)) { fail(FX_INTEGRITY); break; }
        phase = ICACHE;
        break;
    case MAP:
        phase = ICACHE;
        break;
    case ICACHE:
        phase = PROBE;
        break;
    case PROBE:
        if (r->value[0] & 1u) { fail(FX_STATE); break; }
        phase = OPEN_NOR;
        break;
    case OPEN_NOR:
        nor_handle = r->value[0];
        phase = BEGIN_BATCH;
        break;
    case BEGIN_BATCH:
        span_index = 0u;
        prepare_span(0u);
        phase = ADD_SPAN;
        break;
    case ADD_SPAN:
        phase = FEED_SPAN;
        break;
    case FEED_SPAN:
        verify_attempts = 0u;
        phase = VERIFY_SPAN;
        break;
    case VERIFY_SPAN:
        ++span_index;
        if (span_index < LITE_SPAN_COUNT) {
            prepare_span(span_index);
            phase = ADD_SPAN;
        } else {
            phase = COMMIT_BATCH;
        }
        break;
    case COMMIT_BATCH:
        ready = 1u;
        requested = 1u;
        phase = READY;
        begin_trace();
        break;
#if LITE_TRACE_ENABLED
    case TRACE_OPEN_BIND:
        trace_handle = r->value[0];
        phase = TRACE_FILE_OPEN;
        break;
    case TRACE_FILE_OPEN:
        trace_file = r->value[0];
        phase = TRACE_FILE_WRITE;
        break;
    case TRACE_FILE_WRITE:
        phase = TRACE_FILE_CLOSE;
        break;
    case TRACE_FILE_CLOSE:
        phase = READY;
        break;
#endif
    default:
        phase = READY;
        break;
    }
}

static FxResult issue_ready_write(FxSdkClient *c, const FxServiceModule *a) {
    uint8_t payload[sizeof(FxMemoryRequest) + 4u];
    FxMemoryRequest req;
    req.handle = state_buffer;
    req.bytes = 4u;
    req.offset = 24u;
    copy_bytes(payload, &req, (uint32_t)sizeof(req));
    put_u32(payload + sizeof(req), write_value);
    return fx_sdk_platform(c, a, FX_BIND_CALL, memory, FX_MEMORY_WRITE, 0u,
                           payload, (uint32_t)sizeof(payload));
}

int fm_native_step(FxSdkClient *c, const FxServiceModule *a) {
    if (phase == READY) {
        if (write_inflight) {
            FxServiceReply r;
            FxResult st = fx_sdk_take(c, a, &r);
            if (st == FX_BUSY) return 1;
            write_inflight = 0u;
            if (st != FX_OK) {
                write_state = 0u;
                error_code = (uint32_t)st;
                failed_phase = READY;
                return 0;
            }
            if (r.result == FX_BUSY) {
                write_state = 1u;
                return 1;
            }
            write_state = 0u;
            if (r.result == FX_OK) requested = write_value;
            else { error_code = r.result; failed_phase = READY; }
            return 0;
        }
        if (write_state && !c->pending) {
            FxResult w = issue_ready_write(c, a);
            if (w != FX_OK) {
                write_state = 0u;
                error_code = (uint32_t)w;
                failed_phase = READY;
                return 0;
            }
            write_inflight = 1u;
            return 1;
        }
        return 0;
    }
    if (c->pending) {
        FxServiceReply r;
        FxResult st = fx_sdk_take(c, a, &r);
        if (st == FX_BUSY) return 1;
        if (st != FX_OK) {
            c->pending = 0u;
            fail((uint32_t)st);
            begin_trace();
            if (phase == READY) return 0;
        } else {
#if LITE_TRACE_ENABLED
            uint32_t tracing = (phase == TRACE_OPEN_BIND || phase == TRACE_FILE_OPEN ||
                                phase == TRACE_FILE_WRITE || phase == TRACE_FILE_CLOSE);
#else
            uint32_t tracing = 0u;
#endif
            if (tracing && r.result != FX_OK) {
                phase = READY;
                return 0;
            }
            if (!tracing && phase == VERIFY_SPAN && r.result == FX_BUSY) {
                if (++verify_attempts < LITE_VERIFY_RETRY_LIMIT) return 1;
                fail(FX_BUSY);
                begin_trace();
                if (phase == READY) return 0;
            } else if (!tracing && phase == ALIAS && r.result == FX_IO) {
                phase = MAP;
            } else if (!tracing && r.result != FX_OK) {
                fail(r.result);
                begin_trace();
                if (phase == READY) return 0;
            } else {
                consume_init(&r);
                if (phase == READY) {
                    if (error_code) begin_trace();
                    if (phase == READY) return 0;
                }
            }
        }
    }
    {
        FxResult res = issue_init(c, a);
        if (res != FX_OK) {
            fail((uint32_t)res);
            return 0;
        }
    }
    return 1;
}

FxResult fm_native_snapshot(FxSdkClient *c, const FxServiceModule *a, FmState *to) {
    if (phase != READY || error_code || !ready) return FX_STATE;
    return fx_sdk_memory_module(c, a, memory, state_buffer, 0u, to, (uint32_t)sizeof(*to), 1u);
}

FxResult fm_native_menu_refresh(FxSdkClient *c, const FxServiceModule *a) {
    if (phase != READY || !ready) return FX_STATE;
    {
        FxMemoryRequest req;
        req.handle = state_buffer;
        req.bytes = 4u;
        req.offset = 0u;
        return fx_sdk_platform(c, a, FX_BIND_CALL, memory, FX_MEMORY_READ, 0u,
                               &req, (uint32_t)sizeof(req));
    }
}
