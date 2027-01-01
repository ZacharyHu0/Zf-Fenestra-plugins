/* SPDX-License-Identifier: GPL-3.0-only
 * zf_box_io.c - Fenestra camera.display.scene/v1 global overlay writer.
 */
#include "zf_box_io.h"
#include "fenestra_platform.h"
#include "fenestra_scene.h"

#include <stddef.h>
#include <string.h>

_Static_assert(sizeof(zf_box_cmd_t) == sizeof(FxSceneCommand), "scene command size");
_Static_assert(offsetof(zf_box_cmd_t, kind) == offsetof(FxSceneCommand, kind), "cmd kind");
_Static_assert(offsetof(zf_box_cmd_t, x) == offsetof(FxSceneCommand, x), "cmd x");
_Static_assert(offsetof(zf_box_cmd_t, y) == offsetof(FxSceneCommand, y), "cmd y");
_Static_assert(offsetof(zf_box_cmd_t, glyph) == offsetof(FxSceneCommand, glyph), "cmd glyph");
_Static_assert(offsetof(zf_box_cmd_t, scale) == offsetof(FxSceneCommand, scale), "cmd scale");
_Static_assert(offsetof(zf_box_cmd_t, rgb) == offsetof(FxSceneCommand, rgb), "cmd rgb");

static const FxNativeBootstrap *g_box_api;
static uint64_t g_box_token;
static int g_box_ready;
static int g_box_error;

static void box_zero(void *dst, size_t n)
{
    uint8_t *p = (uint8_t *)dst;
    size_t i;
    for (i = 0u; i < n; ++i) {
        p[i] = 0u;
    }
}

static FxResult box_request(const uint64_t args[4], const void *data,
                            uint32_t bytes, FxServiceReply *rep)
{
    FxResult r = FX_BUSY;
    uint32_t tries;

    for (tries = 0u; tries < 8u; ++tries) {
        box_zero(rep, sizeof(*rep));
        r = fx_native_request(g_box_api, FX_S_PLATFORM, args, data, bytes, rep);
        if (r != FX_BUSY) {
            return r;
        }
    }
    return r;
}

int zf_box_io_open(const FxNativeBootstrap *api)
{
    char name[64];
    FxServiceReply rep;
    FxSceneInfo info;
    uint64_t args[4];
    FxResult r;

    if (!api) {
        return 0;
    }
    g_box_api = api;
    if (g_box_ready) {
        return 1;
    }
    if (g_box_token == 0u) {
        box_zero(name, sizeof(name));
        memcpy(name, "camera.display.scene", 20u);
        args[0] = FX_BIND_OPEN;
        args[1] = 0u;
        args[2] = 0u;
        args[3] = 0u;
        r = box_request(args, name, (uint32_t)sizeof(name), &rep);
        if (r != FX_OK || rep.value[0] == 0u) {
            g_box_error = (r == FX_OK) ? -200 : (int)r;
            return 0;
        }
        g_box_token = rep.value[0];
    }
    args[0] = FX_BIND_CALL;
    args[1] = g_box_token;
    args[2] = FX_SCENE_QUERY;
    args[3] = 0u;
    r = box_request(args, NULL, 0u, &rep);
    if (r != FX_OK || rep.bytes < sizeof(info)) {
        g_box_error = (r == FX_OK) ? -201 : (int)r;
        return 0;
    }
    box_zero(&info, sizeof(info));
    memcpy(&info, rep.data, sizeof(info));
    if (info.abi != FX_SCENE_ABI || info.format != 1u ||
        info.max_commands < ZF_BOX_MAX_CMDS || info.max_extent < 4096u ||
        (info.capabilities & FX_SCENE_CAP_GLOBAL) == 0u) {
        g_box_error = -202;
        return 0;
    }
    g_box_ready = 1;
    g_box_error = 0;
    return 1;
}

int zf_box_io_ready(void)
{
    return g_box_ready;
}

int zf_box_io_alive(void)
{
    FxServiceReply rep;
    uint64_t args[4];
    FxResult r;

    if (!g_box_ready) {
        return 0;
    }
    args[0] = FX_BIND_CALL;
    args[1] = g_box_token;
    args[2] = FX_SCENE_STATUS;
    args[3] = 0u;
    r = box_request(args, NULL, 0u, &rep);
    if (r != FX_OK) {
        return -1;
    }
    return (rep.value[1] != 0u) ? 1 : 0;
}

int zf_box_io_submit(const zf_box_cmd_t *cmds, uint32_t count,
                     uint32_t width, uint32_t height)
{
    FxSceneCommand cmds_copy[ZF_BOX_MAX_CMDS];
    FxSceneSubmission sub;
    FxServiceReply rep;
    const uint64_t args[4] = {FX_BIND_CALL, 0u, FX_SCENE_SUBMIT, 0u};
    uint32_t i;

    if (!g_box_ready || !cmds || count == 0u || count > ZF_BOX_MAX_CMDS ||
        width == 0u || height == 0u || width > FX_SCENE_EXTENT || height > FX_SCENE_EXTENT) {
        g_box_error = -203;
        return 0;
    }
    for (i = 0u; i < count; ++i) {
        cmds_copy[i].kind = cmds[i].kind;
        cmds_copy[i].x = cmds[i].x;
        cmds_copy[i].y = cmds[i].y;
        cmds_copy[i].glyph = cmds[i].glyph;
        cmds_copy[i].scale = cmds[i].scale;
        cmds_copy[i].rgb = cmds[i].rgb;
    }
    box_zero(&sub, sizeof(sub));
    sub.abi = FX_SCENE_ABI;
    sub.bytes = (uint32_t)sizeof(sub);
    sub.page = FX_SCENE_GLOBAL_PAGE;
    sub.width = width;
    sub.height = height;
    sub.count = count;
    sub.commands = (uintptr_t)cmds_copy;
    {
        uint64_t a[4];
        a[0] = args[0];
        a[1] = g_box_token;
        a[2] = args[2];
        a[3] = args[3];
        {
            FxResult r = box_request(a, &sub, (uint32_t)sizeof(sub), &rep);
            if (r != FX_OK) {
                g_box_error = (int)r;
                return 0;
            }
            return 1;
        }
    }
}

int zf_box_io_hide(void)
{
    FxServiceReply rep;
    uint64_t args[4];
    FxResult r;

    if (!g_box_ready) {
        return 1;
    }
    args[0] = FX_BIND_CALL;
    args[1] = g_box_token;
    args[2] = FX_SCENE_HIDE;
    args[3] = 0u;
    r = box_request(args, NULL, 0u, &rep);
    if (r != FX_OK) {
        g_box_error = (int)r;
        return 0;
    }
    return 1;
}

int zf_box_io_last_error(void)
{
    return g_box_error;
}
