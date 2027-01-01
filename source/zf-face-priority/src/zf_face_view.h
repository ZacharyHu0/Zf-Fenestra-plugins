/* SPDX-License-Identifier: GPL-3.0-only
 * zf_face_view.h - device-side Fenestra camera.display.scene page-scoped image
 * viewer for the Face Priority "View face" page.
 *
 * Independent of zf_box_io.c (Blue box): opens its own scene lease
 * (FX_BIND_OPEN with a distinct instance flag) and only submits while the
 * caller has verified the view page is the current focused page. Requires
 * FX_SCENE_CAP_PAGE and FX_SCENE_CAP_IMAGE; degrades (returns 0) when the
 * binding or capability is missing, never submits an unsupported image scene.
 */
#ifndef ZF_FACE_VIEW_H
#define ZF_FACE_VIEW_H

#include <stdint.h>

#include "fenestra_native_sdk.h"

#ifdef __cplusplus
extern "C" {
#endif

/* zf_face_view_show() results. */
enum {
    ZF_FACE_VIEW_FAIL = 0,  /* not ready / request rejected (see last_error) */
    ZF_FACE_VIEW_OK = 1,    /* scene submitted and attached */
    ZF_FACE_VIEW_RETRY = 2  /* transient FX_BUSY/FX_STATE: retry next UI tick */
};

/* Open the camera.display.scene lease and verify PAGE+IMAGE capabilities.
 * Returns 1 when ready (idempotent), 0 otherwise (last_error holds cause). */
int zf_face_view_open(const FxNativeBootstrap *api);
int zf_face_view_ready(void);

/* Submit a 1024x682 page scene for page_id: opaque dark clear, 8 px border
 * rectangle, and a 320x320 RGB565->RGBA8 image. The caller MUST only call this
 * while page_id is the currently displayed/focused module page. */
int zf_face_view_show(uint32_t page_id, const uint16_t rgb565[4096]);

/* Hide the scene layer (FX_SCENE_HIDE). Returns 1 on FX_OK, 0 otherwise. */
int zf_face_view_hide(void);

/* FX_SCENE_STATUS probe: 1 attached, 0 detached / not ready, -1 request error. */
int zf_face_view_alive(void);
int zf_face_view_last_error(void);

#ifdef __cplusplus
}
#endif

#endif /* ZF_FACE_VIEW_H */
