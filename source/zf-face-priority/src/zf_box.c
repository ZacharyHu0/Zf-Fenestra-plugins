/* SPDX-License-Identifier: GPL-3.0-only
 * zf_box.c - pure blue-box scene builder (no device I/O, no Fenestra SDK).
 */
#include "zf_box.h"

/* Frame border thickness: 2 px at 1024-wide scene (previous 4 px), clamp 1..4. */
static int32_t box_thickness(int32_t cv_w)
{
    int32_t t = cv_w / 512;
    if (t < 1) {
        t = 1;
    }
    if (t > 4) {
        t = 4;
    }
    return t;
}

static int box_rect_ok(const z8_subject_part_t *p)
{
    z8_rect16_t r;
    if (!p) {
        return 0;
    }
    if (p->state != (uint32_t)Z8_SUBJ_STATE_ACTIVE || p->expired_flag != 0u) {
        return 0;
    }
    r = z8_part_get_rect(p);
    return r.w > 0 && r.h > 0;
}

static const z8_subject_part_t *box_pick_part(const z8_subject_db_t *db,
                                             const z8_subject_group_t *g)
{
    int32_t prefs[4];
    uint32_t i;
    int32_t cat;
    int8_t slot;
    const z8_subject_part_t *p;

    prefs[0] = g->selected_part_cat;
    prefs[1] = (int32_t)Z8_CAT_FACE_IND;
    prefs[2] = (int32_t)Z8_CAT_HEAD_IND;
    prefs[3] = (int32_t)Z8_CAT_BODY_IND;
    for (i = 0u; i < 4u; ++i) {
        cat = prefs[i];
        if (cat < 0 || cat >= (int32_t)Z8_NUM_CATEGORIES) {
            continue;
        }
        slot = g->part_slot[cat];
        if (slot < 0 || slot >= (int32_t)Z8_MAX_PARTS_PER_CAT) {
            continue;
        }
        p = &db->banks[cat].parts[(uint32_t)slot];
        if (box_rect_ok(p)) {
            return p;
        }
    }
    for (cat = 0; cat < (int32_t)Z8_NUM_CATEGORIES; ++cat) {
        slot = g->part_slot[cat];
        if (slot < 0 || slot >= (int32_t)Z8_MAX_PARTS_PER_CAT) {
            continue;
        }
        p = &db->banks[cat].parts[(uint32_t)slot];
        if (box_rect_ok(p)) {
            return p;
        }
    }
    return NULL;
}

static int box_add_rect(zf_box_cmd_t *cmds, uint32_t *n, uint32_t cap,
                        int32_t x, int32_t y, int32_t w, int32_t h,
                        uint32_t rgb, int32_t cv_w, int32_t cv_h)
{
    if (x < 0 || y < 0 || w <= 0 || h <= 0 ||
        x + w > cv_w || y + h > cv_h || *n >= cap) {
        return 0;
    }
    cmds[*n].kind = (uint16_t)ZF_BOX_CMD_RECT;
    cmds[*n].x = (uint16_t)x;
    cmds[*n].y = (uint16_t)y;
    cmds[*n].glyph = (uint16_t)w;
    cmds[*n].scale = (uint32_t)h;
    cmds[*n].rgb = rgb;
    ++*n;
    return 1;
}

uint32_t zf_box_build_scene(const z8_subject_db_t *db, int32_t cv_w, int32_t cv_h,
                            zf_box_cmd_t *cmds, uint32_t cap)
{
    uint32_t n = 0u;
    uint32_t g;
    int32_t th;

    if (!db || !cmds || cap < 1u ||
        cv_w < 160 || cv_h < 120 || cv_w > 4096 || cv_h > 4096) {
        return 0u;
    }
    cmds[0].kind = (uint16_t)ZF_BOX_CMD_CLEAR;
    cmds[0].x = 0u;
    cmds[0].y = 0u;
    cmds[0].glyph = 0u;
    cmds[0].scale = ZF_BOX_CLEAR_TRANSPARENT;
    cmds[0].rgb = 0u;
    n = 1u;

    th = box_thickness(cv_w);
    for (g = 0u; g < Z8_MAX_GROUPS; ++g) {
        const z8_subject_group_t *grp = &db->groups[g];
        const z8_subject_part_t *part;
        z8_rect16_t r;
        int32_t left, top, right, bottom, w, h, t;
        uint32_t rgb;

        if (grp->state != (uint32_t)Z8_SUBJ_STATE_ACTIVE || grp->all_parts_expired != 0u) {
            continue;
        }
        part = box_pick_part(db, grp);
        if (!part) {
            continue;
        }
        r = z8_part_get_rect(part);
        left = (int32_t)r.x - ((int32_t)r.w / 2);
        top = (int32_t)r.y - ((int32_t)r.h / 2);
        right = left + (int32_t)r.w;
        bottom = top + (int32_t)r.h;
        if (left < 0) left = 0;
        if (top < 0) top = 0;
        if (right > cv_w) right = cv_w;
        if (bottom > cv_h) bottom = cv_h;
        w = right - left;
        h = bottom - top;
        if (w < 4 || h < 4) {
            continue;
        }
        if (n + 4u > cap) {
            return 0u;
        }
        t = th;
        if (t > w / 2) t = w / 2;
        if (t > h / 2) t = h / 2;
        if (t < 1) t = 1;
        rgb = (grp->selection_rank == (uint32_t)Z8_RANK_PRIMARY)
              ? (uint32_t)ZF_BOX_COLOR_PRIMARY : (uint32_t)ZF_BOX_COLOR_OTHER;
        /* Closed, non-overlapping frame: full-width top/bottom bars carry the
         * four corners; left/right bars fill only the middle span.  Overlapping
         * edge rects produced holes at the corners under even-odd path fill and
         * doubled visual thickness. */
        if (!box_add_rect(cmds, &n, cap, left, top, w, t, rgb, cv_w, cv_h) ||
            !box_add_rect(cmds, &n, cap, left, bottom - t, w, t, rgb, cv_w, cv_h)) {
            return 0u;
        }
        if (h > 2 * t) {
            if (!box_add_rect(cmds, &n, cap, left, top + t, t, h - 2 * t, rgb, cv_w, cv_h) ||
                !box_add_rect(cmds, &n, cap, right - t, top + t, t, h - 2 * t, rgb, cv_w, cv_h)) {
                return 0u;
            }
        }
    }
    return n;
}
