/* SPDX-License-Identifier: GPL-3.0-only
 * zf_box.h - pure blue-box scene builder for the Zf face-priority overlay.
 *
 * Builds a Fenestra camera.display.scene command list (transparent clear +
 * closed outline frame around active SubjectDb groups) in the CV frame
 * coordinate space. Each frame uses non-overlapping top/bottom/left/right
 * bars so corners stay closed under the renderer's path fill rule and the
 * line stays thin (~2 px at 1024-wide CV). Pure C, host-tested; device I/O
 * lives in zf_box_io.c.
 */
#ifndef ZF_BOX_H
#define ZF_BOX_H

#include <stdint.h>
#include "z8_subject_select_abi.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Must match Fenestra scene command kinds/fields (fenestra_scene.h). */
#define ZF_BOX_CMD_CLEAR            1u
#define ZF_BOX_CMD_RECT             3u
#define ZF_BOX_CLEAR_TRANSPARENT    1u
#define ZF_BOX_MAX_CMDS             128u

#define ZF_BOX_COLOR_PRIMARY        0x00B4FFu /* vivid sky-blue (Z8 blue box) */
#define ZF_BOX_COLOR_OTHER          0x0088CCu

typedef struct zf_box_cmd {
    uint16_t kind, x, y, glyph;
    uint32_t scale, rgb;
} zf_box_cmd_t;

/* Fills cmds[0..count-1] and returns count (>=1; clear-only when no active
 * groups). Validates cv_w/cv_h in [160..4096]x[120..4096]. Returns 0 on
 * invalid args or capacity overflow (caller keeps the previous scene). */
uint32_t zf_box_build_scene(const z8_subject_db_t *db, int32_t cv_w, int32_t cv_h,
                            zf_box_cmd_t *cmds, uint32_t cap);

#ifdef __cplusplus
}
#endif
#endif /* ZF_BOX_H */
