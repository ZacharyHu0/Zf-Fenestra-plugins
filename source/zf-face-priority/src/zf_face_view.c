/* SPDX-License-Identifier: GPL-3.0-only
 * zf_face_view.c - Fenestra camera.display.scene page image viewer.
 */
#include "zf_face_view.h"

#include "fenestra_platform.h"
#include "fenestra_scene.h"
#include "zf_face_img.h"

#include <stddef.h>
#include <string.h>

#define ZF_VIEW_CANVAS_W 1024u
#define ZF_VIEW_CANVAS_H 682u
#define ZF_VIEW_IMAGE_X 352u /* (1024 - 320) / 2 */
#define ZF_VIEW_IMAGE_Y 181u /* (682 - 320) / 2  */
#define ZF_VIEW_IMAGE_W 320u
#define ZF_VIEW_IMAGE_H 320u
#define ZF_VIEW_BORDER 8u
#define ZF_VIEW_BG_RGB 0x101418u
#define ZF_VIEW_BORDER_RGB 0x2E3640u

typedef struct zf_view_scene_data {
    FxSceneImage desc;
    uint8_t rgba[ZF_FACE_IMG_PIXELS * 4u];
} zf_view_scene_data_t;

_Static_assert(sizeof(FxSceneImage) == 24u, "FxSceneImage descriptor 24 B");
_Static_assert(offsetof(zf_view_scene_data_t, desc) == 0u, "descriptor at data offset 0");
_Static_assert(offsetof(zf_view_scene_data_t, rgba) == sizeof(FxSceneImage), "rgba follows descriptor");
_Static_assert(sizeof(zf_view_scene_data_t) == sizeof(FxSceneImage) + ZF_FACE_IMG_PIXELS * 4u,
               "scene data 24 + 16384 B");

static const FxNativeBootstrap *g_fv_api;
static uint64_t g_fv_token;
static int g_fv_ready;
static int g_fv_error;
static _Alignas(8) FxSceneCommand g_fv_cmds[3];
static _Alignas(8) zf_view_scene_data_t g_fv_data;

static void fv_zero(void *dst, size_t n)
{
    uint8_t *p = (uint8_t *)dst;
    size_t i;
    for (i = 0u; i < n; ++i) {
        p[i] = 0u;
    }
}

static FxResult fv_request(const uint64_t args[4], const void *data,
                           uint32_t bytes, FxServiceReply *rep)
{
    FxResult r = FX_BUSY;
    uint32_t tries;

    for (tries = 0u; tries < 8u; ++tries) {
        fv_zero(rep, sizeof(*rep));
        r = fx_native_request(g_fv_api, FX_S_PLATFORM, args, data, bytes, rep);
        if (r != FX_BUSY) {
            return r;
        }
    }
    return r;
}

int zf_face_view_open(const FxNativeBootstrap *api)
{
    char name[64];
    FxServiceReply rep;
    FxSceneInfo info;
    uint64_t args[4];
    FxResult r;

    if (!api) {
        return 0;
    }
    g_fv_api = api;
    if (g_fv_ready) {
        return 1;
    }
    if (g_fv_token == 0u) {
        fv_zero(name, sizeof(name));
        memcpy(name, "camera.display.scene", 20u);
        /* arg[2] = 1 requests a distinct lease/resource instance so this
         * viewer never shares scene state with zf_box_io's Blue box lease. */
        args[0] = FX_BIND_OPEN;
        args[1] = 0u;
        args[2] = 1u;
        args[3] = 0u;
        r = fv_request(args, name, (uint32_t)sizeof(name), &rep);
        if (r != FX_OK || rep.value[0] == 0u) {
            g_fv_error = (r == FX_OK) ? -200 : (int)r;
            return 0;
        }
        g_fv_token = rep.value[0];
    }
    args[0] = FX_BIND_CALL;
    args[1] = g_fv_token;
    args[2] = FX_SCENE_QUERY;
    args[3] = 0u;
    r = fv_request(args, NULL, 0u, &rep);
    if (r != FX_OK || rep.bytes < sizeof(info)) {
        g_fv_error = (r == FX_OK) ? -201 : (int)r;
        return 0;
    }
    fv_zero(&info, sizeof(info));
    memcpy(&info, rep.data, sizeof(info));
    if (info.abi != FX_SCENE_ABI || info.format != 1u || info.max_commands < 3u ||
        info.max_extent < ZF_VIEW_CANVAS_W ||
        (info.capabilities & (FX_SCENE_CAP_PAGE | FX_SCENE_CAP_IMAGE)) !=
            (FX_SCENE_CAP_PAGE | FX_SCENE_CAP_IMAGE)) {
        g_fv_error = -202;
        return 0;
    }
    g_fv_ready = 1;
    g_fv_error = 0;
    return 1;
}

