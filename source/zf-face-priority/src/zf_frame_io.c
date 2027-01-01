/* SPDX-License-Identifier: GPL-3.0-only
 * zf_frame_io.c - device-side DISP-UNIT1 snapshot reader + cache invalidate.
 */
#include "zf_frame_io.h"

#include <stddef.h>
#include <string.h>

#include "fenestra_platform.h"
#include "fenestra_translation.h"
#include "zf_bridge.h"

typedef uint64_t (*zf_translate_fn)(uint64_t address, uint64_t access);

static const FxNativeBootstrap *g_io_api;
static zf_translate_fn g_translate_fn;
static uint64_t g_machine_token;
static uint32_t g_cache_line;
static int g_machine_ready;
static int g_io_last_error;

#define ZF_IO_PA_MASK UINT64_C(0x0000FFFFFFFFF000)

static int translate_nonfault_pa(uint64_t va, uint64_t *pa_out)
{
    uint64_t par;
    if (!g_translate_fn) {
        return 0;
    }
    par = g_translate_fn(va, (uint64_t)FX_TRANSLATE_EL1_READ);
    if ((par & 1u) != 0u) {
        return 0;
    }
    if (pa_out) {
        *pa_out = par & ZF_IO_PA_MASK;
    }
    return 1;
}

/* Verify both ends of a plane translate in the module's EL1 context to the
 * expected DRAM physical pages (0x0E bus alias -> phys = bus - 0x400000000;
 * 0x0A identity form -> phys = bus). Protects the worker from a bad VA. */
static int plane_va_mapped(uint64_t bus, uint32_t bytes)
{
    uint64_t pa0 = 0u;
    uint64_t pa1 = 0u;

    if (bytes == 0u || !translate_nonfault_pa(bus, &pa0) ||
        !translate_nonfault_pa(bus + (uint64_t)bytes - 1u, &pa1)) {
        return 0;
    }
    return zf_bridge_translated_page_ok(bus, pa0) &&
           zf_bridge_translated_page_ok(bus + (uint64_t)bytes - 1u, pa1);
}

static void io_zero(void *dst, size_t n)
{
    uint8_t *p = (uint8_t *)dst;
    size_t i;
    for (i = 0u; i < n; ++i) {
        p[i] = 0u;
    }
}

/* fx_native_request() takes a try-lock in the resident dispatcher; a short
 * bounded retry avoids turning a UI-task request collision into a skipped
 * frame / dropped mailbox tick. */
static FxResult native_platform_request(const uint64_t args[4], const void *data,
                                        uint32_t bytes, FxServiceReply *rep)
{
    FxResult r = FX_BUSY;
    uint32_t tries;

    for (tries = 0u; tries < 8u; ++tries) {
        io_zero(rep, sizeof(*rep));
        r = fx_native_request(g_io_api, FX_S_PLATFORM, args, data, bytes, rep);
        if (r != FX_BUSY) {
            return r;
        }
    }
    return r;
}

static FxResult machine_read(uint64_t address, uint32_t *out)
{
    FxMachineRequest req;
    FxServiceReply rep;
    const uint64_t args[4] = {FX_BIND_CALL, g_machine_token, FX_MACHINE_READ, 0u};
    FxResult r;

    if (!g_machine_ready || !out) {
        return FX_STATE;
    }
    io_zero(&req, sizeof(req));
    req.address = address;
    req.bytes = 4u;
    r = native_platform_request(args, &req, (uint32_t)sizeof(req), &rep);
    if (r != FX_OK) {
        g_io_last_error = (int)r;
        return r;
    }
    *out = (uint32_t)rep.value[0];
    return FX_OK;
}

static FxResult machine_invalidate(uint64_t address, uint32_t bytes)
{
    FxMachineRequest req;
    FxServiceReply rep;
    const uint64_t args[4] = {FX_BIND_CALL, g_machine_token, FX_MACHINE_INVALIDATE, 0u};
    FxResult r;

    if (!g_machine_ready) {
        return FX_STATE;
    }
    io_zero(&req, sizeof(req));
    req.address = address;
    req.bytes = bytes;
    r = native_platform_request(args, &req, (uint32_t)sizeof(req), &rep);
    if (r != FX_OK) {
        g_io_last_error = (int)r;
    }
    return r;
}

