#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include "fenestra_sdk.h"
#include "fenestra_machine.h"
#include "fenestra_mapping.h"
#include "fenestra_schedule.h"
#include "native_sdk.h"
#include "native_blob.h"

static FxServiceExchange exchange;
static FxServiceModule api;
static FxSdkClient client;
static int prepares, retry_sleeps, sleep_ticks_seen, memory_allocations, mapped_pages, declares, apply_ops;
static int always_mismatch;
static uint64_t state_handle_addr, physical_base = 0x80000000ull;
static uint32_t mapped_root[3][64];
static int failures;
#define CHECK(x) do { if (!(x)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); ++failures; } } while (0)

static int hexval(char c) { return c <= '9' ? c - '0' : c - 'a' + 10; }

static void zero_reply(FxServiceReply *r, uint32_t seq) {
    memset(r, 0, sizeof(*r));
    r->sequence = seq;
    r->result = FX_OK;
}

static void simulate(const FxServiceRequest *q, FxServiceReply *r) {
    zero_reply(r, q->sequence);
    if (q->operation == FX_S_PLATFORM) {
        switch (q->arg[0]) {
        case FX_BIND_INFO: {
            const char *t = "6891edd22d9a40042e4718480d29082682bbd12aea172c51f4f164b97f74fe08";
            uint8_t *dst = (uint8_t *)r->value;
            for (int i = 0; i < 32; ++i) dst[i] = (uint8_t)((hexval(t[2*i]) << 4) | hexval(t[2*i+1]));
            break;
        }
        case FX_BIND_OPEN: {
            char name[65]; memcpy(name, q->data, 64); name[64] = 0;
            if (!strcmp(name, "core.memory")) r->value[0] = 0x11;
            else if (!strcmp(name, "core.machine")) r->value[0] = 0x12;
            else if (!strcmp(name, "rtos.mappings")) r->value[0] = 0x13;
            else if (!strcmp(name, "core.translation")) r->value[0] = 0x14;
            else if (!strcmp(name, "core.tasks")) r->value[0] = 0x15;
            else if (!strcmp(name, "mf.confirm.control")) r->value[0] = 0x16;
            else if (!strcmp(name, "core.schedule")) r->value[0] = 0x17;
            else r->result = FX_EMPTY;
            break;
        }
        case FX_BIND_DECLARE: {
            FxBindingInfo b; memcpy(&b, q->data, sizeof(b));
            CHECK(!strcmp(b.name, "mf.confirm.control"));
            CHECK(b.kind == FX_BIND_FUNCTION && b.abi == FX_CALL_U64_8 && b.version == 1u);
            CHECK(b.flags == FX_BIND_ESCAPE && b.capabilities == FX_SDK_NATIVE);
            CHECK(b.address == 0x0c00000000ull);
            ++declares;
            break;
        }
        case FX_BIND_CALL: {
            uint64_t handle = q->arg[1], sub = q->arg[2];
            if (handle == 0x11) {
                if (sub == FX_MEMORY_ALLOCATE) {
                    ++memory_allocations;
                    FxMemoryRequest mr; memcpy(&mr, q->data, sizeof(mr));
                    r->value[0] = 0x100u + (uint64_t)memory_allocations;
                    r->value[1] = physical_base + (uint64_t)(memory_allocations - 1) * 0x10000ull;
                    if (memory_allocations == 2) state_handle_addr = r->value[1];
                    printf("mem alloc bytes=%u handle=%llx addr=%llx\n", mr.bytes,
                           (unsigned long long)r->value[0], (unsigned long long)r->value[1]);
                } else if (sub == FX_MEMORY_WRITE) {
                    uint64_t ptr; memcpy(&ptr, q->data + sizeof(FxMemoryRequest), 8);
                    FxMemoryRequest mr; memcpy(&mr, q->data, sizeof(mr));
                    CHECK(mr.handle == 0x101u && mr.offset == 256u && mr.bytes == 8u);
                    CHECK(ptr == state_handle_addr);
                } else if (sub == FX_MEMORY_FROM_MODULE) {
                    FxModuleMemoryRequest mr; memcpy(&mr, q->data, sizeof(mr));
                    if (mr.bytes == FM_CODE_BYTES) {
                        CHECK(mr.handle == 0x101u && mr.offset == 0u);
                        CHECK(memcmp((const void *)(uintptr_t)mr.module_address, fm_native_blob, FM_CODE_BYTES) == 0);
                    } else {
                        CHECK(mr.handle == 0x102u && mr.offset == 0u && mr.bytes == sizeof(FmState));
                    }
                } else {
                    r->result = FX_ARGUMENT;
                }
            } else if (handle == 0x12) {
                CHECK(sub == FX_MACHINE_INSTRUCTIONS);
            } else if (handle == 0x13) {
                if (sub == FX_MAPPING_QUERY) {
                    FxMappingInfo info = {0};
                    info.abi = 1; info.bytes = sizeof(info);
                    info.operations = (1u << FX_MAPPING_MAP_ROOT) | (1u << FX_MAPPING_TRANSLATE_ROOT);
                    info.private_roots = 1;
                    memcpy(r->data, &info, sizeof(info)); r->bytes = sizeof(info);
                } else if (sub == FX_MAPPING_TRANSLATE_ROOT) {
                    FxMappingRootRequest m; memcpy(&m, q->data, sizeof(m));
                    CHECK(m.root <= 2u);
                    if (m.mapping.address >= 0xc00000000ull) {
                        uint32_t page = (uint32_t)((m.mapping.address - 0xc00000000ull) >> 12);
                        if (mapped_root[m.root][page]) {
                            r->value[0] = mapped_root[m.root][page];
                            r->value[1] = 0x703u;
                        } else {
                            r->result = FX_IO;
                        }
                    } else {
                        r->value[0] = m.mapping.address;
                        r->value[1] = 0x700u;
                    }
                } else if (sub == FX_MAPPING_MAP_ROOT) {
                    FxMappingRootRequest m; memcpy(&m, q->data, sizeof(m));
                    CHECK(m.root <= 2u);
                    CHECK(m.mapping.bytes == 4096u && m.mapping.address >= 0xc00000000ull);
                    CHECK((m.mapping.physical & 4095u) == 0);
                    CHECK(m.mapping.attributes == (0x700u | 3u));
                    uint32_t page = (uint32_t)((m.mapping.address - 0xc00000000ull) >> 12);
                    CHECK(page < 64u && !mapped_root[m.root][page]);
                    mapped_root[m.root][page] = (uint32_t)m.mapping.physical;
                    ++mapped_pages;
                } else r->result = FX_ARGUMENT;
            } else if (handle == 0x14) {
                CHECK(q->bytes == 64u);
                r->value[0] = 0;
            } else if (handle == 0x16) {
                CHECK(q->bytes == 64u);
                uint64_t args[8]; memcpy(args, q->data, 64);
                if (args[0] == 0u) {
                    ++prepares;
                    r->value[0] = always_mismatch ? 11u : (prepares <= 2 ? 11u : 0u);
                } else if (args[0] == 1u || args[0] == 2u) {
                    apply_ops = (int)args[0];
                    r->value[0] = 0u;
                } else if (args[0] == 3u) {
                    r->value[0] = (4ull << 32) | 1ull;
                } else r->value[0] = 0u;
            } else if (handle == 0x17) {
                CHECK(sub == FX_SCHEDULE_WAIT);
                FxScheduleWait w; memcpy(&w, q->data, sizeof(w));
                if (!w.observed) {
                    CHECK(w.timeout_ticks == 0u);
                    r->value[0] = 0x5001;
                } else {
                    CHECK(w.observed == 0x5001);
                    CHECK(w.timeout_ticks == 50u);
                    ++retry_sleeps; sleep_ticks_seen = (int)w.timeout_ticks;
                    r->value[0] = 0x5002;
                }
            } else {
                r->result = FX_ARGUMENT;
            }
            break;
        }
        default: r->result = FX_ARGUMENT; break;
        }
    } else r->result = FX_ARGUMENT;
}

