/* SPDX-License-Identifier: GPL-3.0-only
 * zf_box_io.h - device-side Fenestra camera.display.scene global overlay I/O.
 *
 * Only compiled into the native module (not host tests). Opens the
 * camera.display.scene binding once, verifies FX_SCENE_CAP_GLOBAL, and submits
 * top-down RGB888 rectangle command lists to FX_SCENE_GLOBAL_PAGE; also hides
 * the layer when Blue box is turned off.
 */
#ifndef ZF_BOX_IO_H
#define ZF_BOX_IO_H

#include "fenestra_native_sdk.h"
#include "zf_box.h"

#ifdef __cplusplus
extern "C" {
#endif

int zf_box_io_open(const FxNativeBootstrap *api);
int zf_box_io_ready(void);
/* FX_SCENE_STATUS probe: 1 = layer attached, 0 = detached, -1 = request error. */
int zf_box_io_alive(void);
int zf_box_io_submit(const zf_box_cmd_t *cmds, uint32_t count,
                     uint32_t width, uint32_t height);
int zf_box_io_hide(void);
int zf_box_io_last_error(void);

#ifdef __cplusplus
}
#endif
#endif /* ZF_BOX_IO_H */