int zf_frame_io_open(const FxNativeBootstrap *api)
{
    char name[64];
    FxServiceReply rep;
    FxMachineInfo info;
    uint64_t args[4];
    FxResult r;

    if (!api) {
        return 0;
    }
    g_io_api = api;
    if (g_machine_ready) {
        return 1;
    }
    if (!g_translate_fn) {
        FxBindingInfo tinfo;
        io_zero(&tinfo, sizeof(tinfo));
        r = api->resolve(api->context, "core.translation", 1u, &tinfo);
        if (r != FX_OK || tinfo.kind != FX_BIND_FUNCTION ||
            tinfo.abi != FX_CALL_U64_8 || tinfo.address == 0u) {
            g_io_last_error = -104;
            return 0;
        }
        g_translate_fn = (zf_translate_fn)(uintptr_t)tinfo.address;
    }
    /* DISP-UNIT1 must be identity-mapped in the module's EL1 context before
     * any register read (preflight verified it in the debug-task context). */
    {
        uint64_t pa = 0u;
        if (!translate_nonfault_pa(ZF_DISP_BASE, &pa) ||
            pa != (ZF_DISP_BASE & ZF_IO_PA_MASK)) {
            g_io_last_error = -105;
            return 0;
        }
    }
    if (g_machine_token == 0u) {
        io_zero(name, sizeof(name));
        memcpy(name, "core.machine", 12u);
        args[0] = FX_BIND_OPEN;
        args[1] = 0u;
        args[2] = 0u;
        args[3] = 0u;
        r = native_platform_request(args, name, (uint32_t)sizeof(name), &rep);
        if (r != FX_OK || rep.value[0] == 0u) {
            g_io_last_error = (r == FX_OK) ? -100 : (int)r;
            return 0;
        }
        g_machine_token = rep.value[0];
    }
    args[0] = FX_BIND_CALL;
    args[1] = g_machine_token;
    args[2] = FX_MACHINE_QUERY;
    args[3] = 0u;
    r = native_platform_request(args, NULL, 0u, &rep);
    if (r != FX_OK || rep.bytes < sizeof(info)) {
        g_io_last_error = (r == FX_OK) ? -101 : (int)r;
        return 0;
    }
    io_zero(&info, sizeof(info));
    memcpy(&info, rep.data, sizeof(info));
    /* rep.value[1] = scalar ops mask (bit1 READ), rep.value[2] = cache mask
     * (bit5 INVALIDATE); data_line is CTR_EL0-derived. */
    if ((rep.value[1] & 2u) == 0u || (rep.value[2] & 0x20u) == 0u ||
        info.data_line < 32u || info.data_line > 256u ||
        (info.data_line & (info.data_line - 1u)) != 0u) {
        g_io_last_error = -102;
        return 0;
    }
    g_cache_line = info.data_line;
    g_machine_ready = 1;
    g_io_last_error = 0;
    return 1;
}

static int read_snapshot(zf_disp_frame_snapshot_t *out)
{
    uint32_t v;

    if (!out) {
        return 0;
    }
    io_zero(out, sizeof(*out));
    if (machine_read(ZF_DISP_BASE + ZF_DISP_OFF_FORMAT, &out->format_raw) != FX_OK) return 0;
    if (machine_read(ZF_DISP_BASE + ZF_DISP_OFF_CTRL, &out->ctrl_raw) != FX_OK) return 0;
    if (machine_read(ZF_DISP_BASE + ZF_DISP_OFF_SIZE, &out->size_raw) != FX_OK) return 0;
    if (machine_read(ZF_DISP_BASE + ZF_DISP_OFF_Y_LO, &out->y_lo) != FX_OK) return 0;
    if (machine_read(ZF_DISP_BASE + ZF_DISP_OFF_Y_HI, &out->y_hi) != FX_OK) return 0;
    if (machine_read(ZF_DISP_BASE + ZF_DISP_OFF_C_LO, &out->c_lo) != FX_OK) return 0;
    if (machine_read(ZF_DISP_BASE + ZF_DISP_OFF_C_HI, &out->c_hi) != FX_OK) return 0;
    if (machine_read(ZF_DISP_BASE + ZF_DISP_OFF_Y_STRIDE, &v) != FX_OK) return 0;
    out->y_stride = v & 0xFFFFu;
    if (machine_read(ZF_DISP_BASE + ZF_DISP_OFF_C_STRIDE, &v) != FX_OK) return 0;
    out->c_stride = v & 0xFFFFu;
    return 1;
}

int zf_frame_io_sample(zf_disp_frame_view_t *out)
{
    zf_disp_frame_snapshot_t a;
    zf_disp_frame_snapshot_t b;
    uint64_t mask;
    int rc;

    if (!out) {
        return ZF_DISP_INVALID;
    }
    if (!g_machine_ready && !zf_frame_io_open(g_io_api)) {
        return ZF_DISP_IO_ERROR;
    }
    if (!read_snapshot(&a) || !read_snapshot(&b)) {
        return ZF_DISP_IO_ERROR;
    }
    rc = zf_disp_combine(&a, &b, out);
    if (rc != ZF_DISP_OK) {
        return rc;
    }
    /* FX_MACHINE_INVALIDATE requires data-cache-line aligned start/end bytes;
     * reject a frame whose geometry cannot be invalidated instead of letting
     * the platform return FX_BOUNDS. */
    mask = (uint64_t)g_cache_line - 1u;
    if ((out->y_bus & mask) != 0u || (out->c_bus & mask) != 0u ||
        ((uint64_t)out->y_bytes & mask) != 0u || ((uint64_t)out->c_bytes & mask) != 0u) {
        g_io_last_error = -103;
        return ZF_DISP_BAD_ADDRESS;
    }
    /* Probe the module's own EL1 translation before the worker dereferences
     * the display buffers; a fault or non-DRAM PA aborts this tick. */
    if (!plane_va_mapped(out->y_bus, out->y_bytes) ||
        !plane_va_mapped(out->c_bus, out->c_bytes)) {
        g_io_last_error = -106;
        return ZF_DISP_BAD_ADDRESS;
    }
    if (machine_invalidate(out->y_bus, out->y_bytes) != FX_OK ||
        machine_invalidate(out->c_bus, out->c_bytes) != FX_OK) {
        return ZF_DISP_IO_ERROR;
    }
    g_io_last_error = 0;
    return ZF_DISP_OK;
}

int zf_frame_io_last_error(void)
{
    return g_io_last_error;
}
