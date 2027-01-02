/* zf-vr-guide core logic - portable, no SDK/device dependencies.
 * Ported from Make-Z63-Great-Again/z6iii-handheld-guide (build 26) and Fenestra
 * camera.stabilizer.guide, with Zf C3.01-specific runtime parameters kept in
 * fenestra_native.c.  SPDX-License-Identifier: CC-BY-NC-SA-4.0.
 */
#ifndef ZF_VRGUIDE_CORE_H
#define ZF_VRGUIDE_CORE_H

#include <stdint.h>

/* ---- VR chip running-parameter layout (verified vs Zf C3.01 default block) ---- */
#define VRG_BLOCK        0xB00u
#define VRG_CHUNK        0x80u
#define VRG_AXIS         0x180u
#define VRG_HOLD_AT      0x12Eu
#define VRG_HOLD_BYTES   22u
#define VRG_DRIFT_AT     0x46u
#define VRG_DRIFT_BYTES  36u
#define VRG_CENTRE_AT    0xAF0u
#define VRG_CENTRE_BYTES 2u
#define VRG_ID_AT        0xAF8u
#define VRG_ID_BYTES     8u

/* hold-piece word positions inside the 22-byte piece (byte offsets 0, 6, 20) */
static inline int vrg_hold_word_index(uint32_t byte_off)
{
    return (byte_off == 0u || byte_off == 6u || byte_off == 20u) ? 1 : 0;
}

/* drift filter word positions/values (front two axes only) */
#define VRG_DRIFT_N 5u
static inline uint32_t vrg_drift_offset(uint32_t k)
{
    return k == 0u ? 0x46u : k == 1u ? 0x62u : k == 2u ? 0x64u : k == 3u ? 0x66u : 0x68u;
}
static inline int16_t vrg_drift_word(uint32_t k, int ours)
{
    if (ours) {
        return k == 0u ? 1150 : k == 1u ? 60 : k == 2u ? 86 : k == 3u ? -345 : 400;
    }
    return k == 0u ? 1400 : k == 1u ? 100 : k == 2u ? 100 : k == 3u ? -350 : 400;
}

/* Zf C3.01 default block identity bytes at 0xAF8: 20 22 10 07 'E' 'M' 'D' 'M' */
extern const uint8_t vrg_chip_id[VRG_ID_BYTES];

/* ---- motion -> dot (integers only; Z6III calibration carried over, unverified on Zf) ---- */
#define VRG_GK_X       2876
#define VRG_GK_Y       2118
#define VRG_GK_DIV     225000000LL
#define VRG_LIMIT_PX   640
#define VRG_PX_PER_DOT 10
#define VRG_DOT_MAX    67

typedef struct {
    int64_t sum_a, sum_b;
    int32_t img_x, img_y;
    int32_t max_x, max_y;
    int32_t dot_x, dot_y;
    int32_t prev_a, prev_b;
    int32_t have_prev;
} VrgMotion;

void vrg_motion_reset(VrgMotion *m);
/* feed one report: pa/pb are signed 16-bit motion values (0x22 / 0x3A), dt_us since previous report */
void vrg_motion_add(VrgMotion *m, int32_t pa, int32_t pb, int64_t dt_us);

/* ---- burst log (saved by Save record row) ---- */
#define VRG_LOG_MAX 128u
typedef struct {
    uint32_t t_us;
    int16_t pa, pb;
    int32_t x, y;
} VrgLogEnt;

typedef struct {
    uint32_t shots, bursts;
    int32_t img_x, img_y, max_x, max_y, dot_x, dot_y;
    uint32_t log_n;
    VrgLogEnt log[VRG_LOG_MAX];
} VrgBurstSummary;

/* ---- screen overlay scene builder (1024x682 coordinate space, same geometry as Z63 guide) ---- */
#define VRG_SCENE_W      1024u
#define VRG_SCENE_H      682u
#define VRG_BOX_CX       513
#define VRG_BOX_CY       540
#define VRG_BOX_HALF     64
#define VRG_DOT_R        5
#define VRG_MAX_CMDS     32u

enum { VRG_CMD_CLEAR = 1u, VRG_CMD_GLYPH = 2u, VRG_CMD_RECT = 3u };
typedef struct {
    uint16_t kind, x, y, glyph;
    uint32_t scale, rgb;
} VrgCmd;

/* appends commands into out[cap]; returns command count, 0 on bad arguments */
uint32_t vrg_build_scene(int32_t dot_x, int32_t dot_y, int inside,
                         VrgCmd *out, uint32_t cap);

/* ---- chip parameter helpers ---- */
int vrg_block_id_ok(const uint8_t *block);
/* validate the three hold words of an axis piece at block+VRG_HOLD_AT+axis*axis:
 * returns 0 ok(untouched or ours), 1 unknown/bad.  *all_zero set when all 3 words are 0. */
int vrg_hold_piece_check(const uint8_t *piece, int *all_zero);
/* produce our hold piece from original piece: replaces three words with 0 */
void vrg_hold_piece_make_ours(const uint8_t *orig, uint8_t *ours);
/* check original hold word values are in the expected default-safe range */
int vrg_hold_words_sane(const uint8_t *piece);
/* drift piece check: every listed word must equal own or ours; returns 0 ok, 1 unknown */
int vrg_drift_piece_check(const uint8_t *piece);
/* build our drift piece from current/original drift piece */
void vrg_drift_piece_make(const uint8_t *base, uint8_t *out, int ours);
int vrg_centre_check(const uint8_t *word2, int *is_ours);
void vrg_centre_set(uint8_t *word2, int ours);

/* ---- record file ---- */
#define VRG_RECORD_MAGIC 0x31524756u /* 'VGR1' */
typedef struct {
    uint32_t magic, version, bytes;
    uint32_t shots, bursts, log_n;
    int32_t img_x, img_y, max_x, max_y, dot_x, dot_y;
    uint32_t reserved[3];
} VrgRecordHeader;
/* serializes header + log entries; returns total bytes (<= cap) or 0 */
uint32_t vrg_record_build(const VrgBurstSummary *s, uint8_t *out, uint32_t cap);

uint32_t vrg_rd32(const uint8_t *p);
uint16_t vrg_rd16(const uint8_t *p);
void vrg_wr32(uint8_t *p, uint32_t v);
void vrg_wr16(uint8_t *p, uint16_t v);

#endif