int zf_face_view_ready(void)
{
    return g_fv_ready;
}

int zf_face_view_show(uint32_t page_id, const uint16_t rgb565[4096])
{
    FxSceneImageSubmission sub;
    FxServiceReply rep;
    uint64_t args[4];
    FxResult r;

    if (!g_fv_ready || page_id == 0u || !rgb565) {
        g_fv_error = -203;
        return ZF_FACE_VIEW_FAIL;
    }

    zf_face_img_to_rgba8(rgb565, g_fv_data.rgba);
    g_fv_data.desc.width = ZF_FACE_IMG_DIM;
    g_fv_data.desc.height = ZF_FACE_IMG_DIM;
    g_fv_data.desc.stride = ZF_FACE_IMG_DIM * 4u;
    g_fv_data.desc.format = FX_SCENE_RGBA8;
    g_fv_data.desc.pixels = (uint32_t)offsetof(zf_view_scene_data_t, rgba);
    g_fv_data.desc.reserved = 0u;

    fv_zero(g_fv_cmds, sizeof(g_fv_cmds));
    g_fv_cmds[0].kind = FX_SCENE_CLEAR;
    g_fv_cmds[0].rgb = ZF_VIEW_BG_RGB;
    g_fv_cmds[1].kind = FX_SCENE_RECT;
    g_fv_cmds[1].x = (uint16_t)(ZF_VIEW_IMAGE_X - ZF_VIEW_BORDER);
    g_fv_cmds[1].y = (uint16_t)(ZF_VIEW_IMAGE_Y - ZF_VIEW_BORDER);
    g_fv_cmds[1].glyph = (uint16_t)(ZF_VIEW_IMAGE_W + 2u * ZF_VIEW_BORDER);
    g_fv_cmds[1].scale = ZF_VIEW_IMAGE_H + 2u * ZF_VIEW_BORDER;
    g_fv_cmds[1].rgb = ZF_VIEW_BORDER_RGB;
    g_fv_cmds[2].kind = FX_SCENE_IMAGE;
    g_fv_cmds[2].x = (uint16_t)ZF_VIEW_IMAGE_X;
    g_fv_cmds[2].y = (uint16_t)ZF_VIEW_IMAGE_Y;
    g_fv_cmds[2].glyph = (uint16_t)ZF_VIEW_IMAGE_W;
    g_fv_cmds[2].scale = ZF_VIEW_IMAGE_H;
    g_fv_cmds[2].rgb = 0u; /* FxSceneImage descriptor at data offset 0 */

    fv_zero(&sub, sizeof(sub));
    sub.base.abi = FX_SCENE_ABI;
    sub.base.bytes = (uint32_t)sizeof(sub);
    sub.base.page = page_id;
    sub.base.width = ZF_VIEW_CANVAS_W;
    sub.base.height = ZF_VIEW_CANVAS_H;
    sub.base.count = 3u;
    sub.base.commands = (uintptr_t)g_fv_cmds;
    sub.data = (uintptr_t)&g_fv_data;
    sub.data_bytes = (uint32_t)sizeof(g_fv_data);
    sub.reserved = 0u;

    args[0] = FX_BIND_CALL;
    args[1] = g_fv_token;
    args[2] = FX_SCENE_SUBMIT;
    args[3] = 0u;
    r = fv_request(args, &sub, (uint32_t)sizeof(sub), &rep);
    g_fv_error = (int)r;
    if (r == FX_OK) {
        return ZF_FACE_VIEW_OK;
    }
    if (r == FX_BUSY || r == FX_STATE) {
        return ZF_FACE_VIEW_RETRY;
    }
    return ZF_FACE_VIEW_FAIL;
}

int zf_face_view_hide(void)
{
    FxServiceReply rep;
    uint64_t args[4];
    FxResult r;

    if (!g_fv_ready) {
        return 1;
    }
    args[0] = FX_BIND_CALL;
    args[1] = g_fv_token;
    args[2] = FX_SCENE_HIDE;
    args[3] = 0u;
    r = fv_request(args, NULL, 0u, &rep);
    if (r != FX_OK) {
        g_fv_error = (int)r;
        return 0;
    }
    g_fv_error = 0;
    return 1;
}

int zf_face_view_alive(void)
{
    FxServiceReply rep;
    uint64_t args[4];
    FxResult r;

    if (!g_fv_ready) {
        return 0;
    }
    args[0] = FX_BIND_CALL;
    args[1] = g_fv_token;
    args[2] = FX_SCENE_STATUS;
    args[3] = 0u;
    r = fv_request(args, NULL, 0u, &rep);
    if (r != FX_OK) {
        return -1;
    }
    return (rep.value[1] != 0u) ? 1 : 0;
}

int zf_face_view_last_error(void)
{
    return g_fv_error;
}