int main(int argc, char **argv) {
    always_mismatch = argc > 1;
    memset(&api, 0, sizeof(api));
    api.service_abi = FX_SERVICE_ABI;
    api.generation = 1;
    api.exchange = &exchange;
    memset(&exchange, 0, sizeof(exchange));
    memset(&client, 0, sizeof(client));
    int steps = 0;
    while (fm_native_step(&client, &api)) {
        if (++steps > 20000) { printf("FAIL: step runaway\n"); return 2; }
        if (!client.pending || exchange.request.sequence != client.pending) { printf("FAIL: request/pending mismatch\n"); return 2; }
        simulate(&exchange.request, &exchange.reply);
    }
    printf("steps=%d prepares=%d retry_sleeps=%d sleep_ticks=%d mapped_pages=%d allocs=%d declares=%d error=%u observation=%llx\n",
           steps, prepares, retry_sleeps, sleep_ticks_seen, mapped_pages, memory_allocations, declares,
           fm_native_error(), (unsigned long long)fm_native_observation());
    if (always_mismatch) {
        CHECK(prepares == 61 && retry_sleeps == 60 && sleep_ticks_seen == 50);
        CHECK(fm_native_error() == 11u);
        CHECK(fm_native_observation() == 0u);
        CHECK(apply_ops == 0);
        printf(failures ? "RESULT FAIL %d\n" : "RESULT PASS_BOUNDED_FAIL\n", failures);
        return failures ? 1 : 0;
    }
    CHECK(prepares == 3 && retry_sleeps == 2 && sleep_ticks_seen == 50);
    CHECK(memory_allocations == 2);
    CHECK(mapped_pages == 14 * 3);
    CHECK(declares == 1);
    CHECK(fm_native_error() == 0u);
    CHECK(fm_native_observation() == ((4ull << 32) | 1ull));
    CHECK(apply_ops == 1);
    fm_native_request(0u);
    int guard = 0;
    while (fm_native_step(&client, &api)) {
        if (++guard > 100) { printf("FAIL: toggle runaway\n"); return 2; }
        simulate(&exchange.request, &exchange.reply);
    }
    CHECK(apply_ops == 2);
    CHECK(fm_native_error() == 0u);
    printf(failures ? "RESULT FAIL %d\n" : "RESULT PASS\n", failures);
    return failures ? 1 : 0;
}
