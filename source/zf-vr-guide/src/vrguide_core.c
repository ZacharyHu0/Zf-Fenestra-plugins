/* zf-vr-guide core logic. SPDX-License-Identifier: CC-BY-NC-SA-4.0. */
#include "vrguide_core.h"

const uint8_t vrg_chip_id[VRG_ID_BYTES] = {0x20, 0x22, 0x10, 0x07, 0x45, 0x4d, 0x44, 0x4d};

uint32_t vrg_rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
uint16_t vrg_rd16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | (uint16_t)((uint16_t)p[1] << 8));
}
void vrg_wr32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}
void vrg_wr16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8);
}
static int16_t s16(const uint8_t *p) { return (int16_t)vrg_rd16(p); }

static int32_t clampi(int32_t v, int32_t lo, int32_t hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

void vrg_motion_reset(VrgMotion *m)
{
    if (!m) return;
    m->sum_a = 0; m->sum_b = 0;
    m->img_x = 0; m->img_y = 0;
    m->max_x = 0; m->max_y = 0;
    m->dot_x = 0; m->dot_y = 0;
    m->prev_a = 0; m->prev_b = 0;
    m->have_prev = 0;
}

void vrg_motion_add(VrgMotion *m, int32_t pa, int32_t pb, int64_t dt_us)
{
    if (!m) return;
    if (dt_us < 0) dt_us = 0;
    if (dt_us > 1000000) dt_us = 1000000;
    if (m->have_prev) {
        int64_t x, y;
        int32_t ax, ay;
        m->sum_a += (int64_t)(m->prev_a + pa) * dt_us;
        m->sum_b += (int64_t)(m->prev_b + pb) * dt_us;
        x = -(m->sum_a * (int64_t)VRG_GK_X) / VRG_GK_DIV;
        y = (m->sum_b * (int64_t)VRG_GK_Y) / VRG_GK_DIV;
        if (x > 0x7fffffffLL) x = 0x7fffffffLL;
        if (x < -0x7fffffffLL) x = -0x7fffffffLL;
        if (y > 0x7fffffffLL) y = 0x7fffffffLL;
        if (y < -0x7fffffffLL) y = -0x7fffffffLL;
        m->img_x = (int32_t)x;
        m->img_y = (int32_t)y;
        ax = m->img_x < 0 ? -m->img_x : m->img_x;
        ay = m->img_y < 0 ? -m->img_y : m->img_y;
        if (ax > m->max_x) m->max_x = ax;
        if (ay > m->max_y) m->max_y = ay;
        m->dot_x = clampi(-m->img_x / VRG_PX_PER_DOT, -VRG_DOT_MAX, VRG_DOT_MAX);
        m->dot_y = clampi(-m->img_y / VRG_PX_PER_DOT, -VRG_DOT_MAX, VRG_DOT_MAX);
    }
    m->prev_a = pa; m->prev_b = pb; m->have_prev = 1;
}

static uint32_t add_rect(VrgCmd *out, uint32_t n, uint32_t cap,
                         int32_t x, int32_t y, int32_t w, int32_t h, uint32_t rgb)
{
    if (n >= cap || w <= 0 || h <= 0 || x < 0 || y < 0 ||
        x + w > (int32_t)VRG_SCENE_W || y + h > (int32_t)VRG_SCENE_H) return n;
    out[n].kind = VRG_CMD_RECT;
    out[n].x = (uint16_t)x; out[n].y = (uint16_t)y;
    out[n].glyph = (uint16_t)w; out[n].scale = (uint32_t)h;
    out[n].rgb = rgb;
    return n + 1u;
}

static uint32_t add_ring(VrgCmd *out, uint32_t n, uint32_t cap,
                         int32_t d, int32_t t, uint32_t rgb)
{
    int32_t c = VRG_BOX_CY;
    n = add_rect(out, n, cap, VRG_BOX_CX - d, c - d, 2 * d + 1, t, rgb);
    n = add_rect(out, n, cap, VRG_BOX_CX - d, c + d - t + 1, 2 * d + 1, t, rgb);
    n = add_rect(out, n, cap, VRG_BOX_CX - d, c - d, t, 2 * d + 1, rgb);
    n = add_rect(out, n, cap, VRG_BOX_CX + d - t + 1, c - d, t, 2 * d + 1, rgb);
    return n;
}

/* half-width table for rows r=-5..5, matching Z63 guide disc of radius 5 */
static const uint8_t k_half[11] = {1, 3, 4, 5, 5, 5, 5, 5, 4, 3, 1};

uint32_t vrg_build_scene(int32_t dot_x, int32_t dot_y, int inside,
                         VrgCmd *out, uint32_t cap)
{
    uint32_t n = 0u;
    int r;
    if (!out || cap < VRG_MAX_CMDS) return 0u;
    out[0].kind = VRG_CMD_CLEAR;
    out[0].x = 0u; out[0].y = 0u; out[0].glyph = 0u;
    out[0].scale = 1u; /* FX_SCENE_CLEAR_TRANSPARENT */
    out[0].rgb = 0u;
    n = 1u;
    n = add_ring(out, n, cap, VRG_BOX_HALF + 2, 4, 0x000000u);
    n = add_ring(out, n, cap, VRG_BOX_HALF + 1, 2, 0xffffffu);
    /* centre cross (9 px arms) */
    n = add_rect(out, n, cap, VRG_BOX_CX - 4, VRG_BOX_CY, 9, 1, 0xffffffu);
    n = add_rect(out, n, cap, VRG_BOX_CX, VRG_BOX_CY - 4, 1, 9, 0xffffffu);
    if (dot_x < -VRG_DOT_MAX) dot_x = -VRG_DOT_MAX;
    if (dot_x > VRG_DOT_MAX) dot_x = VRG_DOT_MAX;
    if (dot_y < -VRG_DOT_MAX) dot_y = -VRG_DOT_MAX;
    if (dot_y > VRG_DOT_MAX) dot_y = VRG_DOT_MAX;
    {
        uint32_t rgb = inside ? 0x00ff00u : 0xff0000u;
        for (r = -VRG_DOT_R; r <= VRG_DOT_R; ++r) {
            int hw = (int)k_half[r + VRG_DOT_R];
            n = add_rect(out, n, cap, VRG_BOX_CX + dot_x - hw, VRG_BOX_CY + dot_y + r,
                         2 * hw + 1, 1, rgb);
        }
    }
    return n;
}

int vrg_block_id_ok(const uint8_t *block)
{
    uint32_t i;
    if (!block) return 0;
    for (i = 0u; i < VRG_ID_BYTES; ++i)
        if (block[VRG_ID_AT + i] != vrg_chip_id[i]) return 0;
    return 1;
}

int vrg_hold_piece_check(const uint8_t *piece, int *all_zero)
{
    static const uint8_t at[3] = {0u, 6u, 20u};
    uint32_t i;
    int zero = 1;
    if (!piece) return 1;
    for (i = 0u; i < 3u; ++i) {
        int32_t w = (int32_t)s16(piece + at[i]);
        if (w != 0) zero = 0;
        if (w != 0 && (w < 0 || w > 1000)) return 1;
    }
    if (all_zero) *all_zero = zero;
    return 0;
}

int vrg_hold_words_sane(const uint8_t *piece)
{
    static const uint8_t at[3] = {0u, 6u, 20u};
    uint32_t i;
    if (!piece) return 0;
    for (i = 0u; i < 3u; ++i) {
        int32_t w = (int32_t)s16(piece + at[i]);
        if (w <= 0 || w > 1000) return 0;
    }
    return 1;
}

void vrg_hold_piece_make_ours(const uint8_t *orig, uint8_t *ours)
{
    uint32_t i;
    static const uint8_t at[3] = {0u, 6u, 20u};
    if (!orig || !ours) return;
    for (i = 0u; i < VRG_HOLD_BYTES; ++i) ours[i] = orig[i];
    for (i = 0u; i < 3u; ++i) { ours[at[i]] = 0u; ours[at[i] + 1u] = 0u; }
}

int vrg_drift_piece_check(const uint8_t *piece)
{
    uint32_t k;
    if (!piece) return 1;
    for (k = 0u; k < VRG_DRIFT_N; ++k) {
        uint32_t o = vrg_drift_offset(k) - VRG_DRIFT_AT;
        int32_t w = (int32_t)s16(piece + o);
        if (w != (int32_t)vrg_drift_word(k, 0) && w != (int32_t)vrg_drift_word(k, 1)) return 1;
    }
    return 0;
}

void vrg_drift_piece_make(const uint8_t *base, uint8_t *out, int ours)
{
    uint32_t i, k;
    if (!base || !out) return;
    for (i = 0u; i < VRG_DRIFT_BYTES; ++i) out[i] = base[i];
    for (k = 0u; k < VRG_DRIFT_N; ++k) {
        uint32_t o = vrg_drift_offset(k) - VRG_DRIFT_AT;
        vrg_wr16(out + o, (uint16_t)vrg_drift_word(k, ours ? 1 : 0));
    }
}

int vrg_centre_check(const uint8_t *word2, int *is_ours)
{
    uint16_t w;
    if (!word2) return 1;
    w = vrg_rd16(word2);
    if (is_ours) *is_ours = (w == 0u);
    return (w == 0u || w == 0x0100u) ? 0 : 1;
}
void vrg_centre_set(uint8_t *word2, int ours)
{
    if (word2) vrg_wr16(word2, ours ? 0x0000u : 0x0100u);
}

uint32_t vrg_record_build(const VrgBurstSummary *s, uint8_t *out, uint32_t cap)
{
    uint32_t n, total, i;
    if (!s || !out) return 0u;
    n = s->log_n > VRG_LOG_MAX ? VRG_LOG_MAX : s->log_n;
    total = (uint32_t)sizeof(VrgRecordHeader) + n * (uint32_t)sizeof(VrgLogEnt);
    if (cap < total) return 0u;
    {
        uint8_t *p = out;
        VrgRecordHeader h;
        h.magic = VRG_RECORD_MAGIC; h.version = 1u; h.bytes = total;
        h.shots = s->shots; h.bursts = s->bursts; h.log_n = n;
        h.img_x = s->img_x; h.img_y = s->img_y;
        h.max_x = s->max_x; h.max_y = s->max_y;
        h.dot_x = s->dot_x; h.dot_y = s->dot_y;
        h.reserved[0] = h.reserved[1] = h.reserved[2] = 0u;
        for (i = 0u; i < sizeof(h); ++i) p[i] = ((const uint8_t *)&h)[i];
        p += sizeof(h);
        for (i = 0u; i < n; ++i) {
            const VrgLogEnt *e = &s->log[i];
            vrg_wr32(p + 0u, e->t_us);
            vrg_wr16(p + 4u, (uint16_t)(int16_t)e->pa);
            vrg_wr16(p + 6u, (uint16_t)(int16_t)e->pb);
            vrg_wr32(p + 8u, (uint32_t)e->x);
            vrg_wr32(p + 12u, (uint32_t)e->y);
            p += 16u;
        }
    }
    return total;
}
