/* SPDX-License-Identifier: GPL-3.0-only
 * Host unit tests for the Fenestra v1.0 Zf face-priority port.
 * Links the verbatim scalar z8-extended core (via src/units/scalar_*.c) and
 * faceprio_core.c. NEON kernels do not exist on x86-64 so their entry points
 * are stubbed below; the tests only exercise scalar paths.
 */
#include <assert.h>
#include <stdint.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

#include "faceprio_core.h"
#include "p0_reid_fsm.h"
#include "z8_facenp_abi.h"
#include "z8_facenp_runtime.h"
#include "z8_a1a_reid.h"
#include "z8_land5_int8.h"
#include "z8_bodynp_abi.h"
#include "z8_bodynp_runtime.h"
#include "zf_box.h"
#include "zf_card_io.h"
#include "zf_bridge.h"
#include "zf_face_engine.h"
#include "zf_face_gallery.h"
#include "zf_face_img.h"
#include "zf_frame.h"
#include "zf_reid.h"

static int g_checks = 0;
#define CHECK(cond)                                                           \
    do {                                                                      \
        ++g_checks;                                                           \
        if (!(cond)) {                                                        \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);  \
            return 1;                                                         \
        }                                                                     \
    } while (0)

static void put_u32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xffu);
    p[1] = (uint8_t)((v >> 8) & 0xffu);
    p[2] = (uint8_t)((v >> 16) & 0xffu);
    p[3] = (uint8_t)((v >> 24) & 0xffu);
}

static int test_crc32(void)
{
    static const uint8_t check_vec[9] = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};
    CHECK(faceprio_crc32(check_vec, 9u) == UINT32_C(0xCBF43926));
    return 0;
}

static int test_cfg_codec(void)
{
    ExtFacePrioCfg c, parsed;
    uint8_t raw[64];
    uint32_t i;

    faceprio_cfg_default(&c);
    CHECK(c.magic == EXT_FACEPRIO_CFG_MAGIC);
    CHECK(c.version == EXT_FACEPRIO_CFG_VERSION);
    CHECK(c.bytes == EXT_FACEPRIO_CFG_BYTES);
    CHECK(c.mode == (uint8_t)Z8_FP_MODE_OFF);
    CHECK(c.blue_box_on == 1u);
    CHECK(c.sensitivity == (uint8_t)Z8_FP_SENS_STANDARD);
    CHECK(c.multi_vip_policy == (uint8_t)Z8_FP_VIP_POLICY_ORDER);
    CHECK(c.hotkey_btn == (uint8_t)Z8_FP_HOTKEY_OFF);
    CHECK(c.confirm_frames == (uint8_t)Z8_FP_DEFAULT_CONFIRM_FRAMES);
    CHECK(c.hold_frames == (uint8_t)Z8_FP_DEFAULT_HOLD_FRAMES);
    CHECK(c.reserved[0] == 0u && c.reserved[1] == 1u && c.reserved[2] == 0u);
    CHECK(faceprio_cfg_valid(&c) == 1);

    faceprio_cfg_finalize(&c, 42u);
    CHECK(c.seq == 42u && faceprio_cfg_valid(&c) == 1);

    c.sensitivity ^= 1u;
    CHECK(faceprio_cfg_valid(&c) == 0);
    faceprio_cfg_finalize(&c, 42u);
    CHECK(faceprio_cfg_valid(&c) == 1);

    memcpy(raw, &c, sizeof(raw));
    CHECK(faceprio_cfg_parse(&parsed, raw) == 1);
    CHECK(memcmp(&parsed, &c, sizeof(c)) == 0);
    raw[20] ^= 0x40u;
    CHECK(faceprio_cfg_parse(&parsed, raw) == 0);

    /* finalize sanitizes out-of-range values and clears reserved tail */
    memset(&c, 0xAA, sizeof(c));
    c.mode = 99u;
    c.blue_box_on = 7u;
    c.sensitivity = 9u;
    c.multi_vip_policy = 5u;
    c.hotkey_btn = 2u;
    c.confirm_frames = 0u;
    c.hold_frames = 250u;
    c.reserved0 = 3u;
    c.reserved[0] = 9u;
    c.reserved[1] = 0u;
    c.reserved[2] = 9u;
    c.reserved[4] = 0x77u; /* preserved f2 keymap byte */
    faceprio_cfg_finalize(&c, 7u);
    CHECK(c.mode == (uint8_t)Z8_FP_MODE_OFF);
    CHECK(c.blue_box_on == 1u);
    CHECK(c.sensitivity == (uint8_t)Z8_FP_SENS_STANDARD);
    CHECK(c.multi_vip_policy == (uint8_t)Z8_FP_VIP_POLICY_ORDER);
    CHECK(c.hotkey_btn == (uint8_t)Z8_FP_HOTKEY_OFF);
    CHECK(c.confirm_frames == (uint8_t)Z8_FP_DEFAULT_CONFIRM_FRAMES);
    CHECK(c.hold_frames == (uint8_t)Z8_FP_DEFAULT_HOLD_FRAMES);
    CHECK(c.reserved0 == 0u);
    CHECK(c.reserved[0] == 0u && c.reserved[1] == 1u && c.reserved[2] == 0u);
    CHECK(c.reserved[4] == 0x77u);
    for (i = 12u; i < sizeof(c.reserved); ++i) {
        CHECK(c.reserved[i] == 0u);
    }
    CHECK(faceprio_cfg_valid(&c) == 1);

    /* UI choice index <-> on-card mode value */
    CHECK(faceprio_mode_from_choice(0u) == (uint8_t)Z8_FP_MODE_OFF);
    CHECK(faceprio_mode_from_choice(1u) == (uint8_t)Z8_FP_MODE_REID);
    CHECK(faceprio_mode_from_choice(2u) == (uint8_t)Z8_FP_MODE_LEFTMOST);
    CHECK(faceprio_mode_from_choice(3u) == (uint8_t)Z8_FP_MODE_RIGHTMOST);
    for (i = 0u; i < 4u; ++i) {
        CHECK(faceprio_mode_to_choice(faceprio_mode_from_choice(i)) == i);
    }
    return 0;
}

static int test_cfg_slot_and_paths(void)
{
    ExtFacePrioCfg c0, c1, out;
    uint32_t slot = 99u;
    const char *p;

    faceprio_cfg_default(&c0);
    faceprio_cfg_default(&c1);
    faceprio_cfg_finalize(&c0, 5u);
    faceprio_cfg_finalize(&c1, 7u);
    CHECK(faceprio_cfg_pick(&c0, &c1, &out, &slot) == 1);
    CHECK(slot == 1u && out.seq == 7u);
    faceprio_cfg_finalize(&c0, 9u);
    CHECK(faceprio_cfg_pick(&c0, &c1, &out, &slot) == 1);
    CHECK(slot == 0u && out.seq == 9u);
    CHECK(faceprio_cfg_pick(NULL, &c1, &out, &slot) == 1 && slot == 1u && out.seq == 7u);
    CHECK(faceprio_cfg_pick(&c0, NULL, &out, &slot) == 1 && slot == 0u && out.seq == 9u);
    c1.seq = 11u; /* stale CRC -> treated as invalid */
    CHECK(faceprio_cfg_valid(&c1) == 0);
    CHECK(faceprio_cfg_pick(&c0, &c1, &out, &slot) == 1 && slot == 0u && out.seq == 9u);
    CHECK(faceprio_cfg_pick(NULL, NULL, &out, &slot) == 0);
    CHECK(faceprio_cfg_write_slot(0u, 0u) == 0u);
    CHECK(faceprio_cfg_write_slot(1u, 0u) == 1u);
    CHECK(faceprio_cfg_write_slot(1u, 1u) == 0u);
    p = faceprio_model_path(FACEPRIO_MODEL_FACENP, 0u);
    CHECK(p != NULL && strstr(p, "FACENP.BIN") != NULL);
    CHECK(faceprio_model_path(FACEPRIO_MODEL_FACENP, 1u) == NULL);
    p = faceprio_model_path(FACEPRIO_MODEL_A1A, 0u);
    CHECK(p != NULL && strstr(p, "NIKON") != NULL && strstr(p, "ARCINT8.BIN") != NULL);
    p = faceprio_model_path(FACEPRIO_MODEL_A1A, 1u);
    CHECK(p != NULL && strstr(p, "FACEMDL_A1A_V2.BIN") != NULL);
    p = faceprio_model_path(FACEPRIO_MODEL_A1A, 2u);
    CHECK(p != NULL && strstr(p, "FACEMDL_A1A.BIN") != NULL);
    p = faceprio_model_path(FACEPRIO_MODEL_A1A, 5u);
    CHECK(p != NULL && strstr(p, "FACEA1A.BIN") != NULL);
    CHECK(faceprio_model_path(FACEPRIO_MODEL_A1A, FACEPRIO_MODEL_PATH_ALTS) == NULL);
    p = faceprio_model_path(FACEPRIO_MODEL_LAND5, 0u);
    CHECK(p != NULL && strstr(p, "NIKON") != NULL && strstr(p, "L5NET.BIN") != NULL);
    p = faceprio_model_path(FACEPRIO_MODEL_LAND5, 1u);
    CHECK(p != NULL && strstr(p, "LAND5MDL_V2.BIN") != NULL);
    p = faceprio_model_path(FACEPRIO_MODEL_LAND5, 2u);
    CHECK(p != NULL && strstr(p, "LAND5MDL.BIN") != NULL);
    p = faceprio_model_path(FACEPRIO_MODEL_LAND5, 5u);
    CHECK(p != NULL && strstr(p, "LAND5.BIN") != NULL);
    CHECK(faceprio_model_path(FACEPRIO_MODEL_BODYNP, 1u) == NULL);
    CHECK(faceprio_model_path(99u, 0u) == NULL);
    return 0;
}

static void make_unit_vec(int8_t out[128], int sign_a, int sign_b)
{
    memset(out, 0, 128u);
    for (int i = 0; i < 64; ++i) {
        out[i] = (int8_t)(sign_a * 11);
    }
    for (int i = 64; i < 128; ++i) {
        out[i] = (int8_t)(sign_b * 11);
    }
}

static int test_gallery_v2(void)
{
    static Z8FaceGalleryV2 gal;
    static Z8FaceGalleryV2 parsed;
    static uint8_t raw[sizeof(Z8FaceGalleryV2)];
    int8_t p0_fn[128], p0_a1a[128], p1_fn[128], p1_a1a[128], ambig_fn[128];
    z8_face_v2_match_t m;

    z8_face_gallery_v2_init(&gal, 128u, UINT32_C(0x464E5033));
    make_unit_vec(p0_fn, +1, +1);
    make_unit_vec(p0_a1a, +1, -1);
    make_unit_vec(p1_fn, -1, +1);
    make_unit_vec(p1_a1a, -1, -1);
    CHECK(z8_face_gallery_v2_upsert_dual(&gal, 0u, p0_fn, p0_a1a, NULL, 0u) == 1);
    CHECK(z8_face_gallery_v2_upsert_dual(&gal, 1u, p1_fn, p1_a1a, NULL, 0u) == 1);
    z8_face_gallery_v2_seal_crc(&gal);
    CHECK(z8_face_gallery_v2_verify_crc(&gal) == 1);

    z8_face_gallery_v2_match_backend(&gal, p0_fn, Z8_FACE_TAG_BACKEND_FACENP, 15073, 2621, &m);
    CHECK(m.person_idx == 0 && m.best_sim_q15 > 30000);
    z8_face_gallery_v2_match_backend(&gal, p0_a1a, Z8_FACE_TAG_BACKEND_A1A, 15073, 2621, &m);
    CHECK(m.person_idx == 0 && m.best_sim_q15 > 30000);
    z8_face_gallery_v2_match_backend(&gal, p0_a1a, Z8_FACE_TAG_BACKEND_FACENP, 15073, 2621, &m);
    CHECK(m.person_idx == -1);

    memset(ambig_fn, 0, sizeof(ambig_fn));
    for (int i = 64; i < 128; ++i) {
        ambig_fn[i] = 16;
    }
    z8_face_gallery_v2_match_backend(&gal, ambig_fn, Z8_FACE_TAG_BACKEND_FACENP, 15073, 2621, &m);
    CHECK(m.person_idx == -1);

    memcpy(raw, &gal, sizeof(raw));
    CHECK(faceprio_gallery_parse(&parsed, raw, (uint32_t)sizeof(raw)) == 1);
    CHECK(faceprio_gallery_person_count(&parsed) == 2u);
    raw[200] ^= 1u;
    CHECK(faceprio_gallery_parse(&parsed, raw, (uint32_t)sizeof(raw)) == 0);
    return 0;
}

static int test_vault(void)
{
    static Z8FaceVault v;
    static Z8FaceVault parsed;
    static uint8_t raw[sizeof(Z8FaceVault)];
    static uint16_t thumb[Z8_FACE_THUMB_PIXELS];
    static uint8_t bmp[Z8_FACE_BMP24_BYTES];
    Z8FaceSampleMeta meta;
    uint32_t i;
    uint32_t rc;

    z8_face_vault_init(&v);
    CHECK(v.hdr.magic == Z8_FACE_VAULT_MAGIC);
    CHECK(v.hdr.total_bytes == (uint32_t)sizeof(Z8FaceVault));
    CHECK(z8_face_vault_verify_crc(&v) == 1);

    memset(&meta, 0, sizeof(meta));
    meta.valid = 1u;
    meta.source = Z8_FSRC_FRONT;
    meta.focus_flags = Z8_FSF_HAS_FACENP | Z8_FSF_HW_EYE_LOCK | Z8_FSF_BOTH_EYES |
                       Z8_FSF_OCCL_PASS;
    meta.sharpness = 500u;
    meta.face_px = 120u;
    meta.anchor_sim_q15 = 32767;
    meta.hw_eye_cnt = 2u;
    meta.eye_std_min = 20u;
    for (i = 0u; i < Z8_FACE_THUMB_PIXELS; ++i) {
        thumb[i] = (uint16_t)((i * 31u) & 0xffffu);
    }
    CHECK(z8_face_vault_record_sample(&v, 0u, 0u, &meta, thumb) == 1);
    CHECK(z8_face_vault_verify_crc(&v) == 1);
    CHECK(v.entries[0][0].meta.quality_grade == Z8_FGRADE_EXCELLENT);
    CHECK(v.hdr.seq == 1u && v.hdr.capture_seq == 1u);

    memcpy(raw, &v, sizeof(raw));
    CHECK(faceprio_vault_parse(&parsed, raw, (uint32_t)sizeof(raw)) == 1);
    CHECK(memcmp(parsed.entries[0][0].rgb565, thumb, sizeof(thumb)) == 0);
    raw[1000] ^= 0x20u;
    CHECK(faceprio_vault_parse(&parsed, raw, (uint32_t)sizeof(raw)) == 0);

    rc = z8_face_vault_encode_bmp24(thumb, bmp);
    CHECK(rc == Z8_FACE_BMP24_BYTES);
    CHECK(bmp[0] == 'B' && bmp[1] == 'M');
    CHECK(bmp[14] == 40u && bmp[18] == 64u && bmp[22] == 64u && bmp[28] == 24u);
    return 0;
}

static int test_model_probe(void)
{
    faceprio_model_probe_t pr;
    uint8_t hdr[256];
    uint8_t m[64];

    memset(hdr, 0, sizeof(hdr));
    put_u32(hdr + 0x00, Z8_FACENP_MAGIC);
    put_u32(hdr + 0x04, Z8_FACENP_V2_VERSION);
    put_u32(hdr + 0x0C, 0x130000u);
    put_u32(hdr + 0x18, 0x100u);
    put_u32(hdr + 0x1C, 0x1000u);
    put_u32(hdr + 0x20, 0x20000u);
    put_u32(hdr + 0x24, Z8_FACENP_REG1_EXACT_BYTES);
    put_u32(hdr + 0x28, 0x30000u);
    put_u32(hdr + 0x2C, Z8_FACENP_REG2_EXACT_BYTES);
    put_u32(hdr + 0x30, 0x80000u);
    put_u32(hdr + 0x34, 0x1000u);
    put_u32(hdr + 0x58, 0x12345678u);
    put_u32(hdr + 0x14, z8_facenp_crc32(hdr, 256u));
    CHECK(faceprio_model_probe(FACEPRIO_MODEL_FACENP, hdr, 256u, &pr) == 1);
    CHECK(pr.present == 1u && pr.valid == 1u);
    CHECK(pr.total_bytes == 0x130000u && pr.fingerprint == 0x12345678u);
    hdr[0] ^= 1u;
    CHECK(faceprio_model_probe(FACEPRIO_MODEL_FACENP, hdr, 256u, &pr) == 0);
    CHECK(pr.present == 0u && pr.valid == 0u);

    memset(m, 0, sizeof(m));
    put_u32(m + 0, Z8_A1A_MODEL_MAGIC);
    put_u32(m + 4, Z8_A1A_MODEL_VERSION);
    put_u32(m + 8, 0xA1A12345u);
    put_u32(m + 12, (uint32_t)sizeof(z8_a1a_model_t));
    CHECK(faceprio_model_probe(FACEPRIO_MODEL_A1A, m, sizeof(m), &pr) == 1);
    CHECK(pr.valid == 1u && pr.total_bytes == 106592u && pr.fingerprint == 0xA1A12345u);
    put_u32(m + 12, 100u);
    CHECK(faceprio_model_probe(FACEPRIO_MODEL_A1A, m, sizeof(m), &pr) == 0);
    CHECK(pr.present == 1u && pr.valid == 0u);

    memset(m, 0, sizeof(m));
    put_u32(m + 0, Z8_LAND5_MAGIC);
    put_u32(m + 4, Z8_LAND5_VERSION);
    put_u32(m + 8, 0x5555AAAAu);
    put_u32(m + 12, (uint32_t)sizeof(z8_land5_model_t));
    CHECK(faceprio_model_probe(FACEPRIO_MODEL_LAND5, m, sizeof(m), &pr) == 1);
    CHECK(pr.valid == 1u && pr.total_bytes == 29984u);

    {
        z8_bodynp_hdr_t bh;
        memset(&bh, 0, sizeof(bh));
        bh.magic = Z8_BODYNP_MAGIC;
        bh.version = Z8_BODYNP_VERSION;
        bh.crc32 = 0xdeadbeefu;
        bh.total_bytes = 100000u;
        bh.in_w = 48u;
        bh.in_h = 96u;
        bh.emb_dim = 64u;
        bh.flags = 0u;
        CHECK(faceprio_model_probe(FACEPRIO_MODEL_BODYNP, (const uint8_t *)&bh,
                                   (uint32_t)sizeof(bh), &pr) == 1);
        CHECK(pr.valid == 1u && pr.total_bytes == 100000u && pr.fingerprint == 0xdeadbeefu);
        bh.in_h = 64u;
        CHECK(faceprio_model_probe(FACEPRIO_MODEL_BODYNP, (const uint8_t *)&bh,
                                   (uint32_t)sizeof(bh), &pr) == 0);
        CHECK(pr.present == 1u && pr.valid == 0u);
    }
    CHECK(faceprio_model_probe(FACEPRIO_MODEL_COUNT, hdr, 256u, &pr) == 0);
    return 0;
}

static p0_face_obs_t make_fsm_obs(int32_t gid, uint16_t gen16, int16_t cx, int16_t cy,
                                  int16_t fused, int16_t fn_sim, int16_t a1a_sim,
                                  int8_t person, uint8_t has_probe, uint32_t fid, uint64_t ts)
{
    p0_face_obs_t o;
    memset(&o, 0, sizeof(o));
    o.gid = gid;
    o.gen16 = gen16;
    o.cv_cx = cx;
    o.cv_cy = cy;
    o.cv_w = 48;
    o.cv_h = 48;
    o.lv_w = 128;
    o.lv_h = 128;
    o.iod_lv_px = 40;
    o.fused_sim_q15 = fused;
    o.second_sim_q15 = P0_REID_SIM_INVALID;
    o.fn_sim_q15 = fn_sim;
    o.a1a_sim_q15 = a1a_sim;
    o.top_person = person;
    o.prio_rank = 0u;
    o.has_probe = has_probe;
    o.a1a_checked = (a1a_sim > P0_REID_SIM_INVALID) ? 1u : 0u;
    o.has_5pt_align = 1u;
    o.probe_fid = fid;
    o.probe_ts_us = ts;
    return o;
}

static int test_p0_fsm(void)
{
    p0_reid_fsm_ctx_t fsm;
    p0_tick_out_t out;
    p0_face_obs_t faces[2];
    p0_tick_in_t in;
    uint64_t now = 1000000ULL;
    uint32_t fid = 100u;

    p0_reid_fsm_init(&fsm, NULL);
    /* one strong VIP frame -> locked on gid=1 */
    now += 33000ULL;
    ++fid;
    faces[0] = make_fsm_obs(1, 10u, 100, 128, 26000, 26000, 26000, 0, 1u, fid, now);
    memset(&in, 0, sizeof(in));
    in.now_us = now;
    in.frame_id = fid;
    in.lv_frame_w = 1024u;
    in.cv_frame_w = 384u;
    in.gyro_state = P0_GYRO_STATIC;
    in.face_count = 1u;
    in.faces = faces;
    p0_reid_fsm_step(&fsm, &in, &out);
    CHECK(out.state == (uint8_t)P0_STATE_LOCKED);
    CHECK(out.active_gid == 1);
    CHECK(out.blue_box_authorized == 1u);

    /* empty scene -> unlocked and no blue box */
    p0_reid_fsm_reset(&fsm);
    now += 33000ULL;
    ++fid;
    in.now_us = now;
    in.frame_id = fid;
    in.face_count = 0u;
    in.faces = NULL;
    p0_reid_fsm_step(&fsm, &in, &out);
    CHECK(out.state == (uint8_t)P0_STATE_UNLOCKED);
    CHECK(out.blue_box_authorized == 0u);
    return 0;
}


/* ------------------------------------------------------------------ */
/* Zf bridge: SelectionList validation + LEFTMOST/RIGHTMOST rank swap  */
/* ------------------------------------------------------------------ */
static z8_subject_db_t g_br_db;
static uint32_t g_br_orig_calls;
static uint32_t g_br_orig_msg;
static void *g_br_orig_sl;
static uint64_t g_br_orig_ret;
static int g_br_fill_mode; /* 0 none, 1 fill leftmost scenario, 2 fill invalid list  */

static void br_db_reset(void)
{
    uint32_t g, c;
    memset(&g_br_db, 0, sizeof(g_br_db));
    for (g = 0u; g < Z8_MAX_GROUPS; ++g) {
        for (c = 0u; c < Z8_NUM_CATEGORIES; ++c) {
            g_br_db.groups[g].part_slot[c] = (int8_t)-1;
        }
    }
}

static void br_db_add_face(int32_t gid, int16_t cx, int16_t cy, int16_t w, int16_t h)
{
    z8_subject_group_t *grp;
    z8_subject_part_t *part;
    if (gid < 0 || gid >= (int32_t)Z8_MAX_GROUPS) {
        return;
    }
    grp = &g_br_db.groups[gid];
    grp->state = (uint32_t)Z8_SUBJ_STATE_ACTIVE;
    grp->group_id = gid;
    grp->all_parts_expired = 0u;
    grp->part_slot[Z8_CAT_FACE_IND] = (int8_t)gid;
    part = &g_br_db.banks[Z8_CAT_FACE_IND].parts[(uint32_t)gid];
    part->state = (uint32_t)Z8_SUBJ_STATE_ACTIVE;
    part->expired_flag = 0u;
    part->pos_src_mode = (uint32_t)Z8_COORD_SRC_TRACKED;
    part->size_src_mode = (uint32_t)Z8_COORD_SRC_TRACKED;
    part->trk_cx = cx;
    part->trk_cy = cy;
    part->trk_w = w;
    part->trk_h = h;
}


static void br_db_add_head(int32_t gid, int16_t cx, int16_t cy, int16_t w, int16_t h)
{
    z8_subject_group_t *grp;
    z8_subject_part_t *part;
    if (gid < 0 || gid >= (int32_t)Z8_MAX_GROUPS) {
        return;
    }
    grp = &g_br_db.groups[gid];
    grp->part_slot[Z8_CAT_HEAD_IND] = (int8_t)gid;
    part = &g_br_db.banks[Z8_CAT_HEAD_IND].parts[(uint32_t)gid];
    part->state = (uint32_t)Z8_SUBJ_STATE_ACTIVE;
    part->expired_flag = 0u;
    part->pos_src_mode = (uint32_t)Z8_COORD_SRC_TRACKED;
    part->size_src_mode = (uint32_t)Z8_COORD_SRC_TRACKED;
    part->trk_cx = cx;
    part->trk_cy = cy;
    part->trk_w = w;
    part->trk_h = h;
}

static void br_sl_reset(z8_selection_list_t *sl)
{
    memset(sl, 0, sizeof(*sl));
}

static void br_sl_add(z8_selection_list_t *sl, int idx, uint32_t am, int32_t gid,
                      int32_t input_cat, uint32_t rank, uint32_t prio,
                      int16_t rect_x, int16_t rect_w)
{
    z8_selection_entry_t *e = &sl->entries[idx];
    memset(e, 0, sizeof(*e));
    e->action_mode = am;
    e->group_id = gid;
    e->input_cat = input_cat;
    e->selection_rank = rank;
    e->selected_part_cat = 5; /* sentinel so the -1 write is observable */
    e->priority_flag = prio;
    e->rect_x = rect_x;
    e->rect_w = rect_w;
    e->rect_h = 16;
    if (sl->count < (int32_t)(idx + 1)) {
        sl->count = (int32_t)(idx + 1);
    }
}

static int br_only_allowed_fields_changed(const z8_selection_list_t *a,
                                          const z8_selection_list_t *b,
                                          int old_idx, int target_idx)
{
    const uint8_t *pa = (const uint8_t *)a;
    const uint8_t *pb = (const uint8_t *)b;
    uint32_t off;
    for (off = 0u; off < (uint32_t)sizeof(*a); ++off) {
        uint32_t rel;
        int ok = 0;
        if (pa[off] == pb[off]) {
            continue;
        }
        if (old_idx >= 0) {
            uint32_t base = 0x04u + (uint32_t)old_idx * 0x5Cu;
            rel = off - base;
            if (off >= base + 0x38u && off < base + 0x3Cu) ok = 1;
            if (off >= base + 0x50u && off < base + 0x54u) ok = 1;
        }
        {
            uint32_t base = 0x04u + (uint32_t)target_idx * 0x5Cu;
            if (off >= base + 0x38u && off < base + 0x40u) ok = 1;
            if (off >= base + 0x50u && off < base + 0x54u) ok = 1;
        }
        if (!ok) {
            return 0;
        }
    }
    return 1;
}

static uint64_t br_fake_orig(uint32_t msg_id, void *sl_raw)
{
    g_br_orig_calls++;
    g_br_orig_msg = msg_id;
    g_br_orig_sl = sl_raw;
    if (msg_id == ZF_BR_MSG_REQ_SELECT && sl_raw && g_br_fill_mode == 1) {
        z8_selection_list_t *sl = (z8_selection_list_t *)sl_raw;
        br_sl_reset(sl);
        br_sl_add(sl, 0, 1u, 1, 0, (uint32_t)Z8_RANK_PRIMARY, 1u, 0, 0);
        br_sl_add(sl, 1, 1u, 0, 0, (uint32_t)Z8_RANK_SECONDARY, 0u, 0, 0);
        br_sl_add(sl, 2, 1u, 2, 0, (uint32_t)Z8_RANK_CANDIDATE, 0u, 0, 0);
    } else if (msg_id == ZF_BR_MSG_REQ_SELECT && sl_raw && g_br_fill_mode == 2) {
        z8_selection_list_t *sl = (z8_selection_list_t *)sl_raw;
        br_sl_reset(sl);
        br_sl_add(sl, 0, 1u, 0, 0, (uint32_t)Z8_RANK_PRIMARY, 1u, 0, 0);
        br_sl_add(sl, 1, 1u, 1, 0, (uint32_t)Z8_RANK_PRIMARY, 1u, 0, 0);
    } else if (msg_id == ZF_BR_MSG_REQ_SELECT && sl_raw && g_br_fill_mode == 3) {
        z8_selection_list_t *sl = (z8_selection_list_t *)sl_raw;
        br_sl_reset(sl);
        br_sl_add(sl, 0, 1u, 1, 0, (uint32_t)Z8_RANK_PRIMARY, 1u, 0, 0);
        br_sl_add(sl, 1, 0u, 2, 0, (uint32_t)Z8_RANK_CANDIDATE, 0u, 0, 0);
        br_sl_add(sl, 2, 1u, 0, 0, (uint32_t)Z8_RANK_CANDIDATE, 0u, 0, 0);
    }
    return g_br_orig_ret;
}

static int test_bridge_mode_predicate(void)
{
    /* v2.3: poll() installs the [cv_self+0x40] hook for L/R AND REID. */
    CHECK(zf_bridge_mode_wants_hook((uint32_t)Z8_FP_MODE_OFF) == 0);
    CHECK(zf_bridge_mode_wants_hook((uint32_t)Z8_FP_MODE_LEFTMOST) == 1);
    CHECK(zf_bridge_mode_wants_hook((uint32_t)Z8_FP_MODE_RIGHTMOST) == 1);
    CHECK(zf_bridge_mode_wants_hook((uint32_t)Z8_FP_MODE_REID) == 1);
    CHECK(zf_bridge_mode_wants_hook(4u) == 0);
    CHECK(zf_bridge_mode_wants_hook(0xFFFFFFFFu) == 0);
    return 0;
}

static int test_bridge_caller_gate(void)
{
    zf_bridge_ctx_t ctx;
    z8_selection_list_t sl;
    uint64_t r;

    zf_bridge_reset(&ctx);
    br_db_reset();
    br_db_add_face(0, 100, 50, 20, 20);
    br_db_add_face(1, 300, 50, 20, 20);
    br_db_add_face(2, 200, 50, 20, 20);
    g_br_db.frame_id = 100u;
    g_br_orig_ret = 0x1234ULL;
    g_br_fill_mode = 1;
    atomic_store_explicit(&ctx.mode, (uint32_t)Z8_FP_MODE_LEFTMOST, memory_order_relaxed);
    atomic_store_explicit(&ctx.db_ptr, (uintptr_t)&g_br_db, memory_order_relaxed);

    /* legacy wrapper (caller 0) applies policy */
    br_sl_reset(&sl);
    r = zf_bridge_dispatch(&ctx, br_fake_orig, ZF_BR_MSG_REQ_SELECT, &sl);
    CHECK(r == 0x1234ULL);
    CHECK(sl.entries[1].group_id == 0 && sl.entries[1].selection_rank == (uint32_t)Z8_RANK_PRIMARY);
    CHECK(atomic_load_explicit(&ctx.last_why, memory_order_relaxed) == ZF_BR_WHY_APPLIED);

    /* commit-path caller 0x40fb0e78 applies policy */
    {
        uint32_t applied_before = atomic_load_explicit(&ctx.applied, memory_order_relaxed);
        br_sl_reset(&sl);
        r = zf_bridge_dispatch_with_caller(&ctx, br_fake_orig, ZF_BR_MSG_REQ_SELECT, &sl,
                                           (uintptr_t)ZF_BR_COMMIT_CALLER_RET);
        CHECK(r == 0x1234ULL);
        CHECK(sl.entries[1].group_id == 0 && sl.entries[1].selection_rank == (uint32_t)Z8_RANK_PRIMARY);
        CHECK(atomic_load_explicit(&ctx.last_why, memory_order_relaxed) == ZF_BR_WHY_APPLIED);
        CHECK(atomic_load_explicit(&ctx.applied, memory_order_relaxed) == applied_before + 1u);

        /* no-commit caller FUN_40fb2aac (0x40fb2aec): orig called, SL untouched */
        g_br_orig_calls = 0u;
        br_sl_reset(&sl);
        r = zf_bridge_dispatch_with_caller(&ctx, br_fake_orig, ZF_BR_MSG_REQ_SELECT, &sl,
                                           (uintptr_t)ZF_BR_NONCOMMIT_CALLER_RET);
        CHECK(r == 0x1234ULL && g_br_orig_calls == 1u);
        CHECK(sl.entries[0].group_id == 1 && sl.entries[0].selection_rank == (uint32_t)Z8_RANK_PRIMARY);
        CHECK(sl.entries[1].group_id == 0 && sl.entries[1].selection_rank == (uint32_t)Z8_RANK_SECONDARY);
        CHECK(sl.entries[2].selection_rank == (uint32_t)Z8_RANK_CANDIDATE);
        CHECK(atomic_load_explicit(&ctx.last_why, memory_order_relaxed) == ZF_BR_WHY_FOREIGN_CALLER);
        CHECK(atomic_load_explicit(&ctx.applied, memory_order_relaxed) == applied_before + 1u);

        /* unknown nonzero caller also passes through */
        g_br_orig_calls = 0u;
        br_sl_reset(&sl);
        r = zf_bridge_dispatch_with_caller(&ctx, br_fake_orig, ZF_BR_MSG_REQ_SELECT, &sl,
                                           (uintptr_t)0x12345678u);
        CHECK(r == 0x1234ULL && g_br_orig_calls == 1u);
        CHECK(sl.entries[0].group_id == 1 && sl.entries[0].selection_rank == (uint32_t)Z8_RANK_PRIMARY);
        CHECK(atomic_load_explicit(&ctx.last_why, memory_order_relaxed) == ZF_BR_WHY_FOREIGN_CALLER);
    }
    return 0;
}

static int test_bridge_policy(void)
{
    z8_selection_list_t sl, before;
    int rc;

    br_db_reset();
    br_db_add_face(0, 100, 50, 20, 20);
    br_db_add_face(1, 300, 50, 20, 20);
    br_db_add_face(2, 200, 50, 20, 20);

    /* Leftmost: primary gid1 (cx300), secondary gid0 (cx100), cand gid2 (cx200) */
    br_sl_reset(&sl);
    br_sl_add(&sl, 0, 1u, 1, 0, (uint32_t)Z8_RANK_PRIMARY, 1u, 0, 0);
    br_sl_add(&sl, 1, 1u, 0, 0, (uint32_t)Z8_RANK_SECONDARY, 0u, 0, 0);
    br_sl_add(&sl, 2, 1u, 2, 0, (uint32_t)Z8_RANK_CANDIDATE, 0u, 0, 0);
    memcpy(&before, &sl, sizeof(sl));
    rc = zf_bridge_apply_extreme_policy(&sl, &g_br_db, 0);
    CHECK(rc == ZF_BR_POLICY_APPLIED);
    CHECK(sl.entries[1].selection_rank == (uint32_t)Z8_RANK_PRIMARY);
    CHECK(sl.entries[1].priority_flag == 1u);
    CHECK(sl.entries[1].selected_part_cat == (int32_t)Z8_CAT_NONE);
    CHECK(sl.entries[0].selection_rank == (uint32_t)Z8_RANK_SECONDARY);
    CHECK(sl.entries[0].priority_flag == 0u);
    CHECK(sl.entries[2].selection_rank == (uint32_t)Z8_RANK_CANDIDATE);
    CHECK(sl.entries[2].priority_flag == 0u);
    CHECK(zf_bridge_list_valid(&sl) == 1);
    CHECK(br_only_allowed_fields_changed(&before, &sl, 0, 1) == 1);

    /* Rightmost: primary gid0 (cx100), secondary gid1 (cx300) -> swap */
    br_sl_reset(&sl);
    br_sl_add(&sl, 0, 1u, 0, 0, (uint32_t)Z8_RANK_PRIMARY, 1u, 0, 0);
    br_sl_add(&sl, 1, 1u, 1, 0, (uint32_t)Z8_RANK_SECONDARY, 0u, 0, 0);
    memcpy(&before, &sl, sizeof(sl));
    rc = zf_bridge_apply_extreme_policy(&sl, &g_br_db, 1);
    CHECK(rc == ZF_BR_POLICY_APPLIED);
    CHECK(sl.entries[1].selection_rank == (uint32_t)Z8_RANK_PRIMARY);
    CHECK(sl.entries[0].selection_rank == (uint32_t)Z8_RANK_SECONDARY);
    CHECK(zf_bridge_list_valid(&sl) == 1);
    CHECK(br_only_allowed_fields_changed(&before, &sl, 0, 1) == 1);

    /* already primary -> no change */
    memcpy(&before, &sl, sizeof(sl));
    rc = zf_bridge_apply_extreme_policy(&sl, &g_br_db, 1);
    CHECK(rc == ZF_BR_POLICY_ALREADY_PRIMARY);
    CHECK(memcmp(&before, &sl, sizeof(sl)) == 0);

    /* tie-break and secondary-count rule: 2 secondaries, target candidate */
    br_sl_reset(&sl);
    br_sl_add(&sl, 0, 1u, 1, 0, (uint32_t)Z8_RANK_PRIMARY, 1u, 0, 0); /* cx300 */
    br_sl_add(&sl, 1, 1u, 2, 0, (uint32_t)Z8_RANK_SECONDARY, 0u, 0, 0); /* cx200 */
    br_sl_add(&sl, 2, 1u, 3, 0, (uint32_t)Z8_RANK_SECONDARY, 0u, 0, 0);
    br_db_add_face(3, 50, 50, 20, 20);
    /* leftmost target = gid3 (rank secondary) -> old primary drops to secondary */
    rc = zf_bridge_apply_extreme_policy(&sl, &g_br_db, 0);
    CHECK(rc == ZF_BR_POLICY_APPLIED);
    CHECK(sl.entries[2].selection_rank == (uint32_t)Z8_RANK_PRIMARY);
    CHECK(sl.entries[0].selection_rank == (uint32_t)Z8_RANK_SECONDARY);
    CHECK(sl.entries[1].selection_rank == (uint32_t)Z8_RANK_SECONDARY);
    CHECK(zf_bridge_list_valid(&sl) == 1);

    /* fallback to entry rect when db is NULL */
    br_sl_reset(&sl);
    br_sl_add(&sl, 0, 1u, 0, 0, (uint32_t)Z8_RANK_PRIMARY, 1u, 200, 20);
    br_sl_add(&sl, 1, 1u, 1, 0, (uint32_t)Z8_RANK_CANDIDATE, 0u, 50, 20);
    {
        z8_selection_entry_t *e = &sl.entries[1];
        int32_t cx = 0;
        CHECK(zf_bridge_resolve_face_cx(NULL, e, &cx) == 1 && cx == 60);
    }
    rc = zf_bridge_apply_extreme_policy(&sl, NULL, 0);
    CHECK(rc == ZF_BR_POLICY_APPLIED);
    CHECK(sl.entries[1].selection_rank == (uint32_t)Z8_RANK_PRIMARY);

    /* no human target -> NO_TARGET */
    br_sl_reset(&sl);
    br_sl_add(&sl, 0, 1u, 0, 8, (uint32_t)Z8_RANK_PRIMARY, 1u, 0, 0);
    rc = zf_bridge_apply_extreme_policy(&sl, NULL, 0);
    CHECK(rc == ZF_BR_POLICY_NO_TARGET);

    /* list validation failures */
    br_sl_reset(&sl);
    CHECK(zf_bridge_list_valid(&sl) == 0);
    sl.count = 33;
    CHECK(zf_bridge_list_valid(&sl) == 0);
    br_sl_reset(&sl);
    br_sl_add(&sl, 0, 3u, 0, 0, (uint32_t)Z8_RANK_PRIMARY, 1u, 0, 0);
    CHECK(zf_bridge_list_valid(&sl) == 0);
    br_sl_reset(&sl);
    br_sl_add(&sl, 0, 1u, 26, 0, (uint32_t)Z8_RANK_PRIMARY, 1u, 0, 0);
    CHECK(zf_bridge_list_valid(&sl) == 0);
    /* action 1 accepts group_id == -1 (create new group, commit 0x40fbe898) */
    br_sl_reset(&sl);
    br_sl_add(&sl, 0, 1u, -1, 0, (uint32_t)Z8_RANK_CANDIDATE, 0u, 0, 0);
    br_sl_add(&sl, 1, 1u, 0, 0, (uint32_t)Z8_RANK_PRIMARY, 1u, 0, 0);
    CHECK(zf_bridge_list_valid(&sl) == 1);
    /* action 0 / action 2 still reject negative group_id (unsigned compare) */
    br_sl_reset(&sl);
    br_sl_add(&sl, 0, 0u, -1, 0, (uint32_t)Z8_RANK_CANDIDATE, 0u, 0, 0);
    CHECK(zf_bridge_list_valid(&sl) == 0);
    br_sl_reset(&sl);
    br_sl_add(&sl, 0, 2u, -1, 0, (uint32_t)Z8_RANK_PRIMARY, 1u, 0, 0);
    CHECK(zf_bridge_list_valid(&sl) == 0);
    br_sl_reset(&sl);
    br_sl_add(&sl, 0, 1u, 0, 0, (uint32_t)Z8_RANK_PRIMARY, 1u, 0, 0);
    br_sl_add(&sl, 1, 1u, 1, 0, (uint32_t)Z8_RANK_PRIMARY, 1u, 0, 0);
    CHECK(zf_bridge_list_valid(&sl) == 0);
    br_sl_reset(&sl);
    br_sl_add(&sl, 0, 1u, 0, 0, (uint32_t)Z8_RANK_PRIMARY, 1u, 0, 0);
    CHECK(zf_bridge_list_valid(&sl) == 1);
    CHECK(zf_bridge_apply_extreme_policy(&sl, &g_br_db, 0) == ZF_BR_POLICY_ALREADY_PRIMARY);
    return 0;
}

static int test_bridge_dispatch(void)
{
    zf_bridge_ctx_t ctx;
    z8_selection_list_t sl, before;
    uint64_t r;

    zf_bridge_reset(&ctx);
    g_br_orig_calls = 0u;
    g_br_orig_msg = 0u;
    g_br_orig_sl = NULL;
    g_br_orig_ret = 0x1234ULL;
    g_br_fill_mode = 0;

    /* original == NULL is safe */
    br_sl_reset(&sl);
    CHECK(zf_bridge_dispatch(&ctx, NULL, ZF_BR_MSG_REQ_SELECT, &sl) == 0u);

    /* non-select message forwards once with identical args + return value */
    br_sl_reset(&sl);
    r = zf_bridge_dispatch(&ctx, br_fake_orig, 0x04150008u, &sl);
    CHECK(r == 0x1234ULL);
    CHECK(g_br_orig_calls == 1u && g_br_orig_msg == 0x04150008u && g_br_orig_sl == (void *)&sl);
    CHECK(sl.count == 0);

    /* OFF -> forwards, unchanged */
    atomic_store_explicit(&ctx.mode, (uint32_t)Z8_FP_MODE_OFF, memory_order_relaxed);
    br_sl_reset(&sl);
    br_sl_add(&sl, 0, 1u, 1, 0, (uint32_t)Z8_RANK_PRIMARY, 1u, 0, 0);
    br_sl_add(&sl, 1, 1u, 0, 0, (uint32_t)Z8_RANK_SECONDARY, 0u, 0, 0);
    memcpy(&before, &sl, sizeof(sl));
    g_br_orig_calls = 0u;
    r = zf_bridge_dispatch(&ctx, br_fake_orig, ZF_BR_MSG_REQ_SELECT, &sl);
    CHECK(r == 0x1234ULL && g_br_orig_calls == 1u);
    CHECK(memcmp(&before, &sl, sizeof(sl)) == 0);
    CHECK(atomic_load_explicit(&ctx.last_why, memory_order_relaxed) == ZF_BR_WHY_OFF);

    /* REID with no mailbox result -> original refill kept, no swap */
    atomic_store_explicit(&ctx.mode, (uint32_t)Z8_FP_MODE_REID, memory_order_relaxed);
    g_br_fill_mode = 1;
    br_sl_reset(&sl);
    g_br_orig_calls = 0u;
    r = zf_bridge_dispatch(&ctx, br_fake_orig, ZF_BR_MSG_REQ_SELECT, &sl);
    CHECK(r == 0x1234ULL && g_br_orig_calls == 1u);
    CHECK(sl.entries[0].group_id == 1 && sl.entries[0].selection_rank == (uint32_t)Z8_RANK_PRIMARY);
    CHECK(sl.entries[1].group_id == 0 && sl.entries[1].selection_rank == (uint32_t)Z8_RANK_SECONDARY);
    CHECK(atomic_load_explicit(&ctx.last_why, memory_order_relaxed) == ZF_BR_WHY_REID_PENDING);
    g_br_fill_mode = 0;
    memcpy(&before, &sl, sizeof(sl));

    /* stopping -> forwards unchanged even in LEFTMOST */
    atomic_store_explicit(&ctx.mode, (uint32_t)Z8_FP_MODE_LEFTMOST, memory_order_relaxed);
    atomic_store_explicit(&ctx.stopping, 1u, memory_order_relaxed);
    g_br_orig_calls = 0u;
    r = zf_bridge_dispatch(&ctx, br_fake_orig, ZF_BR_MSG_REQ_SELECT, &sl);
    CHECK(r == 0x1234ULL && g_br_orig_calls == 1u);
    CHECK(memcmp(&before, &sl, sizeof(sl)) == 0);
    CHECK(atomic_load_explicit(&ctx.last_why, memory_order_relaxed) == ZF_BR_WHY_STOPPING);
    atomic_store_explicit(&ctx.stopping, 0u, memory_order_relaxed);

    /* LEFTMOST + refill by original: swap is applied AFTER the original call */
    br_db_reset();
    br_db_add_face(0, 100, 50, 20, 20);
    br_db_add_face(1, 300, 50, 20, 20);
    br_db_add_face(2, 200, 50, 20, 20);
    atomic_store_explicit(&ctx.db_ptr, (uintptr_t)&g_br_db, memory_order_relaxed);
    atomic_store_explicit(&ctx.mode, (uint32_t)Z8_FP_MODE_LEFTMOST, memory_order_relaxed);
    g_br_fill_mode = 1;
    br_sl_reset(&sl);
    g_br_orig_calls = 0u;
    r = zf_bridge_dispatch(&ctx, br_fake_orig, ZF_BR_MSG_REQ_SELECT, &sl);
    CHECK(r == 0x1234ULL && g_br_orig_calls == 1u);
    CHECK(sl.count == 3);
    CHECK(sl.entries[1].group_id == 0);
    CHECK(sl.entries[1].selection_rank == (uint32_t)Z8_RANK_PRIMARY);
    CHECK(sl.entries[0].selection_rank == (uint32_t)Z8_RANK_SECONDARY);
    CHECK(atomic_load_explicit(&ctx.last_why, memory_order_relaxed) == ZF_BR_WHY_APPLIED);
    CHECK(atomic_load_explicit(&ctx.applied, memory_order_relaxed) == 1u);

    /* manual L/R yield: override==2 && reason==2 blocks the swap */
    {
        uint32_t applied_before = atomic_load_explicit(&ctx.applied, memory_order_relaxed);
        atomic_store_explicit(&ctx.manual_override, 2u, memory_order_relaxed);
        atomic_store_explicit(&ctx.manual_reason, 2u, memory_order_relaxed);
        atomic_store_explicit(&ctx.switch_cmd, 0u, memory_order_relaxed);
        g_br_fill_mode = 1;
        br_sl_reset(&sl);
        r = zf_bridge_dispatch(&ctx, br_fake_orig, ZF_BR_MSG_REQ_SELECT, &sl);
        CHECK(r == 0x1234ULL);
        CHECK(sl.entries[1].group_id == 0 && sl.entries[1].selection_rank == (uint32_t)Z8_RANK_SECONDARY);
        CHECK(sl.entries[0].group_id == 1 && sl.entries[0].selection_rank == (uint32_t)Z8_RANK_PRIMARY);
        CHECK(atomic_load_explicit(&ctx.last_why, memory_order_relaxed) == ZF_BR_WHY_MANUAL_YIELD);
        CHECK(atomic_load_explicit(&ctx.applied, memory_order_relaxed) == applied_before);

        /* explicit switch cmd 3 blocks; auto-keep (override=2, reason=0, cmd=0) does not */
        atomic_store_explicit(&ctx.manual_override, 0u, memory_order_relaxed);
        atomic_store_explicit(&ctx.manual_reason, 0u, memory_order_relaxed);
        atomic_store_explicit(&ctx.switch_cmd, 3u, memory_order_relaxed);
        br_sl_reset(&sl);
        r = zf_bridge_dispatch(&ctx, br_fake_orig, ZF_BR_MSG_REQ_SELECT, &sl);
        CHECK(atomic_load_explicit(&ctx.last_why, memory_order_relaxed) == ZF_BR_WHY_MANUAL_YIELD);
        CHECK(sl.entries[0].selection_rank == (uint32_t)Z8_RANK_PRIMARY);

        atomic_store_explicit(&ctx.manual_override, 2u, memory_order_relaxed);
        atomic_store_explicit(&ctx.manual_reason, 0u, memory_order_relaxed);
        atomic_store_explicit(&ctx.switch_cmd, 0u, memory_order_relaxed);
        br_sl_reset(&sl);
        r = zf_bridge_dispatch(&ctx, br_fake_orig, ZF_BR_MSG_REQ_SELECT, &sl);
        CHECK(atomic_load_explicit(&ctx.last_why, memory_order_relaxed) == ZF_BR_WHY_APPLIED);
        CHECK(sl.entries[1].selection_rank == (uint32_t)Z8_RANK_PRIMARY);
        CHECK(zf_bridge_manual_yield(2u, 2u, 0u) == 1);
        CHECK(zf_bridge_manual_yield(2u, 0u, 0u) == 0);
        CHECK(zf_bridge_manual_yield(0u, 0u, 9u) == 1);
        CHECK(zf_bridge_manual_yield(0u, 0u, 1u) == 0);
        CHECK(atomic_load_explicit(&ctx.last_why, memory_order_relaxed) != 0u);
    }

    /* stale fill: preloaded valid SL identical before/after original -> untouched */
    g_br_fill_mode = 0;
    br_sl_reset(&sl);
    br_sl_add(&sl, 0, 1u, 1, 0, (uint32_t)Z8_RANK_PRIMARY, 1u, 0, 0);
    br_sl_add(&sl, 1, 1u, 0, 0, (uint32_t)Z8_RANK_SECONDARY, 0u, 0, 0);
    br_sl_add(&sl, 2, 1u, 2, 0, (uint32_t)Z8_RANK_CANDIDATE, 0u, 0, 0);
    memcpy(&before, &sl, sizeof(sl));
    g_br_orig_calls = 0u;
    r = zf_bridge_dispatch(&ctx, br_fake_orig, ZF_BR_MSG_REQ_SELECT, &sl);
    CHECK(r == 0x1234ULL && g_br_orig_calls == 1u);
    CHECK(memcmp(&before, &sl, sizeof(sl)) == 0);
    CHECK(atomic_load_explicit(&ctx.last_why, memory_order_relaxed) == ZF_BR_WHY_NOT_REFILLED);

    /* bad list returned by the original (two primaries) -> untouched */
    g_br_fill_mode = 2;
    br_sl_reset(&sl);
    g_br_orig_calls = 0u;
    r = zf_bridge_dispatch(&ctx, br_fake_orig, ZF_BR_MSG_REQ_SELECT, &sl);
    CHECK(r == 0x1234ULL && g_br_orig_calls == 1u);
    CHECK(sl.count == 2);
    CHECK(sl.entries[0].selection_rank == (uint32_t)Z8_RANK_PRIMARY);
    CHECK(sl.entries[1].selection_rank == (uint32_t)Z8_RANK_PRIMARY);
    CHECK(atomic_load_explicit(&ctx.last_why, memory_order_relaxed) == ZF_BR_WHY_BAD_LIST);
    return 0;
}


static int test_bridge_gid_policy(void)
{
    z8_selection_list_t sl, before;
    int rc;

    /* primary gid0, secondary gid1, candidate gid2 -> promote candidate gid2 */
    br_sl_reset(&sl);
    br_sl_add(&sl, 0, 1u, 0, 0, (uint32_t)Z8_RANK_PRIMARY, 1u, 0, 0);
    br_sl_add(&sl, 1, 1u, 1, 0, (uint32_t)Z8_RANK_SECONDARY, 0u, 0, 0);
    br_sl_add(&sl, 2, 1u, 2, 0, (uint32_t)Z8_RANK_CANDIDATE, 0u, 0, 0);
    memcpy(&before, &sl, sizeof(sl));
    rc = zf_bridge_apply_gid_policy(&sl, 2);
    CHECK(rc == ZF_BR_POLICY_APPLIED);
    CHECK(sl.entries[2].selection_rank == (uint32_t)Z8_RANK_PRIMARY);
    CHECK(sl.entries[2].priority_flag == 1u);
    CHECK(sl.entries[2].selected_part_cat == (int32_t)Z8_CAT_NONE);
    CHECK(sl.entries[0].selection_rank == (uint32_t)Z8_RANK_SECONDARY);
    CHECK(sl.entries[0].priority_flag == 0u);
    CHECK(sl.entries[1].selection_rank == (uint32_t)Z8_RANK_SECONDARY);
    CHECK(zf_bridge_list_valid(&sl) == 1);
    CHECK(br_only_allowed_fields_changed(&before, &sl, 0, 2) == 1);

    /* already primary (direct or duplicate entry with same gid) */
    memcpy(&before, &sl, sizeof(sl));
    CHECK(zf_bridge_apply_gid_policy(&sl, 2) == ZF_BR_POLICY_ALREADY_PRIMARY);
    CHECK(memcmp(&before, &sl, sizeof(sl)) == 0);

    /* absent gid / out-of-range gid */
    CHECK(zf_bridge_apply_gid_policy(&sl, 7) == ZF_BR_POLICY_NO_TARGET);
    CHECK(zf_bridge_apply_gid_policy(&sl, 26) == ZF_BR_POLICY_NO_TARGET);
    CHECK(zf_bridge_apply_gid_policy(&sl, -1) == ZF_BR_POLICY_NO_TARGET);
    CHECK(memcmp(&before, &sl, sizeof(sl)) == 0);

    /* single-entry list is allowed for REID (promote rank 0 -> primary) */
    br_sl_reset(&sl);
    br_sl_add(&sl, 0, 1u, 3, 0, (uint32_t)Z8_RANK_CANDIDATE, 0u, 0, 0);
    CHECK(zf_bridge_apply_gid_policy(&sl, 3) == ZF_BR_POLICY_APPLIED);
    CHECK(sl.entries[0].selection_rank == (uint32_t)Z8_RANK_PRIMARY);

    /* two secondaries + candidate target: old primary becomes candidate */
    br_sl_reset(&sl);
    br_sl_add(&sl, 0, 1u, 0, 0, (uint32_t)Z8_RANK_PRIMARY, 1u, 0, 0);
    br_sl_add(&sl, 1, 1u, 1, 0, (uint32_t)Z8_RANK_SECONDARY, 0u, 0, 0);
    br_sl_add(&sl, 2, 1u, 2, 0, (uint32_t)Z8_RANK_SECONDARY, 0u, 0, 0);
    br_sl_add(&sl, 3, 1u, 3, 0, (uint32_t)Z8_RANK_CANDIDATE, 0u, 0, 0);
    CHECK(zf_bridge_apply_gid_policy(&sl, 3) == ZF_BR_POLICY_APPLIED);
    CHECK(sl.entries[3].selection_rank == (uint32_t)Z8_RANK_PRIMARY);
    CHECK(sl.entries[0].selection_rank == (uint32_t)Z8_RANK_CANDIDATE);
    CHECK(sl.entries[1].selection_rank == (uint32_t)Z8_RANK_SECONDARY);
    CHECK(sl.entries[2].selection_rank == (uint32_t)Z8_RANK_SECONDARY);
    CHECK(zf_bridge_list_valid(&sl) == 1);

    /* duplicate group_id: highest-rank entry is chosen */
    br_sl_reset(&sl);
    br_sl_add(&sl, 0, 1u, 0, 0, (uint32_t)Z8_RANK_PRIMARY, 1u, 0, 0);
    br_sl_add(&sl, 1, 1u, 1, 0, (uint32_t)Z8_RANK_CANDIDATE, 0u, 0, 0);
    br_sl_add(&sl, 2, 1u, 1, 0, (uint32_t)Z8_RANK_SECONDARY, 0u, 0, 0);
    CHECK(zf_bridge_apply_gid_policy(&sl, 1) == ZF_BR_POLICY_APPLIED);
    CHECK(sl.entries[2].selection_rank == (uint32_t)Z8_RANK_PRIMARY);
    CHECK(sl.entries[1].selection_rank == (uint32_t)Z8_RANK_CANDIDATE);
    /* action_mode==0 entries are never promotion targets */
    br_sl_reset(&sl);
    br_sl_add(&sl, 0, 1u, 0, 0, (uint32_t)Z8_RANK_PRIMARY, 1u, 0, 0);
    br_sl_add(&sl, 1, 0u, 2, 0, (uint32_t)Z8_RANK_CANDIDATE, 0u, 0, 0);
    CHECK(zf_bridge_apply_gid_policy(&sl, 2) == ZF_BR_POLICY_NO_TARGET);
    return 0;
}

static int test_bridge_reid_dispatch(void)
{
    zf_bridge_ctx_t ctx;
    z8_selection_list_t sl;
    uint64_t r;

    zf_bridge_reset(&ctx);
    br_db_reset();
    br_db_add_face(0, 100, 50, 20, 20);
    br_db_add_face(1, 300, 50, 20, 20);
    br_db_add_face(2, 200, 50, 20, 20);
    g_br_db.frame_id = 100u;
    g_br_orig_ret = 0x1234ULL;
    g_br_fill_mode = 1;
    atomic_store_explicit(&ctx.mode, (uint32_t)Z8_FP_MODE_REID, memory_order_relaxed);
    atomic_store_explicit(&ctx.db_ptr, (uintptr_t)&g_br_db, memory_order_relaxed);

    /* no mailbox result -> original refill kept, no swap */
    br_sl_reset(&sl);
    g_br_orig_calls = 0u;
    r = zf_bridge_dispatch(&ctx, br_fake_orig, ZF_BR_MSG_REQ_SELECT, &sl);
    CHECK(r == 0x1234ULL && g_br_orig_calls == 1u);
    CHECK(sl.entries[0].group_id == 1 && sl.entries[0].selection_rank == (uint32_t)Z8_RANK_PRIMARY);
    CHECK(atomic_load_explicit(&ctx.last_why, memory_order_relaxed) == ZF_BR_WHY_REID_PENDING);

    /* stale frame age (cur 100 - fid 80 = 20 > 8) -> no swap */
    zf_bridge_reid_publish(&ctx, 2, 80u);
    br_sl_reset(&sl);
    r = zf_bridge_dispatch(&ctx, br_fake_orig, ZF_BR_MSG_REQ_SELECT, &sl);
    CHECK(r == 0x1234ULL);
    CHECK(sl.entries[0].group_id == 1 && sl.entries[0].selection_rank == (uint32_t)Z8_RANK_PRIMARY);
    CHECK(atomic_load_explicit(&ctx.last_why, memory_order_relaxed) == ZF_BR_WHY_REID_STALE);

    /* future frame beyond -2 -> stale */
    zf_bridge_reid_publish(&ctx, 2, 103u);
    br_sl_reset(&sl);
    r = zf_bridge_dispatch(&ctx, br_fake_orig, ZF_BR_MSG_REQ_SELECT, &sl);
    CHECK(atomic_load_explicit(&ctx.last_why, memory_order_relaxed) == ZF_BR_WHY_REID_STALE);
    CHECK(sl.entries[0].selection_rank == (uint32_t)Z8_RANK_PRIMARY);

    /* valid mailbox: promote gid2 */
    zf_bridge_reid_publish(&ctx, 2, 100u);
    br_sl_reset(&sl);
    {
        uint32_t applied_before = atomic_load_explicit(&ctx.applied, memory_order_relaxed);
        r = zf_bridge_dispatch(&ctx, br_fake_orig, ZF_BR_MSG_REQ_SELECT, &sl);
        CHECK(r == 0x1234ULL);
        CHECK(sl.entries[2].group_id == 2 && sl.entries[2].selection_rank == (uint32_t)Z8_RANK_PRIMARY);
        CHECK(sl.entries[0].selection_rank == (uint32_t)Z8_RANK_SECONDARY);
        CHECK(sl.entries[1].selection_rank == (uint32_t)Z8_RANK_SECONDARY);
        CHECK(zf_bridge_list_valid(&sl) == 1);
        CHECK(atomic_load_explicit(&ctx.last_why, memory_order_relaxed) == ZF_BR_WHY_APPLIED);
        CHECK(atomic_load_explicit(&ctx.applied, memory_order_relaxed) == applied_before + 1u);
    }

    /* already primary gid1 */
    zf_bridge_reid_publish(&ctx, 1, 100u);
    br_sl_reset(&sl);
    r = zf_bridge_dispatch(&ctx, br_fake_orig, ZF_BR_MSG_REQ_SELECT, &sl);
    CHECK(atomic_load_explicit(&ctx.last_why, memory_order_relaxed) == ZF_BR_WHY_ALREADY_PRIMARY);
    CHECK(sl.entries[0].selection_rank == (uint32_t)Z8_RANK_PRIMARY);

    /* gid not in list */
    zf_bridge_reid_publish(&ctx, 7, 100u);
    br_sl_reset(&sl);
    r = zf_bridge_dispatch(&ctx, br_fake_orig, ZF_BR_MSG_REQ_SELECT, &sl);
    CHECK(atomic_load_explicit(&ctx.last_why, memory_order_relaxed) == ZF_BR_WHY_NO_TARGET);

    /* torn seqlock (odd) -> pending, no swap */
    zf_bridge_reid_publish(&ctx, 2, 100u);
    atomic_store_explicit(&ctx.reid_seq, 5u, memory_order_relaxed);
    br_sl_reset(&sl);
    r = zf_bridge_dispatch(&ctx, br_fake_orig, ZF_BR_MSG_REQ_SELECT, &sl);
    CHECK(atomic_load_explicit(&ctx.last_why, memory_order_relaxed) == ZF_BR_WHY_REID_PENDING);
    CHECK(sl.entries[0].selection_rank == (uint32_t)Z8_RANK_PRIMARY);

    /* manual yield takes precedence over REID */
    zf_bridge_reid_publish(&ctx, 2, 100u);
    atomic_store_explicit(&ctx.manual_override, 2u, memory_order_relaxed);
    atomic_store_explicit(&ctx.manual_reason, 2u, memory_order_relaxed);
    br_sl_reset(&sl);
    r = zf_bridge_dispatch(&ctx, br_fake_orig, ZF_BR_MSG_REQ_SELECT, &sl);
    CHECK(atomic_load_explicit(&ctx.last_why, memory_order_relaxed) == ZF_BR_WHY_MANUAL_YIELD);
    CHECK(sl.entries[0].group_id == 1 && sl.entries[0].selection_rank == (uint32_t)Z8_RANK_PRIMARY);
    atomic_store_explicit(&ctx.manual_override, 0u, memory_order_relaxed);
    atomic_store_explicit(&ctx.manual_reason, 0u, memory_order_relaxed);
    atomic_store_explicit(&ctx.switch_cmd, 6u, memory_order_relaxed);
    br_sl_reset(&sl);
    r = zf_bridge_dispatch(&ctx, br_fake_orig, ZF_BR_MSG_REQ_SELECT, &sl);
    CHECK(atomic_load_explicit(&ctx.last_why, memory_order_relaxed) == ZF_BR_WHY_MANUAL_YIELD);
    CHECK(sl.entries[0].selection_rank == (uint32_t)Z8_RANK_PRIMARY);
    atomic_store_explicit(&ctx.switch_cmd, 0u, memory_order_relaxed);

    /* zero frame_id guards: cur_fid==0 or reid_fid==0 -> STALE even if age fits */
    g_br_db.frame_id = 0u;
    zf_bridge_reid_publish(&ctx, 2, 2u); /* raw age (0-2)=-2 would fit without guard */
    br_sl_reset(&sl);
    r = zf_bridge_dispatch(&ctx, br_fake_orig, ZF_BR_MSG_REQ_SELECT, &sl);
    CHECK(r == 0x1234ULL);
    CHECK(atomic_load_explicit(&ctx.last_why, memory_order_relaxed) == ZF_BR_WHY_REID_STALE);
    CHECK(sl.entries[0].group_id == 1 && sl.entries[0].selection_rank == (uint32_t)Z8_RANK_PRIMARY);
    g_br_db.frame_id = 5u;
    zf_bridge_reid_publish(&ctx, 2, 0u);
    br_sl_reset(&sl);
    r = zf_bridge_dispatch(&ctx, br_fake_orig, ZF_BR_MSG_REQ_SELECT, &sl);
    CHECK(atomic_load_explicit(&ctx.last_why, memory_order_relaxed) == ZF_BR_WHY_REID_STALE);
    CHECK(sl.entries[0].selection_rank == (uint32_t)Z8_RANK_PRIMARY);
    g_br_db.frame_id = 100u;
    zf_bridge_reid_publish(&ctx, 2, 100u);

    /* db pointer missing -> stale */
    atomic_store_explicit(&ctx.db_ptr, 0u, memory_order_relaxed);
    br_sl_reset(&sl);
    r = zf_bridge_dispatch(&ctx, br_fake_orig, ZF_BR_MSG_REQ_SELECT, &sl);
    CHECK(atomic_load_explicit(&ctx.last_why, memory_order_relaxed) == ZF_BR_WHY_REID_STALE);
    CHECK(sl.entries[0].selection_rank == (uint32_t)Z8_RANK_PRIMARY);
    atomic_store_explicit(&ctx.db_ptr, (uintptr_t)&g_br_db, memory_order_relaxed);

    /* clear mailbox -> pending */
    zf_bridge_reid_clear(&ctx);
    br_sl_reset(&sl);
    r = zf_bridge_dispatch(&ctx, br_fake_orig, ZF_BR_MSG_REQ_SELECT, &sl);
    CHECK(atomic_load_explicit(&ctx.last_why, memory_order_relaxed) == ZF_BR_WHY_REID_PENDING);
    return 0;
}

static int test_bridge_select_diag(void)
{
    zf_bridge_ctx_t ctx;
    z8_selection_list_t sl;
    zf_bridge_select_diag_t sd;
    uint64_t r;

    zf_bridge_reset(&ctx);
    zf_bridge_select_status(&ctx, &sd);
    CHECK(sd.calls == 0u && sd.why == 0u && sd.gid == -1);
    br_db_reset();
    br_db_add_face(0, 100, 50, 20, 20);
    br_db_add_face(1, 300, 50, 20, 20);
    br_db_add_face(2, 200, 50, 20, 20);
    g_br_db.frame_id = 100u;
    g_br_orig_ret = 0x1234ULL;
    g_br_fill_mode = 1;
    atomic_store_explicit(&ctx.mode, (uint32_t)Z8_FP_MODE_REID, memory_order_relaxed);
    atomic_store_explicit(&ctx.db_ptr, (uintptr_t)&g_br_db, memory_order_relaxed);

    /* Non-select hook traffic (e.g. msg 0x04150007) must not pollute REQ_SELECT diag. */
    br_sl_reset(&sl);
    r = zf_bridge_dispatch(&ctx, br_fake_orig, 0x04150007u, &sl);
    CHECK(r == 0x1234ULL);
    zf_bridge_select_status(&ctx, &sd);
    CHECK(sd.calls == 0u && sd.why == 0u);
    CHECK(atomic_load_explicit(&ctx.last_why, memory_order_relaxed) == ZF_BR_WHY_NOT_SELECT);

    br_sl_reset(&sl);
    r = zf_bridge_dispatch(&ctx, br_fake_orig, ZF_BR_MSG_REQ_SELECT, &sl);
    CHECK(r == 0x1234ULL);
    zf_bridge_select_status(&ctx, &sd);
    CHECK(sd.calls == 1u && sd.why == ZF_BR_WHY_REID_PENDING);
    CHECK(sd.gid == -1 && sd.sl_count == 3u);

    /* Later non-select message keeps the last REQ_SELECT result intact. */
    br_sl_reset(&sl);
    (void)zf_bridge_dispatch(&ctx, br_fake_orig, 0x04150007u, &sl);
    zf_bridge_select_status(&ctx, &sd);
    CHECK(sd.calls == 1u && sd.why == ZF_BR_WHY_REID_PENDING);
    CHECK(atomic_load_explicit(&ctx.last_why, memory_order_relaxed) == ZF_BR_WHY_NOT_SELECT);

    /* Stale age recorded (cur 100 - fid 80 = 20). */
    zf_bridge_reid_publish(&ctx, 2, 80u);
    br_sl_reset(&sl);
    (void)zf_bridge_dispatch(&ctx, br_fake_orig, ZF_BR_MSG_REQ_SELECT, &sl);
    zf_bridge_select_status(&ctx, &sd);
    CHECK(sd.calls == 2u && sd.why == ZF_BR_WHY_REID_STALE);
    CHECK(sd.gid == 2 && sd.age == 20 && sd.sl_count == 3u);

    /* Applied: gid2 present and active (target_state 2). */
    zf_bridge_reid_publish(&ctx, 2, 100u);
    br_sl_reset(&sl);
    (void)zf_bridge_dispatch(&ctx, br_fake_orig, ZF_BR_MSG_REQ_SELECT, &sl);
    zf_bridge_select_status(&ctx, &sd);
    CHECK(sd.why == ZF_BR_WHY_APPLIED && sd.gid == 2 && sd.target_state == 2u);
    CHECK(sd.sl_count == 3u && sd.age == 0);
    CHECK(atomic_load_explicit(&ctx.applied, memory_order_relaxed) == 1u);

    /* Already primary. */
    zf_bridge_reid_publish(&ctx, 1, 100u);
    br_sl_reset(&sl);
    (void)zf_bridge_dispatch(&ctx, br_fake_orig, ZF_BR_MSG_REQ_SELECT, &sl);
    zf_bridge_select_status(&ctx, &sd);
    CHECK(sd.why == ZF_BR_WHY_ALREADY_PRIMARY && sd.gid == 1 && sd.target_state == 2u);

    /* Absent gid -> NO_TARGET with target_state 0. */
    zf_bridge_reid_publish(&ctx, 7, 100u);
    br_sl_reset(&sl);
    (void)zf_bridge_dispatch(&ctx, br_fake_orig, ZF_BR_MSG_REQ_SELECT, &sl);
    zf_bridge_select_status(&ctx, &sd);
    CHECK(sd.why == ZF_BR_WHY_NO_TARGET && sd.gid == 7 && sd.target_state == 0u);
    CHECK(sd.sl_count == 3u);

    /* gid present only with action_mode==0 -> NO_TARGET with target_state 1. */
    g_br_fill_mode = 3;
    zf_bridge_reid_publish(&ctx, 2, 100u);
    br_sl_reset(&sl);
    (void)zf_bridge_dispatch(&ctx, br_fake_orig, ZF_BR_MSG_REQ_SELECT, &sl);
    zf_bridge_select_status(&ctx, &sd);
    CHECK(sd.why == ZF_BR_WHY_NO_TARGET && sd.gid == 2 && sd.target_state == 1u);
    CHECK(sd.sl_count == 3u);
    g_br_fill_mode = 1;

    /* Manual yield records override/reason/switch_cmd. */
    zf_bridge_reid_publish(&ctx, 2, 100u);
    atomic_store_explicit(&ctx.manual_override, 2u, memory_order_relaxed);
    atomic_store_explicit(&ctx.manual_reason, 2u, memory_order_relaxed);
    atomic_store_explicit(&ctx.switch_cmd, 0u, memory_order_relaxed);
    br_sl_reset(&sl);
    (void)zf_bridge_dispatch(&ctx, br_fake_orig, ZF_BR_MSG_REQ_SELECT, &sl);
    zf_bridge_select_status(&ctx, &sd);
    CHECK(sd.why == ZF_BR_WHY_MANUAL_YIELD && sd.manual_flags == 0x00000202u);
    atomic_store_explicit(&ctx.manual_override, 0u, memory_order_relaxed);
    atomic_store_explicit(&ctx.manual_reason, 0u, memory_order_relaxed);
    atomic_store_explicit(&ctx.switch_cmd, 6u, memory_order_relaxed);
    br_sl_reset(&sl);
    (void)zf_bridge_dispatch(&ctx, br_fake_orig, ZF_BR_MSG_REQ_SELECT, &sl);
    zf_bridge_select_status(&ctx, &sd);
    CHECK(sd.why == ZF_BR_WHY_MANUAL_YIELD && sd.manual_flags == 0x00060000u);
    atomic_store_explicit(&ctx.switch_cmd, 0u, memory_order_relaxed);

    /* Caller tags: commit 0, no-commit 1, other 2. */
    br_sl_reset(&sl);
    (void)zf_bridge_dispatch_with_caller(&ctx, br_fake_orig, ZF_BR_MSG_REQ_SELECT, &sl,
                                         (uintptr_t)ZF_BR_COMMIT_CALLER_RET);
    zf_bridge_select_status(&ctx, &sd);
    CHECK(sd.why == ZF_BR_WHY_APPLIED && sd.caller_tag == 0u);
    br_sl_reset(&sl);
    (void)zf_bridge_dispatch_with_caller(&ctx, br_fake_orig, ZF_BR_MSG_REQ_SELECT, &sl,
                                         (uintptr_t)ZF_BR_NONCOMMIT_CALLER_RET);
    zf_bridge_select_status(&ctx, &sd);
    CHECK(sd.why == ZF_BR_WHY_FOREIGN_CALLER && sd.caller_tag == 1u);
    br_sl_reset(&sl);
    (void)zf_bridge_dispatch_with_caller(&ctx, br_fake_orig, ZF_BR_MSG_REQ_SELECT, &sl,
                                         (uintptr_t)0x12345678u);
    zf_bridge_select_status(&ctx, &sd);
    CHECK(sd.why == ZF_BR_WHY_FOREIGN_CALLER && sd.caller_tag == 2u);

    /* NOT_REFILLED and BAD_LIST record counts. */
    g_br_fill_mode = 0;
    br_sl_reset(&sl);
    br_sl_add(&sl, 0, 1u, 1, 0, (uint32_t)Z8_RANK_PRIMARY, 1u, 0, 0);
    br_sl_add(&sl, 1, 1u, 0, 0, (uint32_t)Z8_RANK_SECONDARY, 0u, 0, 0);
    (void)zf_bridge_dispatch(&ctx, br_fake_orig, ZF_BR_MSG_REQ_SELECT, &sl);
    zf_bridge_select_status(&ctx, &sd);
    CHECK(sd.why == ZF_BR_WHY_NOT_REFILLED && sd.c0 == 2u && sd.sl_count == 2u);
    g_br_fill_mode = 2;
    br_sl_reset(&sl);
    (void)zf_bridge_dispatch(&ctx, br_fake_orig, ZF_BR_MSG_REQ_SELECT, &sl);
    zf_bridge_select_status(&ctx, &sd);
    CHECK(sd.why == ZF_BR_WHY_BAD_LIST && sd.sl_count == 2u);
    g_br_fill_mode = 0;
    return 0;
}

/* ------------------------------------------------------------------ */
/* Zf bridge + zf_reid_tick: REID end-to-end (worker -> mailbox -> dispatch) */
/* ------------------------------------------------------------------ */
static z8_facenet_model_t g_reid_model_a;
static z8_facenet_model_t g_reid_model_b;
static z8_facenet_model_t g_reid_model_c;
static z8_face_gallery_t g_reid_gallery;
static z8_face_gallery_t g_reid_gal_amb;
static Z8FaceGalleryV2 g_reid_gal_v2;
static uint8_t g_reid_y[1024 * 682];
static uint8_t g_reid_uv[1024 * 341];
static _Alignas(16) int8_t g_reid_crop[16384];
static _Alignas(16) int8_t g_reid_scratch[32768];

static void reid_model_init_channel(z8_facenet_model_t *m, int32_t ch)
{
    memset(m, 0, sizeof(*m));
    m->magic = Z8_FACE_MODEL_MAGIC;
    m->version = Z8_FACE_MODEL_VERSION;
    m->total_bytes = (uint32_t)sizeof(*m);
    m->rshift_fc = 0u;
    /* Zero weights + zero shifts: all layers before FC emit 0; the FC bias
     * (scaled by 0.5 via mult_q31=0x40000000) makes raw[ch]=500 -> Q7 L2-norm
     * yields the unit vector e_ch (channel value 127). */
    if (ch >= 0 && ch < 64) {
        m->q_fc[ch].bias = 1000;
        m->q_fc[ch].mult_q31 = 0x40000000;
    }
}

static int reid_tick_arm_call(zf_bridge_ctx_t *ctx, z8_faceprio_state_t *st,
                              const z8_subject_db_t *db, const z8_facenet_model_t *model,
                              const z8_face_gallery_t *gal, const z8_nv12_frame_t *frame,
                              int32_t cv_w, int32_t cv_h,
                              int8_t *crop, int8_t *scratch, int32_t use_neon,
                              uint32_t elapsed_us)
{
    zf_bridge_reid_publish(ctx, 2, 101u);
    return zf_reid_tick(ctx, st, db, model, gal, frame, cv_w, cv_h,
                        crop, scratch, use_neon, elapsed_us);
}

static int test_reid_tick(void)
{
    zf_bridge_ctx_t ctx;
    z8_faceprio_state_t st;
    z8_nv12_frame_t frame;
    z8_nv12_frame_t bad;
    z8_selection_list_t sl, baseline;
    uint64_t r;
    int rc;

    reid_model_init_channel(&g_reid_model_a, 5);   /* -> e5  (person 0) */
    reid_model_init_channel(&g_reid_model_b, 10);  /* -> e10 (person 1) */
    reid_model_init_channel(&g_reid_model_c, 20);  /* -> e20 (absent)   */

    /* Build the gallery through the production V2 -> v1 down-converter. */
    z8_face_gallery_v2_init(&g_reid_gal_v2, Z8_FACE_EMBED_DIM, 0x12345678u);
    g_reid_gal_v2.person_count = 2u;
    g_reid_gal_v2.persons[0].enabled = 1u;
    g_reid_gal_v2.persons[0].priority_rank = 0u;
    g_reid_gal_v2.persons[0].template_count = 1u;
    g_reid_gal_v2.persons[0].templates[0][5] = 127;
    g_reid_gal_v2.persons[1].enabled = 1u;
    g_reid_gal_v2.persons[1].priority_rank = 1u;
    g_reid_gal_v2.persons[1].template_count = 1u;
    g_reid_gal_v2.persons[1].templates[0][10] = 127;
    z8_face_gallery_v2_seal_crc(&g_reid_gal_v2);
    CHECK(z8_face_gallery_v2_verify_crc(&g_reid_gal_v2) == 1);
    CHECK(z8_face_gallery_v2_to_v1(&g_reid_gal_v2, &g_reid_gallery) == 1);
    CHECK(g_reid_gallery.magic == Z8_FACE_GALLERY_MAGIC);
    CHECK(g_reid_gallery.person_count == 2u);
    CHECK(g_reid_gallery.persons[0].templates[0][5] == 127);
    CHECK(g_reid_gallery.persons[1].templates[0][10] == 127);

    /* Ambiguous gallery: both persons carry e5 -> margin rejects with margin>0 */
    memcpy(&g_reid_gal_amb, &g_reid_gallery, sizeof(g_reid_gal_amb));
    g_reid_gal_amb.persons[1].templates[0][10] = 0;
    g_reid_gal_amb.persons[1].templates[0][5] = 127;

    {
        uint32_t yy, xx;
        for (yy = 0u; yy < 682u; ++yy) {
            for (xx = 0u; xx < 1024u; ++xx) {
                g_reid_y[yy * 1024u + xx] = (uint8_t)((xx * 3u + yy * 5u) & 0xffu);
            }
        }
    }
    memset(g_reid_uv, 0x80, sizeof(g_reid_uv));
    memset(&frame, 0, sizeof(frame));
    frame.y_plane = g_reid_y;
    frame.uv_plane = g_reid_uv;
    frame.width = 1024u;
    frame.height = 682u;
    frame.y_stride = 1024u;
    frame.uv_stride = 1024u;

    /* The synthetic model below ignores pixels, so check crop coordinate
     * sensitivity separately: two different bboxes must yield different crops. */
    {
        z8_face_crop_req_t q1, q2;
        static _Alignas(16) int8_t c1[16384];
        static _Alignas(16) int8_t c2[16384];
        memset(&q1, 0, sizeof(q1));
        q1.x0 = 100; q1.y0 = 100; q1.x1 = 160; q1.y1 = 160;
        q2 = q1;
        q2.x0 = 400; q2.x1 = 460;
        CHECK(z8_nv12_crop_face_64x64_rgb0(&frame, &q1, c1) == 0);
        CHECK(z8_nv12_crop_face_64x64_rgb0(&frame, &q2, c2) == 0);
        CHECK(memcmp(c1, c2, sizeof(c1)) != 0);
    }

    zf_bridge_reset(&ctx);
    memset(&st, 0, sizeof(st));
    st.magic = Z8_FACEPRIO_STATE_MAGIC;
    st.version = 1u;
    st.sim_thresh_q15 = 16000;
    st.margin_q15 = 0;

    br_db_reset();
    br_db_add_face(0, 192, 128, 40, 40);
    br_db_add_face(1, 300, 128, 40, 40);
    g_br_db.frame_id = 100u;

    /* --- tick 1: model A (e5) matches person 0; first active group gid 0 --- */
    rc = zf_reid_tick(&ctx, &st, &g_br_db, &g_reid_model_a, &g_reid_gallery,
                      &frame, 384, 256, g_reid_crop, g_reid_scratch, 0, 4321u);
    CHECK(rc == ZF_REID_TICK_MATCH);
    CHECK(st.reid_out.seq == 2u);
    CHECK(st.reid_out.matched_gid == 0);
    CHECK(st.reid_out.matched_person == 0);
    CHECK(st.reid_out.matched_frame_id == 100u);
    CHECK(st.reid_out.matched_sim_q15 == 32767);
    CHECK(st.reid_out.worker_runs == 1u);
    CHECK(st.reid_out.worker_last_us == 4321u);
    CHECK(st.crops_extracted == 2u);
    CHECK(st.active_backend == (uint32_t)Z8_FP_BACKEND_ARM_SCALAR);
    CHECK(st.gallery_persons == 2u);
    CHECK(atomic_load_explicit(&ctx.reid_seq, memory_order_relaxed) == 2u);
    CHECK(atomic_load_explicit(&ctx.reid_gid, memory_order_relaxed) == 0);
    CHECK(atomic_load_explicit(&ctx.reid_frame_id, memory_order_relaxed) == 100u);

    /* dispatch: promotes gid 0 (secondary) over stock primary gid 1 */
    g_br_orig_ret = 0x1234ULL;
    g_br_fill_mode = 1;
    atomic_store_explicit(&ctx.mode, (uint32_t)Z8_FP_MODE_REID, memory_order_relaxed);
    atomic_store_explicit(&ctx.db_ptr, (uintptr_t)&g_br_db, memory_order_relaxed);
    br_sl_reset(&sl);
    r = zf_bridge_dispatch(&ctx, br_fake_orig, ZF_BR_MSG_REQ_SELECT, &sl);
    CHECK(r == 0x1234ULL);
    CHECK(sl.entries[1].group_id == 0 && sl.entries[1].selection_rank == (uint32_t)Z8_RANK_PRIMARY);
    CHECK(sl.entries[0].group_id == 1 && sl.entries[0].selection_rank == (uint32_t)Z8_RANK_SECONDARY);
    CHECK(sl.entries[2].selection_rank == (uint32_t)Z8_RANK_CANDIDATE);
    CHECK(atomic_load_explicit(&ctx.last_why, memory_order_relaxed) == ZF_BR_WHY_APPLIED);
    CHECK(zf_bridge_list_valid(&sl) == 1);

    /* --- tick 2: only group slot 1 active, its group_id relabeled to 2.
     * Model B (e10) matches person 1 -> worker must publish group_id 2
     * (proves matched_gid comes from SubjectGroup.group_id, not the slot). --- */
    g_br_db.groups[0].state = 0u;
    g_br_db.groups[1].group_id = 2;
    g_br_db.frame_id = 101u;
    rc = zf_reid_tick(&ctx, &st, &g_br_db, &g_reid_model_b, &g_reid_gallery,
                      &frame, 384, 256, g_reid_crop, g_reid_scratch, 0, 4322u);
    CHECK(rc == ZF_REID_TICK_MATCH);
    CHECK(st.reid_out.seq == 4u);
    CHECK(st.reid_out.matched_gid == 2);
    CHECK(st.reid_out.matched_person == 1);
    CHECK(st.reid_out.matched_frame_id == 101u);
    CHECK(st.reid_out.worker_runs == 2u);
    CHECK(st.crops_extracted == 3u);
    CHECK(atomic_load_explicit(&ctx.reid_seq, memory_order_relaxed) == 4u);
    CHECK(atomic_load_explicit(&ctx.reid_gid, memory_order_relaxed) == 2);
    CHECK(atomic_load_explicit(&ctx.reid_frame_id, memory_order_relaxed) == 101u);

    /* dispatch: promotes candidate gid 2; both old primary + secondary survive */
    br_sl_reset(&sl);
    r = zf_bridge_dispatch(&ctx, br_fake_orig, ZF_BR_MSG_REQ_SELECT, &sl);
    CHECK(r == 0x1234ULL);
    CHECK(sl.entries[2].group_id == 2 && sl.entries[2].selection_rank == (uint32_t)Z8_RANK_PRIMARY);
    CHECK(sl.entries[0].group_id == 1 && sl.entries[0].selection_rank == (uint32_t)Z8_RANK_SECONDARY);
    CHECK(sl.entries[1].group_id == 0 && sl.entries[1].selection_rank == (uint32_t)Z8_RANK_SECONDARY);
    CHECK(atomic_load_explicit(&ctx.last_why, memory_order_relaxed) == ZF_BR_WHY_APPLIED);
    CHECK(zf_bridge_list_valid(&sl) == 1);

    /* frame-age window boundaries around matched_frame_id=101:
     * age 8 ok, age 9 stale, age -2 ok, age -3 stale. */
    g_br_db.frame_id = 109u;
    br_sl_reset(&sl);
    r = zf_bridge_dispatch(&ctx, br_fake_orig, ZF_BR_MSG_REQ_SELECT, &sl);
    CHECK(r == 0x1234ULL);
    CHECK(atomic_load_explicit(&ctx.last_why, memory_order_relaxed) == ZF_BR_WHY_APPLIED);
    g_br_db.frame_id = 110u;
    br_sl_reset(&sl);
    r = zf_bridge_dispatch(&ctx, br_fake_orig, ZF_BR_MSG_REQ_SELECT, &sl);
    CHECK(atomic_load_explicit(&ctx.last_why, memory_order_relaxed) == ZF_BR_WHY_REID_STALE);
    CHECK(sl.entries[0].group_id == 1 && sl.entries[0].selection_rank == (uint32_t)Z8_RANK_PRIMARY);
    g_br_db.frame_id = 99u;
    br_sl_reset(&sl);
    r = zf_bridge_dispatch(&ctx, br_fake_orig, ZF_BR_MSG_REQ_SELECT, &sl);
    CHECK(atomic_load_explicit(&ctx.last_why, memory_order_relaxed) == ZF_BR_WHY_APPLIED);
    g_br_db.frame_id = 98u;
    br_sl_reset(&sl);
    r = zf_bridge_dispatch(&ctx, br_fake_orig, ZF_BR_MSG_REQ_SELECT, &sl);
    CHECK(atomic_load_explicit(&ctx.last_why, memory_order_relaxed) == ZF_BR_WHY_REID_STALE);
    g_br_db.frame_id = 101u;

    /* baseline stock refill (mode OFF) for full-list comparisons */
    atomic_store_explicit(&ctx.mode, (uint32_t)Z8_FP_MODE_OFF, memory_order_relaxed);
    br_sl_reset(&sl);
    r = zf_bridge_dispatch(&ctx, br_fake_orig, ZF_BR_MSG_REQ_SELECT, &sl);
    CHECK(r == 0x1234ULL);
    memcpy(&baseline, &sl, sizeof(baseline));
    atomic_store_explicit(&ctx.mode, (uint32_t)Z8_FP_MODE_REID, memory_order_relaxed);

    /* --- tick 3: model C (e20) misses gallery -> NO_MATCH keeps the prior
     * mailbox (gid 2, fid 101) until the frame-age window expires --- */
    rc = zf_reid_tick(&ctx, &st, &g_br_db, &g_reid_model_c, &g_reid_gallery,
                      &frame, 384, 256, g_reid_crop, g_reid_scratch, 0, 4323u);
    CHECK(rc == ZF_REID_TICK_NO_MATCH);
    CHECK(st.reid_out.matched_gid == -1);
    CHECK(st.reid_out.matched_person == -1);
    CHECK(st.reid_out.seq == 6u);
    CHECK(st.reid_out.worker_runs == 3u);
    CHECK(atomic_load_explicit(&ctx.reid_seq, memory_order_relaxed) == 4u);
    CHECK(atomic_load_explicit(&ctx.reid_gid, memory_order_relaxed) == 2);
    CHECK(atomic_load_explicit(&ctx.reid_frame_id, memory_order_relaxed) == 101u);
    br_sl_reset(&sl);
    r = zf_bridge_dispatch(&ctx, br_fake_orig, ZF_BR_MSG_REQ_SELECT, &sl);
    CHECK(r == 0x1234ULL);
    CHECK(sl.entries[2].group_id == 2 && sl.entries[2].selection_rank == (uint32_t)Z8_RANK_PRIMARY);
    CHECK(atomic_load_explicit(&ctx.last_why, memory_order_relaxed) == ZF_BR_WHY_APPLIED);
    /* age 9 (> +8): previous match now expires; list equals OFF baseline */
    g_br_db.frame_id = 110u;
    br_sl_reset(&sl);
    r = zf_bridge_dispatch(&ctx, br_fake_orig, ZF_BR_MSG_REQ_SELECT, &sl);
    CHECK(r == 0x1234ULL);
    CHECK(memcmp(&baseline, &sl, sizeof(sl)) == 0);
    CHECK(atomic_load_explicit(&ctx.last_why, memory_order_relaxed) == ZF_BR_WHY_REID_STALE);
    g_br_db.frame_id = 101u;
    zf_bridge_reid_clear(&ctx);
    CHECK(atomic_load_explicit(&ctx.reid_seq, memory_order_relaxed) == 0u);

    /* --- ambiguous gallery: margin 2621 rejects, margin 0 accepts --- */
    st.margin_q15 = Z8_FP_DEFAULT_MARGIN_Q15;
    rc = reid_tick_arm_call(&ctx, &st, &g_br_db, &g_reid_model_a, &g_reid_gal_amb,
                            &frame, 384, 256, g_reid_crop, g_reid_scratch, 0, 4324u);
    CHECK(rc == ZF_REID_TICK_NO_MATCH);
    CHECK(atomic_load_explicit(&ctx.reid_seq, memory_order_relaxed) == 2u);
    st.margin_q15 = 0;
    rc = reid_tick_arm_call(&ctx, &st, &g_br_db, &g_reid_model_a, &g_reid_gal_amb,
                            &frame, 384, 256, g_reid_crop, g_reid_scratch, 0, 4325u);
    CHECK(rc == ZF_REID_TICK_MATCH);
    CHECK(st.reid_out.matched_person == 0);
    CHECK(atomic_load_explicit(&ctx.reid_seq, memory_order_relaxed) == 6u);
    zf_bridge_reid_clear(&ctx);
    CHECK(atomic_load_explicit(&ctx.reid_seq, memory_order_relaxed) == 0u);

    /* --- group_id 26+ from worker: rc==1 but tick rejects -> BAD_GID + clear --- */
    g_br_db.groups[1].state = 0u;
    g_br_db.groups[0].state = (uint32_t)Z8_SUBJ_STATE_ACTIVE;
    g_br_db.groups[0].group_id = 26;
    rc = reid_tick_arm_call(&ctx, &st, &g_br_db, &g_reid_model_a, &g_reid_gallery,
                            &frame, 384, 256, g_reid_crop, g_reid_scratch, 0, 4326u);
    CHECK(rc == ZF_REID_TICK_BAD_GID);
    CHECK(st.reid_out.matched_gid == 26);
    CHECK(atomic_load_explicit(&ctx.reid_seq, memory_order_relaxed) == 0u);
    g_br_db.groups[0].group_id = 0;

    /* --- negative group_id (-5): worker returns 0 (best_gid < 0) -> NO_MATCH --- */
    g_br_db.groups[0].group_id = -5;
    rc = reid_tick_arm_call(&ctx, &st, &g_br_db, &g_reid_model_a, &g_reid_gallery,
                            &frame, 384, 256, g_reid_crop, g_reid_scratch, 0, 4327u);
    CHECK(rc == ZF_REID_TICK_NO_MATCH);
    CHECK(st.reid_out.matched_gid == -5);
    CHECK(atomic_load_explicit(&ctx.reid_seq, memory_order_relaxed) == 2u);
    g_br_db.groups[0].group_id = 0;
    zf_bridge_reid_clear(&ctx);
    CHECK(atomic_load_explicit(&ctx.reid_seq, memory_order_relaxed) == 0u);

    /* --- geometry discrimination through the worker: face near the right edge
     * (cx=350,cy=200) lands inside 1024x682 only when cv dims are (384,256).
     * Swapping cv_w/cv_h clamps the bbox to zero width -> crop fails -> NO_MATCH
     * while crops_extracted stays unchanged (catches wrong cv wiring). --- */
    br_db_add_face(0, 350, 200, 40, 40);
    rc = reid_tick_arm_call(&ctx, &st, &g_br_db, &g_reid_model_a, &g_reid_gallery,
                            &frame, 384, 256, g_reid_crop, g_reid_scratch, 0, 4331u);
    CHECK(rc == ZF_REID_TICK_MATCH);
    CHECK(atomic_load_explicit(&ctx.reid_seq, memory_order_relaxed) == 4u);
    {
        uint32_t crops_before = st.crops_extracted;
        rc = reid_tick_arm_call(&ctx, &st, &g_br_db, &g_reid_model_a, &g_reid_gallery,
                                &frame, 256, 384, g_reid_crop, g_reid_scratch, 0, 4332u);
        CHECK(rc == ZF_REID_TICK_NO_MATCH);
        CHECK(st.reid_out.matched_gid == -1);
        CHECK(st.crops_extracted == crops_before);
        CHECK(atomic_load_explicit(&ctx.reid_seq, memory_order_relaxed) == 6u);
    }
    zf_bridge_reid_clear(&ctx);
    CHECK(atomic_load_explicit(&ctx.reid_seq, memory_order_relaxed) == 0u);

    /* --- edge bbox: partially off-screen face is clamped and still matches --- */
    br_db_add_face(0, 0, 0, 20, 20);
    rc = reid_tick_arm_call(&ctx, &st, &g_br_db, &g_reid_model_a, &g_reid_gallery,
                            &frame, 384, 256, g_reid_crop, g_reid_scratch, 0, 4328u);
    CHECK(rc == ZF_REID_TICK_MATCH);
    CHECK(st.reid_out.matched_gid == 0);
    zf_bridge_reid_clear(&ctx);
    CHECK(atomic_load_explicit(&ctx.reid_seq, memory_order_relaxed) == 0u);

    /* --- edge bbox: fully off-screen face -> crop fails, worker returns 0 --- */
    br_db_add_face(0, -300, 128, 20, 20);
    {
        uint32_t crops_before = st.crops_extracted;
        rc = reid_tick_arm_call(&ctx, &st, &g_br_db, &g_reid_model_a, &g_reid_gallery,
                                &frame, 384, 256, g_reid_crop, g_reid_scratch, 0, 4329u);
        CHECK(rc == ZF_REID_TICK_NO_MATCH);
        CHECK(st.reid_out.matched_gid == -1);
        CHECK(st.crops_extracted == crops_before);
        CHECK(atomic_load_explicit(&ctx.reid_seq, memory_order_relaxed) == 2u);
    }
    zf_bridge_reid_clear(&ctx);
    CHECK(atomic_load_explicit(&ctx.reid_seq, memory_order_relaxed) == 0u);

    /* --- explicit clear after a match: dispatch must keep the stock list --- */
    br_db_add_face(0, 192, 128, 40, 40);
    rc = reid_tick_arm_call(&ctx, &st, &g_br_db, &g_reid_model_a, &g_reid_gallery,
                            &frame, 384, 256, g_reid_crop, g_reid_scratch, 0, 4330u);
    CHECK(rc == ZF_REID_TICK_MATCH);
    zf_bridge_reid_clear(&ctx);
    CHECK(atomic_load_explicit(&ctx.reid_seq, memory_order_relaxed) == 0u);
    br_sl_reset(&sl);
    r = zf_bridge_dispatch(&ctx, br_fake_orig, ZF_BR_MSG_REQ_SELECT, &sl);
    CHECK(r == 0x1234ULL);
    CHECK(memcmp(&baseline, &sl, sizeof(sl)) == 0);
    CHECK(atomic_load_explicit(&ctx.last_why, memory_order_relaxed) == ZF_BR_WHY_REID_PENDING);

    /* --- argument / frame geometry validation (each clears a pre-armed mailbox) --- */
    rc = reid_tick_arm_call(NULL, &st, &g_br_db, &g_reid_model_a, &g_reid_gallery,
                            &frame, 384, 256, g_reid_crop, g_reid_scratch, 0, 1u);
    CHECK(rc == ZF_REID_TICK_INVALID);

    rc = reid_tick_arm_call(&ctx, NULL, &g_br_db, &g_reid_model_a, &g_reid_gallery,
                            &frame, 384, 256, g_reid_crop, g_reid_scratch, 0, 1u);
    CHECK(rc == ZF_REID_TICK_INVALID);
    CHECK(atomic_load_explicit(&ctx.reid_seq, memory_order_relaxed) == 0u);

    rc = reid_tick_arm_call(&ctx, &st, NULL, &g_reid_model_a, &g_reid_gallery,
                            &frame, 384, 256, g_reid_crop, g_reid_scratch, 0, 1u);
    CHECK(rc == ZF_REID_TICK_INVALID);
    CHECK(atomic_load_explicit(&ctx.reid_seq, memory_order_relaxed) == 0u);

    rc = reid_tick_arm_call(&ctx, &st, &g_br_db, NULL, &g_reid_gallery,
                            &frame, 384, 256, g_reid_crop, g_reid_scratch, 0, 1u);
    CHECK(rc == ZF_REID_TICK_INVALID);
    CHECK(atomic_load_explicit(&ctx.reid_seq, memory_order_relaxed) == 0u);

    rc = reid_tick_arm_call(&ctx, &st, &g_br_db, &g_reid_model_a, NULL,
                            &frame, 384, 256, g_reid_crop, g_reid_scratch, 0, 1u);
    CHECK(rc == ZF_REID_TICK_INVALID);
    CHECK(atomic_load_explicit(&ctx.reid_seq, memory_order_relaxed) == 0u);

    rc = reid_tick_arm_call(&ctx, &st, &g_br_db, &g_reid_model_a, &g_reid_gallery,
                            NULL, 384, 256, g_reid_crop, g_reid_scratch, 0, 1u);
    CHECK(rc == ZF_REID_TICK_INVALID);
    CHECK(atomic_load_explicit(&ctx.reid_seq, memory_order_relaxed) == 0u);

    rc = reid_tick_arm_call(&ctx, &st, &g_br_db, &g_reid_model_a, &g_reid_gallery,
                            &frame, 384, 256, NULL, g_reid_scratch, 0, 1u);
    CHECK(rc == ZF_REID_TICK_INVALID);
    CHECK(atomic_load_explicit(&ctx.reid_seq, memory_order_relaxed) == 0u);

    rc = reid_tick_arm_call(&ctx, &st, &g_br_db, &g_reid_model_a, &g_reid_gallery,
                            &frame, 384, 256, g_reid_crop, NULL, 0, 1u);
    CHECK(rc == ZF_REID_TICK_INVALID);
    CHECK(atomic_load_explicit(&ctx.reid_seq, memory_order_relaxed) == 0u);

    rc = reid_tick_arm_call(&ctx, &st, &g_br_db, &g_reid_model_a, &g_reid_gallery,
                            &frame, 384, 256, g_reid_crop + 1, g_reid_scratch, 0, 1u);
    CHECK(rc == ZF_REID_TICK_INVALID);
    CHECK(atomic_load_explicit(&ctx.reid_seq, memory_order_relaxed) == 0u);

    rc = reid_tick_arm_call(&ctx, &st, &g_br_db, &g_reid_model_a, &g_reid_gallery,
                            &frame, 384, 256, g_reid_crop, g_reid_scratch + 1, 0, 1u);
    CHECK(rc == ZF_REID_TICK_INVALID);
    CHECK(atomic_load_explicit(&ctx.reid_seq, memory_order_relaxed) == 0u);

    g_reid_model_a.magic = 0u;
    rc = reid_tick_arm_call(&ctx, &st, &g_br_db, &g_reid_model_a, &g_reid_gallery,
                            &frame, 384, 256, g_reid_crop, g_reid_scratch, 0, 1u);
    CHECK(rc == ZF_REID_TICK_BAD_MAGIC);
    CHECK(atomic_load_explicit(&ctx.reid_seq, memory_order_relaxed) == 0u);
    g_reid_model_a.magic = Z8_FACE_MODEL_MAGIC;

    g_reid_gallery.magic = 0u;
    rc = reid_tick_arm_call(&ctx, &st, &g_br_db, &g_reid_model_a, &g_reid_gallery,
                            &frame, 384, 256, g_reid_crop, g_reid_scratch, 0, 1u);
    CHECK(rc == ZF_REID_TICK_BAD_MAGIC);
    CHECK(atomic_load_explicit(&ctx.reid_seq, memory_order_relaxed) == 0u);
    g_reid_gallery.magic = Z8_FACE_GALLERY_MAGIC;

    bad = frame;
    bad.y_plane = NULL;
    rc = reid_tick_arm_call(&ctx, &st, &g_br_db, &g_reid_model_a, &g_reid_gallery,
                            &bad, 384, 256, g_reid_crop, g_reid_scratch, 0, 1u);
    CHECK(rc == ZF_REID_TICK_BAD_FRAME);
    CHECK(atomic_load_explicit(&ctx.reid_seq, memory_order_relaxed) == 0u);

    bad = frame;
    bad.uv_plane = NULL;
    rc = reid_tick_arm_call(&ctx, &st, &g_br_db, &g_reid_model_a, &g_reid_gallery,
                            &bad, 384, 256, g_reid_crop, g_reid_scratch, 0, 1u);
    CHECK(rc == ZF_REID_TICK_BAD_FRAME);
    CHECK(atomic_load_explicit(&ctx.reid_seq, memory_order_relaxed) == 0u);

    bad = frame;
    bad.width = 3u;
    rc = reid_tick_arm_call(&ctx, &st, &g_br_db, &g_reid_model_a, &g_reid_gallery,
                            &bad, 384, 256, g_reid_crop, g_reid_scratch, 0, 1u);
    CHECK(rc == ZF_REID_TICK_BAD_FRAME);
    CHECK(atomic_load_explicit(&ctx.reid_seq, memory_order_relaxed) == 0u);

    bad = frame;
    bad.height = 3u;
    rc = reid_tick_arm_call(&ctx, &st, &g_br_db, &g_reid_model_a, &g_reid_gallery,
                            &bad, 384, 256, g_reid_crop, g_reid_scratch, 0, 1u);
    CHECK(rc == ZF_REID_TICK_BAD_FRAME);
    CHECK(atomic_load_explicit(&ctx.reid_seq, memory_order_relaxed) == 0u);

    bad = frame;
    bad.y_stride = 1023u;
    rc = reid_tick_arm_call(&ctx, &st, &g_br_db, &g_reid_model_a, &g_reid_gallery,
                            &bad, 384, 256, g_reid_crop, g_reid_scratch, 0, 1u);
    CHECK(rc == ZF_REID_TICK_BAD_FRAME);
    CHECK(atomic_load_explicit(&ctx.reid_seq, memory_order_relaxed) == 0u);

    bad = frame;
    bad.uv_stride = 1023u;
    rc = reid_tick_arm_call(&ctx, &st, &g_br_db, &g_reid_model_a, &g_reid_gallery,
                            &bad, 384, 256, g_reid_crop, g_reid_scratch, 0, 1u);
    CHECK(rc == ZF_REID_TICK_BAD_FRAME);
    CHECK(atomic_load_explicit(&ctx.reid_seq, memory_order_relaxed) == 0u);

    bad = frame;
    bad.width = (uint16_t)(ZF_REID_MAX_FRAME_DIM + 1u);
    rc = reid_tick_arm_call(&ctx, &st, &g_br_db, &g_reid_model_a, &g_reid_gallery,
                            &bad, 384, 256, g_reid_crop, g_reid_scratch, 0, 1u);
    CHECK(rc == ZF_REID_TICK_BAD_FRAME);
    CHECK(atomic_load_explicit(&ctx.reid_seq, memory_order_relaxed) == 0u);

    bad = frame;
    bad.y_stride = (uint16_t)(ZF_REID_MAX_FRAME_DIM + 1u);
    rc = reid_tick_arm_call(&ctx, &st, &g_br_db, &g_reid_model_a, &g_reid_gallery,
                            &bad, 384, 256, g_reid_crop, g_reid_scratch, 0, 1u);
    CHECK(rc == ZF_REID_TICK_BAD_FRAME);
    CHECK(atomic_load_explicit(&ctx.reid_seq, memory_order_relaxed) == 0u);

    rc = reid_tick_arm_call(&ctx, &st, &g_br_db, &g_reid_model_a, &g_reid_gallery,
                            &frame, 0, 256, g_reid_crop, g_reid_scratch, 0, 1u);
    CHECK(rc == ZF_REID_TICK_BAD_FRAME);
    CHECK(atomic_load_explicit(&ctx.reid_seq, memory_order_relaxed) == 0u);

    rc = reid_tick_arm_call(&ctx, &st, &g_br_db, &g_reid_model_a, &g_reid_gallery,
                            &frame, 384, 0, g_reid_crop, g_reid_scratch, 0, 1u);
    CHECK(rc == ZF_REID_TICK_BAD_FRAME);
    CHECK(atomic_load_explicit(&ctx.reid_seq, memory_order_relaxed) == 0u);

    /* db->frame_id (+0x844) == 0 -> STALE_FRAME + clear, worker not called */
    {
        uint32_t runs_before = st.reid_out.worker_runs;
        g_br_db.frame_id = 0u;
        rc = reid_tick_arm_call(&ctx, &st, &g_br_db, &g_reid_model_a, &g_reid_gallery,
                                &frame, 384, 256, g_reid_crop, g_reid_scratch, 0, 4333u);
        CHECK(rc == ZF_REID_TICK_STALE_FRAME);
        CHECK(rc == -5);
        CHECK(atomic_load_explicit(&ctx.reid_seq, memory_order_relaxed) == 0u);
        CHECK(st.reid_out.worker_runs == runs_before);
    }
    return 0;
}

static int test_db_check_accept(uint64_t ptr, uint64_t bytes)
{
    return ptr == UINT64_C(0x0E21580600) && bytes == 0x41F40u;
}

static int test_db_check_reject(uint64_t ptr, uint64_t bytes)
{
    (void)ptr;
    (void)bytes;
    return 0;
}

static int test_bridge_db_ptr_windows(void)
{
    CHECK(zf_bridge_dram_window_ok(UINT64_C(0x0A00000000), 0x41F40u) == 1);
    CHECK(zf_bridge_dram_window_ok(UINT64_C(0x0A40000000) - 0x41F40u, 0x41F40u) == 1);
    CHECK(zf_bridge_dram_window_ok(UINT64_C(0x0A40000000), 0x41F40u) == 0);
    CHECK(zf_bridge_dram_window_ok(UINT64_C(0x0E00000000), 0x41F40u) == 1);
    CHECK(zf_bridge_dram_window_ok(UINT64_C(0x0E21580600), 0x41F40u) == 1);
    CHECK(zf_bridge_dram_window_ok(UINT64_C(0x0E40000000) - 0x41F40u, 0x41F40u) == 1);
    CHECK(zf_bridge_dram_window_ok(UINT64_C(0x0E40000000), 0x41F40u) == 0);
    CHECK(zf_bridge_dram_window_ok(UINT64_C(0x0E3FFFF000), 0x41F40u) == 0);
    CHECK(zf_bridge_dram_window_ok(UINT64_C(0x0B00000000), 0x100u) == 0);
    CHECK(zf_bridge_dram_window_ok(UINT64_C(0x0A00000000), 0u) == 0);
    CHECK(zf_bridge_dram_window_ok(UINT64_C(0x0A40000000), (UINT64_C(1) << 34)) == 0);
    CHECK(zf_bridge_sanitize_db_ptr(UINT64_C(0x0E21580600)) == (uintptr_t)UINT64_C(0x0E21580600));
    CHECK(zf_bridge_sanitize_db_ptr(UINT64_C(0x0A21580600)) == (uintptr_t)UINT64_C(0x0A21580600));
    CHECK(zf_bridge_sanitize_db_ptr(UINT64_C(0x0E21580604)) == 0u);
    CHECK(zf_bridge_sanitize_db_ptr(UINT64_C(0x0F21580600)) == 0u);
    CHECK(zf_bridge_sanitize_db_ptr(0u) == 0u);
    /* Translation-gated sanitizer: NULL gate fails closed; accept/reject work. */
    CHECK(zf_bridge_sanitize_db_ptr_checked(UINT64_C(0x0E21580600), test_db_check_accept) ==
          (uintptr_t)UINT64_C(0x0E21580600));
    CHECK(zf_bridge_sanitize_db_ptr_checked(UINT64_C(0x0E21580600), test_db_check_reject) == 0u);
    CHECK(zf_bridge_sanitize_db_ptr_checked(UINT64_C(0x0E21580600), NULL) == 0u);
    CHECK(zf_bridge_sanitize_db_ptr_checked(UINT64_C(0x0F21580600), test_db_check_accept) == 0u);
    /* Translation-result predicate: 0x0E exact alias relation, 0x0A any PA in window. */
    CHECK(zf_bridge_translated_page_ok(UINT64_C(0x0E21580600), UINT64_C(0x0A21580000)) == 1);
    CHECK(zf_bridge_translated_page_ok(UINT64_C(0x0E21580600), UINT64_C(0x0A21581000)) == 0);
    CHECK(zf_bridge_translated_page_ok(UINT64_C(0x0A21580600), UINT64_C(0x0A3FFFF000)) == 1);
    CHECK(zf_bridge_translated_page_ok(UINT64_C(0x0A21580600), UINT64_C(0x0A00000000)) == 1);
    CHECK(zf_bridge_translated_page_ok(UINT64_C(0x0A21580600), UINT64_C(0x0B00000000)) == 0);
    CHECK(zf_bridge_translated_page_ok(UINT64_C(0x0A21580600), UINT64_C(0x0A21581000)) == 1);
    CHECK(zf_bridge_translated_page_ok(UINT64_C(0x0A21580600), UINT64_C(0x0A21580001)) == 0);
    CHECK(zf_bridge_translated_page_ok(UINT64_C(0x0B21580600), UINT64_C(0x0A21580000)) == 0);
    CHECK(zf_bridge_translated_page_ok(UINT64_C(0x0E40000000), UINT64_C(0x0A40000000)) == 0);
    return 0;
}

static int test_bridge_record_table(void)
{
    uint32_t n = 0u;
    const zf_bridge_record_t *r = zf_bridge_records(&n);
    uint32_t i;
    uint32_t ids_bitmap = 0u;
    uint64_t prev = 0u;

    CHECK(r != NULL);
    CHECK(n == 27u);
    for (i = 0u; i < n; ++i) {
        CHECK(r[i].id >= 0x200u && r[i].id <= 0x21cu);
        CHECK(r[i].id != 0x212u && r[i].id != 0x213u);
        CHECK(r[i].addr < UINT64_C(0x0A40000000));
        CHECK((r[i].addr & 7u) == 0u);
        CHECK(i == 0u || r[i].addr > prev);
        prev = r[i].addr;
        CHECK((ids_bitmap & (1u << (r[i].id - 0x200u))) == 0u);
        ids_bitmap |= (1u << (r[i].id - 0x200u));
        CHECK(zf_bridge_record_id_for_addr(r[i].addr) == r[i].id);
    }
    for (i = 0u; i <= 0x1cu; ++i) {
        uint32_t id = 0x200u + i;
        uint32_t bit = 1u << i;
        if (id == 0x212u || id == 0x213u) {
            CHECK((ids_bitmap & bit) == 0u);
        } else {
            CHECK((ids_bitmap & bit) != 0u);
        }
    }
    CHECK(r[0].addr == UINT64_C(0x0A02932B30));
    CHECK(r[0].id == 0x201u);
    CHECK(r[26].addr == UINT64_C(0x0A0294B350));
    CHECK(r[26].id == 0x21Cu);
    /* The 9 records missed by v2.5's contiguous range/id whitelist are present. */
    CHECK(zf_bridge_record_id_for_addr(UINT64_C(0x0A02933958)) == 0x200u);
    CHECK(zf_bridge_record_id_for_addr(UINT64_C(0x0A029363D0)) == 0x203u);
    CHECK(zf_bridge_record_id_for_addr(UINT64_C(0x0A029371F8)) == 0x202u);
    CHECK(zf_bridge_record_id_for_addr(UINT64_C(0x0A02938020)) == 0x204u);
    CHECK(zf_bridge_record_id_for_addr(UINT64_C(0x0A029355A8)) == 0x214u);
    CHECK(zf_bridge_record_id_for_addr(UINT64_C(0x0A02938E48)) == 0x216u);
    CHECK(zf_bridge_record_id_for_addr(UINT64_C(0x0A02939C70)) == 0x205u);
    CHECK(zf_bridge_record_id_for_addr(UINT64_C(0x0A02934780)) == 0x215u);
    CHECK(zf_bridge_record_id_for_addr(UINT64_C(0x0A02932B30)) == 0x201u);
    CHECK(zf_bridge_record_id_for_addr(UINT64_C(0x0A0293F5C0)) == 0x20Au);
    CHECK(zf_bridge_record_id_for_addr(UINT64_C(0x0A0294A988)) == 0x20Eu);
    /* 0x21e (no constructor), 0x100, unknown and unaligned addresses are absent. */
    CHECK(zf_bridge_record_id_for_addr(UINT64_C(0x0A0294C3A8)) == 0u);
    CHECK(zf_bridge_record_id_for_addr(UINT64_C(0x0A0294CB90)) == 0u);
    CHECK(zf_bridge_record_id_for_addr(0u) == 0u);
    CHECK(zf_bridge_record_id_for_addr(UINT64_C(0x0A0293F5C4)) == 0u);
    /* Constructor wrapper target predicate: obj range + explicit record table. */
    CHECK(zf_bridge_ctor_obj_usable(UINT64_C(0x0A176B82B0), UINT64_C(0x0A0293F5C0)) == 1);
    CHECK(zf_bridge_ctor_obj_usable(UINT64_C(0x0E176B82B0), UINT64_C(0x0A0293F5C0)) == 1);
    CHECK(zf_bridge_ctor_obj_usable(UINT64_C(0x0A176B82B4), UINT64_C(0x0A0293F5C0)) == 0);
    CHECK(zf_bridge_ctor_obj_usable(UINT64_C(0x0A176B82B0), UINT64_C(0x0A0294C3A8)) == 0);
    CHECK(zf_bridge_ctor_obj_usable(UINT64_C(0x0A176B82B0), 0u) == 0);
    CHECK(zf_bridge_ctor_obj_usable(UINT64_C(0x0B176B82B0), UINT64_C(0x0A0293F5C0)) == 0);
    CHECK(zf_bridge_ctor_obj_usable(UINT64_C(0x0A3FFFA000), UINT64_C(0x0A0293F5C0)) == 1);
    CHECK(zf_bridge_ctor_obj_usable(UINT64_C(0x0A3FFFF000), UINT64_C(0x0A0293F5C0)) == 0);
    CHECK(zf_bridge_records(NULL) == r);
    return 0;
}

static void box_test_group(z8_subject_db_t *db, uint32_t gi, int32_t gid,
                           uint32_t rank, int32_t sel_cat, int32_t cat, int8_t slot,
                           int16_t cx, int16_t cy, int16_t w, int16_t h,
                           uint32_t state, uint8_t expired_flag)
{
    z8_subject_group_t *g = &db->groups[gi];
    uint32_t i;
    for (i = 0u; i < Z8_NUM_CATEGORIES; ++i) {
        g->part_slot[i] = -1;
    }
    g->group_id = gid;
    g->selection_rank = rank;
    g->priority_flag = 0u;
    g->selected_part_cat = sel_cat;
    g->state = state;
    g->all_parts_expired = 0u;
    if (cat >= 0 && cat < (int32_t)Z8_NUM_CATEGORIES && slot >= 0) {
        z8_subject_part_t *p = &db->banks[cat].parts[(uint32_t)slot];
        g->part_slot[cat] = slot;
        memset(p, 0, sizeof(*p));
        p->state = Z8_SUBJ_STATE_ACTIVE;
        p->expired_flag = expired_flag;
        p->pos_src_mode = Z8_COORD_SRC_DETECTED;
        p->size_src_mode = Z8_COORD_SRC_DETECTED;
        p->det_cx = cx;
        p->det_cy = cy;
        p->det_w = w;
        p->det_h = h;
    }
}

static int test_box_scene(void)
{
    static z8_subject_db_t db;
    zf_box_cmd_t c[ZF_BOX_MAX_CMDS];
    uint32_t n;

    memset(&db, 0, sizeof(db));
    n = zf_box_build_scene(&db, 1024, 682, c, ZF_BOX_MAX_CMDS);
    CHECK(n == 1u);
    CHECK(c[0].kind == ZF_BOX_CMD_CLEAR);
    CHECK(c[0].x == 0u && c[0].y == 0u && c[0].glyph == 0u);
    CHECK(c[0].scale == ZF_BOX_CLEAR_TRANSPARENT && c[0].rgb == 0u);

    /* Primary face: center (512,341), 200x200 -> left 412 top 241.
     * v2.9 thickness = 1024/512 = 2; non-overlapping closed frame bars. */
    box_test_group(&db, 0u, 3, (uint32_t)Z8_RANK_PRIMARY, (int32_t)Z8_CAT_BODY_IND,
                   (int32_t)Z8_CAT_FACE_IND, 0, 512, 341, 200, 200,
                   (uint32_t)Z8_SUBJ_STATE_ACTIVE, 0u);
    /* selected_part_cat=Body chooses body rect instead of face rect */
    box_test_group(&db, 0u, 3, (uint32_t)Z8_RANK_PRIMARY, (int32_t)Z8_CAT_BODY_IND,
                   (int32_t)Z8_CAT_BODY_IND, 1, 300, 200, 100, 60,
                   (uint32_t)Z8_SUBJ_STATE_ACTIVE, 0u);
    db.groups[0].part_slot[Z8_CAT_FACE_IND] = 0;
    {
        z8_subject_part_t *p = &db.banks[Z8_CAT_FACE_IND].parts[0];
        p->state = Z8_SUBJ_STATE_ACTIVE;
        p->expired_flag = 0u;
        p->pos_src_mode = Z8_COORD_SRC_DETECTED;
        p->size_src_mode = Z8_COORD_SRC_DETECTED;
        p->det_cx = 512;
        p->det_cy = 341;
        p->det_w = 200;
        p->det_h = 200;
    }
    n = zf_box_build_scene(&db, 1024, 682, c, ZF_BOX_MAX_CMDS);
    CHECK(n == 5u);
    /* body box center (300,200) 100x60 -> left 250 top 170, t=2.
     * top/bottom full-width bars own the four corners; left/right bars fill
     * only y=172..228 so no two bars overlap (closed corners). */
    CHECK(c[1].kind == ZF_BOX_CMD_RECT && c[1].rgb == ZF_BOX_COLOR_PRIMARY);
    CHECK(c[1].x == 250u && c[1].y == 170u && c[1].glyph == 100u && c[1].scale == 2u);
    CHECK(c[2].x == 250u && c[2].y == 228u && c[2].glyph == 100u && c[2].scale == 2u);
    CHECK(c[3].x == 250u && c[3].y == 172u && c[3].glyph == 2u && c[3].scale == 56u);
    CHECK(c[4].x == 348u && c[4].y == 172u && c[4].glyph == 2u && c[4].scale == 56u);
    CHECK(c[1].y + c[1].scale == c[3].y); /* top bar ends at side bar start */
    CHECK(c[3].y + c[3].scale == c[2].y); /* side bar ends at bottom bar start */
    CHECK(c[4].x + c[4].glyph == c[1].x + c[1].glyph); /* right bar reaches outer right */
    CHECK(c[3].x + c[3].glyph <= c[4].x); /* left/right bars never overlap */

    /* Non-primary group near edge clamps; expired/inactive groups skipped. */
    box_test_group(&db, 1u, 4, (uint32_t)Z8_RANK_CANDIDATE, -1,
                   (int32_t)Z8_CAT_HEAD_IND, 0, 5, 5, 40, 40,
                   (uint32_t)Z8_SUBJ_STATE_ACTIVE, 0u);
    box_test_group(&db, 2u, 5, (uint32_t)Z8_RANK_PRIMARY, -1,
                   (int32_t)Z8_CAT_FACE_IND, 0, 500, 300, 100, 100,
                   (uint32_t)Z8_SUBJ_STATE_ACTIVE, 1u);
    box_test_group(&db, 3u, 6, (uint32_t)Z8_RANK_PRIMARY, -1,
                   (int32_t)Z8_CAT_FACE_IND, 0, 500, 300, 100, 100,
                   (uint32_t)Z8_SUBJ_STATE_EXPIRED, 0u);
    box_test_group(&db, 4u, 7, (uint32_t)Z8_RANK_PRIMARY, -1,
                   (int32_t)Z8_CAT_FACE_IND, 0, 500, 300, 2, 2,
                   (uint32_t)Z8_SUBJ_STATE_ACTIVE, 0u);
    n = zf_box_build_scene(&db, 1024, 682, c, ZF_BOX_MAX_CMDS);
    CHECK(n == 9u);
    CHECK(c[5].rgb == ZF_BOX_COLOR_OTHER);
    CHECK(c[5].x == 0u && c[5].y == 0u && c[5].glyph == 25u && c[5].scale == 2u);
    CHECK(c[6].x == 0u && c[6].y == 23u && c[6].glyph == 25u && c[6].scale == 2u);
    CHECK(c[7].x == 0u && c[7].y == 2u && c[7].glyph == 2u && c[7].scale == 21u);
    CHECK(c[8].x == 23u && c[8].y == 2u && c[8].glyph == 2u && c[8].scale == 21u);

    /* Invalid arguments / capacity overflow fail closed. */
    CHECK(zf_box_build_scene(NULL, 1024, 682, c, ZF_BOX_MAX_CMDS) == 0u);
    CHECK(zf_box_build_scene(&db, 1024, 682, NULL, ZF_BOX_MAX_CMDS) == 0u);
    CHECK(zf_box_build_scene(&db, 159, 682, c, ZF_BOX_MAX_CMDS) == 0u);
    CHECK(zf_box_build_scene(&db, 1024, 119, c, ZF_BOX_MAX_CMDS) == 0u);
    CHECK(zf_box_build_scene(&db, 4097, 682, c, ZF_BOX_MAX_CMDS) == 0u);
    CHECK(zf_box_build_scene(&db, 1024, 682, c, 4u) == 0u);

    /* Thin box (h == 2*t): top/bottom bars meet exactly, no side bars and no
     * overlap; corners still closed. */
    {
        static z8_subject_db_t db2;
        zf_box_cmd_t c2[ZF_BOX_MAX_CMDS];
        uint32_t n2;
        memset(&db2, 0, sizeof(db2));
        box_test_group(&db2, 0u, 1, (uint32_t)Z8_RANK_PRIMARY, -1,
                       (int32_t)Z8_CAT_FACE_IND, 0, 500, 300, 40, 4,
                       (uint32_t)Z8_SUBJ_STATE_ACTIVE, 0u);
        n2 = zf_box_build_scene(&db2, 1024, 682, c2, ZF_BOX_MAX_CMDS);
        CHECK(n2 == 3u);
        CHECK(c2[1].x == 480u && c2[1].y == 298u && c2[1].glyph == 40u && c2[1].scale == 2u);
        CHECK(c2[2].x == 480u && c2[2].y == 300u && c2[2].glyph == 40u && c2[2].scale == 2u);
        CHECK(c2[1].y + c2[1].scale == c2[2].y);
    }
    return 0;
}

static zf_disp_frame_snapshot_t frame_snap_preflight(void)
{
    zf_disp_frame_snapshot_t s;
    memset(&s, 0, sizeof(s));
    s.format_raw = 0x00000204u; /* &7 == 4 = NV12 */
    s.ctrl_raw = 0x00004030u;
    s.size_raw = 0x02AA0400u;   /* 1024 x 682 */
    s.y_lo = 0x273A8C00u;
    s.y_hi = 0xEu;
    s.c_lo = 0x26F56800u;
    s.c_hi = 0xEu;
    s.y_stride = 0x400u;
    s.c_stride = 0x400u;
    return s;
}

static int test_frame_snapshot(void)
{
    zf_disp_frame_snapshot_t a, b;
    zf_disp_frame_view_t v;
    int32_t th = 0, mg = 0;

    a = frame_snap_preflight();
    b = a;
    memset(&v, 0xAA, sizeof(v));
    CHECK(zf_disp_snapshots_same(&a, &b) == 1);
    CHECK(zf_disp_combine(&a, &b, &v) == ZF_DISP_OK);
    CHECK(v.width == 1024u && v.height == 682u);
    CHECK(v.y_stride == 1024u && v.c_stride == 1024u);
    CHECK(v.y_bus == UINT64_C(0x0E273A8C00));
    CHECK(v.c_bus == UINT64_C(0x0E26F56800));
    CHECK(v.y_bytes == 1024u * 682u);
    CHECK(v.c_bytes == 1024u * 341u);
    CHECK(v.frame.width == 1024u && v.frame.height == 682u);
    CHECK(v.frame.y_stride == 1024u && v.frame.uv_stride == 1024u);
    CHECK(v.frame.y_plane == (const uint8_t *)(uintptr_t)UINT64_C(0x0E273A8C00));
    CHECK(v.frame.uv_plane == (const uint8_t *)(uintptr_t)UINT64_C(0x0E26F56800));
    CHECK(v.format_raw == a.format_raw && v.ctrl_raw == a.ctrl_raw && v.size_raw == a.size_raw);

    /* Two-read stability: preflight observed the Y/C buffer flip between reads. */
    b = a;
    b.y_lo = 0x270E9A00u;
    CHECK(zf_disp_snapshots_same(&a, &b) == 0);
    CHECK(zf_disp_combine(&a, &b, &v) == ZF_DISP_UNSTABLE);
    b = a;
    b.c_lo = 0x26C97600u;
    CHECK(zf_disp_combine(&a, &b, &v) == ZF_DISP_UNSTABLE);
    b = a;
    b.y_hi = 0xDu;
    CHECK(zf_disp_combine(&a, &b, &v) == ZF_DISP_UNSTABLE);
    b = a;
    b.y_stride = 1088u;
    CHECK(zf_disp_combine(&a, &b, &v) == ZF_DISP_UNSTABLE);
    b = a;
    b.ctrl_raw ^= 1u;
    CHECK(zf_disp_combine(&a, &b, &v) == ZF_DISP_UNSTABLE);

    /* Single-snapshot decode rejections. */
    b = a;
    b.format_raw = 0x00000205u;
    CHECK(zf_disp_decode(&b, &v) == ZF_DISP_BAD_FORMAT);
    b = a;
    b.format_raw = 0x00000200u;
    CHECK(zf_disp_decode(&b, &v) == ZF_DISP_BAD_FORMAT);
    b = a;
    b.size_raw = 0x22AA0400u; /* bit 29 set */
    CHECK(zf_disp_decode(&b, &v) == ZF_DISP_BAD_GEOMETRY);
    b = a;
    b.size_raw = (682u << 16) | 1025u; /* odd width */
    CHECK(zf_disp_decode(&b, &v) == ZF_DISP_BAD_GEOMETRY);
    b = a;
    b.size_raw = (683u << 16) | 1024u; /* odd height */
    CHECK(zf_disp_decode(&b, &v) == ZF_DISP_BAD_GEOMETRY);
    b = a;
    b.size_raw = (682u << 16) | 4u; /* valid minimal width but stride<width? 1024>=4 */
    CHECK(zf_disp_decode(&b, &v) == ZF_DISP_OK);
    b = a;
    b.size_raw = (682u << 16) | 2u; /* < 4 */
    CHECK(zf_disp_decode(&b, &v) == ZF_DISP_BAD_GEOMETRY);
    b = a;
    b.size_raw = (8194u << 16) | 1024u; /* > 8192 */
    CHECK(zf_disp_decode(&b, &v) == ZF_DISP_BAD_GEOMETRY);
    b = a;
    b.y_stride = 1023u;
    CHECK(zf_disp_decode(&b, &v) == ZF_DISP_BAD_GEOMETRY);
    b = a;
    b.c_stride = 1023u;
    CHECK(zf_disp_decode(&b, &v) == ZF_DISP_BAD_GEOMETRY);
    b = a;
    b.y_stride = 8194u;
    CHECK(zf_disp_decode(&b, &v) == ZF_DISP_BAD_GEOMETRY);
    b = a;
    b.y_hi = 0x1Eu; /* bits above low nibble */
    CHECK(zf_disp_decode(&b, &v) == ZF_DISP_BAD_ADDRESS);
    b = a;
    b.c_hi = 0x10u;
    CHECK(zf_disp_decode(&b, &v) == ZF_DISP_BAD_ADDRESS);
    b = a;
    b.y_lo = 0x273A8C10u; /* 16-byte aligned, not 32 */
    CHECK(zf_disp_decode(&b, &v) == ZF_DISP_BAD_ADDRESS);
    b = a;
    b.y_hi = 0xDu; /* outside 0xA / 0xE DRAM windows */
    CHECK(zf_disp_decode(&b, &v) == ZF_DISP_BAD_ADDRESS);
    b = a;
    b.y_lo = 0x3FF80000u; /* 0xE3FF80000 + 0xAA800 crosses 0xE40000000 */
    CHECK(zf_disp_decode(&b, &v) == ZF_DISP_BAD_ADDRESS);
    b = a;
    b.c_lo = 0x40000000u - 0x1000u; /* c plane end crosses 0xE40000000 */
    CHECK(zf_disp_decode(&b, &v) == ZF_DISP_BAD_ADDRESS);
    /* 0x0A identity form is accepted too (same DRAM window set as the bridge). */
    b = a;
    b.y_lo = 0x273A8C00u;
    b.y_hi = 0xAu;
    b.c_lo = 0x26F56800u;
    b.c_hi = 0xAu;
    CHECK(zf_disp_decode(&b, &v) == ZF_DISP_OK);
    CHECK(v.y_bus == UINT64_C(0x0A273A8C00));
    CHECK(v.c_bus == UINT64_C(0x0A26F56800));

    CHECK(zf_disp_snapshots_same(NULL, &a) == 0);
    CHECK(zf_disp_decode(NULL, &v) == ZF_DISP_INVALID);
    CHECK(zf_disp_decode(&a, NULL) == ZF_DISP_INVALID);
    CHECK(zf_disp_combine(NULL, &b, &v) == ZF_DISP_INVALID);
    CHECK(zf_disp_combine(&a, &b, NULL) == ZF_DISP_INVALID);

    /* Sensitivity -> worker threshold/margin (upstream Z8 presets). */
    faceprio_sens_thresholds((uint8_t)Z8_FP_SENS_LOOSE, &th, &mg);
    CHECK(th == 13107 && mg == 1966);
    faceprio_sens_thresholds((uint8_t)Z8_FP_SENS_STANDARD, &th, &mg);
    CHECK(th == 15073 && mg == 2621);
    faceprio_sens_thresholds((uint8_t)Z8_FP_SENS_STRICT, &th, &mg);
    CHECK(th == 17695 && mg == 3277);
    faceprio_sens_thresholds(99u, &th, &mg);
    CHECK(th == 15073 && mg == 2621);
    faceprio_sens_thresholds((uint8_t)Z8_FP_SENS_LOOSE, NULL, NULL);
    return 0;
}

/* ------------------------------------------------------------------ */
/* v2.8 A1A + LAND5 gallery & engine tests                             */
/* ------------------------------------------------------------------ */
static int test_face_gallery_a1a(void)
{
    static Z8FaceGalleryV2 gal;
    const uint32_t fp = UINT32_C(0x84EE06B7);
    const uint32_t l5 = UINT32_C(0x102A27BC);
    const uint32_t other = UINT32_C(0xA0B92400);
    int8_t e0[64], e1[64];
    zf_fg_match_t m;

    memset(e0, 0, sizeof(e0));
    memset(e1, 0, sizeof(e1));
    e0[0] = 127;
    e1[1] = 127;

    zf_fg_init_empty(&gal, fp, l5, 3u);
    CHECK(zf_fg_struct_ok(&gal) == 1);
    CHECK(zf_fg_compatible(&gal, fp, l5) == 1);
    CHECK(zf_fg_compatible(&gal, other, l5) == 0);
    CHECK(zf_fg_slot_get(&gal) == 3u);
    CHECK(zf_fg_count(&gal) == 0u && zf_fg_slot_mask(&gal) == 0u);
    CHECK(zf_fg_cosine_q15(e0, e0) > 32000);
    CHECK(zf_fg_cosine_q15(e0, e1) == 0);

    CHECK(zf_fg_enroll(&gal, 2u, e0, fp, l5) == 1);
    CHECK(zf_fg_count(&gal) == 1u && (zf_fg_slot_mask(&gal) & 4u) != 0u);
    CHECK(zf_fg_struct_ok(&gal) == 1 && zf_fg_compatible(&gal, fp, l5) == 1);
    CHECK(gal.persons[2].enabled == 1u && gal.persons[2].template_count == 1u);
    CHECK(gal.persons[2].pose_tags[0] == ZF_FG_TAG_A1A_FRONTAL);
    CHECK(gal.persons[2].embed_dim == 64u);
    CHECK(strcmp(gal.persons[2].label, "VIP 3") == 0);
    CHECK(zf_fg_match(&gal, e0, 15073, 2621, &m) == 1);
    CHECK(m.person == 2 && m.priority_rank == 2 && m.best_q15 > 32000);
    CHECK(zf_fg_match(&gal, e1, 15073, 2621, &m) == 0 && m.person == -1);

    /* Re-enroll same slot -> per-component EMA: old [127,0] + fresh [0,127]
     * -> round(381/4)=95, round(127/4)=32. */
    CHECK(zf_fg_enroll(&gal, 2u, e1, fp, l5) == 1);
    CHECK(gal.persons[2].template_count == 1u);
    CHECK(gal.persons[2].templates[0][0] == 95);
    CHECK(gal.persons[2].templates[0][1] == 32);

    /* Ambiguous two-person gallery: margin rejects, margin 0 accepts slot 0. */
    CHECK(zf_fg_clear_all(&gal, fp, l5, 5u) == 1);
    CHECK(zf_fg_slot_get(&gal) == 5u && zf_fg_count(&gal) == 0u);
    CHECK(zf_fg_enroll(&gal, 0u, e0, fp, l5) == 1);
    CHECK(zf_fg_enroll(&gal, 1u, e0, fp, l5) == 1);
    CHECK(zf_fg_count(&gal) == 2u && zf_fg_slot_mask(&gal) == 3u);
    CHECK(zf_fg_match(&gal, e0, 15073, 2621, &m) == 0 && m.person == -1);
    CHECK(zf_fg_match(&gal, e0, 15073, 0, &m) == 1 && m.person == 0 && m.priority_rank == 0);
    CHECK(zf_fg_clear_slot(&gal, 0u, fp, l5) == 1);
    CHECK(zf_fg_count(&gal) == 1u && zf_fg_slot_mask(&gal) == 2u);
    CHECK(zf_fg_match(&gal, e0, 15073, 0, &m) == 1 && m.person == 1);

    /* Model fingerprint mismatch: enroll/clear rejected. */
    zf_fg_init_empty(&gal, other, l5, 0u);
    CHECK(zf_fg_compatible(&gal, fp, l5) == 0);
    CHECK(zf_fg_enroll(&gal, 0u, e0, fp, l5) == 0);
    CHECK(zf_fg_clear_slot(&gal, 0u, fp, l5) == 0);

    /* A valid 128-D Z8F2 container is container_ok but NOT compatible: enroll
     * and clear-slot must reject it (caller classifies it OLD and only an
     * explicit Clear all may rewrite it). */
    {
        static Z8FaceGalleryV2 gal128;
        z8_face_gallery_v2_init(&gal128, 128u, fp);
        CHECK(zf_fg_container_ok(&gal128) == 1);
        CHECK(zf_fg_struct_ok(&gal128) == 0);
        CHECK(zf_fg_compatible(&gal128, fp, l5) == 0);
        CHECK(zf_fg_enroll(&gal128, 0u, e0, fp, l5) == 0);
        CHECK(zf_fg_clear_slot(&gal128, 0u, fp, l5) == 0);
        CHECK(zf_fg_clear_all(&gal128, fp, l5, 0u) == 1);
        CHECK(zf_fg_struct_ok(&gal128) == 1 && gal128.embed_dim == 64u);
        gal128.crc32 ^= 1u;
        CHECK(zf_fg_container_ok(&gal128) == 0);
        CHECK(zf_fg_struct_ok(&gal128) == 0);
    }

    /* CRC covers persons[]; a mutated template rejects structure check. */
    zf_fg_init_empty(&gal, fp, l5, 0u);
    gal.persons[0].label[0] ^= 1;
    CHECK(zf_fg_struct_ok(&gal) == 0);
    CHECK(zf_fg_container_ok(&gal) == 0);
    return 0;
}

static z8_a1a_model_t g_syn_a1a;
static z8_land5_model_t g_syn_land5;
static _Alignas(16) int8_t g_syn_ws[Z8_A1A_PIPELINE_WS_BYTES];
static Z8FaceGalleryV2 g_syn_gal;

static void synth_a1a_init(z8_a1a_model_t *m)
{
    uint32_t i;
    size_t qbytes = offsetof(z8_a1a_model_t, sh_stem) - offsetof(z8_a1a_model_t, q_stem);
    uint8_t *pq = (uint8_t *)&m->q_stem;
    uint8_t *ps = (uint8_t *)&m->sh_stem;

    memset(m, 0, sizeof(*m));
    m->magic = Z8_A1A_MODEL_MAGIC;
    m->version = Z8_A1A_MODEL_VERSION;
    m->total_bytes = (uint32_t)sizeof(*m);
    for (i = 0u; i < (uint32_t)qbytes; i += 8u) {
        put_u32(pq + i, 0u);
        put_u32(pq + i + 4u, UINT32_C(0x7FFFFFFF));
    }
    memset(ps, 0, Z8_A1A_TOTAL_CHANNELS);
    /* Zero weights: every hidden layer stays 0; only FC bias makes raw[0]=1000
     * -> L2-normalized Q7 output is the unit vector e0. */
    m->q_fc[0].bias = 1000;
    m->model_fingerprint = faceprio_crc32(((const uint8_t *)m) + 32u,
                                           (uint32_t)(sizeof(*m) - 32u));
}

static void synth_land5_init(z8_land5_model_t *m)
{
    static const int32_t pts[10] = {1400, 1800, 2700, 1800, 2050,
                                     2400, 1550, 2750, 2550, 2750};
    uint32_t i;
    size_t qbytes = offsetof(z8_land5_model_t, sh_stem) - offsetof(z8_land5_model_t, q_stem);
    uint8_t *pq = (uint8_t *)&m->q_stem;
    uint8_t *ps = (uint8_t *)&m->sh_stem;

    memset(m, 0, sizeof(*m));
    m->magic = Z8_LAND5_MAGIC;
    m->version = Z8_LAND5_VERSION;
    m->total_bytes = (uint32_t)sizeof(*m);
    for (i = 0u; i < (uint32_t)qbytes; i += 8u) {
        put_u32(pq + i, 0u);
        put_u32(pq + i + 4u, UINT32_C(0x7FFFFFFF));
    }
    memset(ps, 0, Z8_LAND5_TOTAL_CHANNELS);
    for (i = 0u; i < 10u; ++i) {
        m->q_fc2[i].bias = pts[i];
    }
    m->model_fingerprint = faceprio_crc32(((const uint8_t *)m) + 32u,
                                           (uint32_t)(sizeof(*m) - 32u));
}

static int test_face_engine_a1a(void)
{
    z8_nv12_frame_t frame;
    zf_face_cand_t cand;
    zf_bridge_ctx_t ctx;
    z8_faceprio_state_t st;
    int8_t emb[64];
    int32_t bw = 0, bh = 0, gid = -1;
    int rc;
    int i;
    uint32_t fp, l5fp;

    synth_a1a_init(&g_syn_a1a);
    synth_land5_init(&g_syn_land5);
    CHECK(z8_a1a_validate_model(&g_syn_a1a, sizeof(g_syn_a1a)) == 0);
    CHECK(z8_land5_validate_model(&g_syn_land5, sizeof(g_syn_land5)) == 0);
    fp = g_syn_a1a.model_fingerprint;
    l5fp = g_syn_land5.model_fingerprint;
    CHECK(fp != 0u && l5fp != 0u);

    {
        static int8_t in64[16384];
        static int8_t scratch[Z8_A1A_SCRATCH_BYTES];
        int8_t out[64];
        memset(in64, 0, sizeof(in64));
        CHECK(z8_a1a_infer_scalar(&g_syn_a1a, in64, scratch, Z8_A1A_SCRATCH_BYTES, out) == 0);
        CHECK(out[0] == 127);
        for (i = 1; i < 64; ++i) {
            CHECK(out[i] == 0);
        }
    }

    memset(g_reid_y, 0x80, sizeof(g_reid_y));
    memset(g_reid_uv, 0x80, sizeof(g_reid_uv));
    memset(&frame, 0, sizeof(frame));
    frame.y_plane = g_reid_y;
    frame.uv_plane = g_reid_uv;
    frame.width = 1024u;
    frame.height = 682u;
    frame.y_stride = 1024u;
    frame.uv_stride = 1024u;

    br_db_reset();
    br_db_add_face(0, 192, 128, 40, 40);
    g_br_db.frame_id = 200u;
    CHECK(zf_face_pick_largest(&g_br_db, &frame, 384, 256, &cand) == 1);
    CHECK(cand.group_id == 0 && cand.cat == (uint32_t)Z8_CAT_FACE_IND);
    br_db_add_face(1, 300, 128, 80, 80);
    CHECK(zf_face_pick_largest(&g_br_db, &frame, 384, 256, &cand) == 1);
    CHECK(cand.group_id == 1 && cand.w > 150);
    g_br_db.groups[1].state = 0u;
    CHECK(zf_face_pick_largest(&g_br_db, &frame, 384, 256, &cand) == 1);
    CHECK(cand.group_id == 0);

    /* Head-only group: face still preferred; head used only when no face. */
    {
        z8_subject_group_t *hgrp = &g_br_db.groups[2];
        z8_subject_part_t *hpart = &g_br_db.banks[Z8_CAT_HEAD_IND].parts[0];
        hgrp->state = (uint32_t)Z8_SUBJ_STATE_ACTIVE;
        hgrp->group_id = 5;
        hgrp->all_parts_expired = 0u;
        hgrp->part_slot[Z8_CAT_HEAD_IND] = 0;
        hpart->state = (uint32_t)Z8_SUBJ_STATE_ACTIVE;
        hpart->expired_flag = 0u;
        hpart->pos_src_mode = (uint32_t)Z8_COORD_SRC_TRACKED;
        hpart->size_src_mode = (uint32_t)Z8_COORD_SRC_TRACKED;
        hpart->trk_cx = 190;
        hpart->trk_cy = 128;
        hpart->trk_w = 150;
        hpart->trk_h = 150;
    }
    CHECK(zf_face_pick_largest(&g_br_db, &frame, 384, 256, &cand) == 1);
    CHECK(cand.cat == (uint32_t)Z8_CAT_FACE_IND);
    g_br_db.groups[0].state = 0u;
    CHECK(zf_face_pick_largest(&g_br_db, &frame, 384, 256, &cand) == 1);
    CHECK(cand.cat == (uint32_t)Z8_CAT_HEAD_IND && cand.group_id == 5);

    /* Body-only group is never a candidate. */
    {
        z8_subject_group_t *bgrp = &g_br_db.groups[3];
        z8_subject_part_t *bpart = &g_br_db.banks[Z8_CAT_BODY_IND].parts[0];
        g_br_db.groups[2].state = 0u;
        br_db_reset();
        g_br_db.frame_id = 200u;
        bgrp = &g_br_db.groups[3];
        bpart = &g_br_db.banks[Z8_CAT_BODY_IND].parts[0];
        bgrp->state = (uint32_t)Z8_SUBJ_STATE_ACTIVE;
        bgrp->group_id = 7;
        bgrp->all_parts_expired = 0u;
        bgrp->part_slot[Z8_CAT_BODY_IND] = 0;
        bpart->state = (uint32_t)Z8_SUBJ_STATE_ACTIVE;
        bpart->expired_flag = 0u;
        bpart->pos_src_mode = (uint32_t)Z8_COORD_SRC_TRACKED;
        bpart->size_src_mode = (uint32_t)Z8_COORD_SRC_TRACKED;
        bpart->trk_cx = 200;
        bpart->trk_cy = 128;
        bpart->trk_w = 150;
        bpart->trk_h = 150;
        CHECK(zf_face_pick_largest(&g_br_db, &frame, 384, 256, &cand) == 0);
    }

    br_db_reset();
    br_db_add_face(0, 192, 128, 40, 40);
    g_br_db.frame_id = 200u;
    rc = zf_face_enroll_capture(&g_br_db, &frame, 384, 256, &g_syn_a1a, &g_syn_land5,
                                g_syn_ws, sizeof(g_syn_ws), 0, emb, &bw, &bh, &gid);
    CHECK(rc == ZF_FACE_CAP_OK);
    CHECK(gid == 0 && bw > 50 && bh > 50);
    CHECK(emb[0] == 127);
    {
        zf_face_cand_t xc;
        int8_t emb2[64];
        int32_t bw2 = 0, bh2 = 0, gid2 = -1;
        memset(&xc, 0, sizeof(xc));
        memset(emb2, 0, sizeof(emb2));
        rc = zf_face_enroll_capture_ex(&g_br_db, &frame, 384, 256, &g_syn_a1a,
                                       &g_syn_land5, g_syn_ws, sizeof(g_syn_ws), 0,
                                       emb2, &bw2, &bh2, &gid2, &xc);
        CHECK(rc == ZF_FACE_CAP_OK);
        CHECK(gid2 == gid && bw2 == bw && bh2 == bh);
        CHECK(xc.group_id == gid && xc.w == bw && xc.h == bh);
        CHECK(xc.x1 == xc.x0 + xc.w && xc.y1 == xc.y0 + xc.h);
        CHECK(memcmp(emb2, emb, sizeof(emb)) == 0);
    }

    br_db_reset();
    br_db_add_face(0, 192, 128, 2, 2);
    g_br_db.frame_id = 201u;
    rc = zf_face_enroll_capture(&g_br_db, &frame, 384, 256, &g_syn_a1a, &g_syn_land5,
                                g_syn_ws, sizeof(g_syn_ws), 0, emb, &bw, &bh, &gid);
    CHECK(rc == ZF_FACE_CAP_TOO_SMALL);

    br_db_reset();
    g_br_db.frame_id = 202u;
    rc = zf_face_enroll_capture(&g_br_db, &frame, 384, 256, &g_syn_a1a, &g_syn_land5,
                                g_syn_ws, sizeof(g_syn_ws), 0, emb, &bw, &bh, &gid);
    CHECK(rc == ZF_FACE_CAP_NO_FACE);

    {
        int32_t lm[10] = {20000, 30000, 35000, 30000, 28000,
                          40000, 22000, 45000, 32000, 45000};
        CHECK(zf_face_landmarks_sane(lm, 1024, 682, 100, 100) == 1);
        lm[2] = lm[0];
        lm[3] = lm[1];
        CHECK(zf_face_landmarks_sane(lm, 1024, 682, 100, 100) == 0);
        lm[2] = 35000;
        lm[3] = 30000;
        lm[0] = -1;
        CHECK(zf_face_landmarks_sane(lm, 1024, 682, 100, 100) == 0);
    }

    {
        static z8_land5_model_t bad_l5;
        memcpy(&bad_l5, &g_syn_land5, sizeof(bad_l5));
        for (i = 0; i < 10; ++i) {
            bad_l5.q_fc2[i].bias = 2048;
        }
        br_db_reset();
        br_db_add_face(0, 192, 128, 40, 40);
        g_br_db.frame_id = 203u;
        rc = zf_face_enroll_capture(&g_br_db, &frame, 384, 256, &g_syn_a1a, &bad_l5,
                                    g_syn_ws, sizeof(g_syn_ws), 0, emb, &bw, &bh, &gid);
        CHECK(rc == ZF_FACE_CAP_BAD_LM);
    }

    /* Landmarks pass sanity check but are upside-down (Umeyama rejects -4):
     * enrollment must reject them instead of falling back to box crop. */
    {
        static z8_land5_model_t inv_l5;
        static const int32_t inv_pts[10] = {1800, 3200, 2300, 3200, 2050,
                                            2000, 1900, 800, 2200, 800};
        zf_face_cand_t cc;
        z8_land5_roi_t roi;
        int32_t lm_roi_inv[10];
        int32_t lm_fr_inv[10];
        int8_t *roi_buf = g_syn_ws;
        int8_t *crop_buf = g_syn_ws + Z8_LAND5_INPUT_BYTES;
        int8_t *scratch = crop_buf + 16384u;
        memcpy(&inv_l5, &g_syn_land5, sizeof(inv_l5));
        for (i = 0; i < 10; ++i) {
            inv_l5.q_fc2[i].bias = inv_pts[i];
        }
        br_db_reset();
        br_db_add_face(0, 192, 128, 40, 40);
        g_br_db.frame_id = 204u;
        CHECK(zf_face_pick_largest(&g_br_db, &frame, 384, 256, &cc) == 1);
        CHECK(z8_nv12_crop_land5_roi_48x48_rgb0(&frame, cc.x0, cc.y0, cc.x1, cc.y1, 307,
                                                &roi, roi_buf) == 0);
        CHECK(z8_land5_infer_scalar(&inv_l5, roi_buf, scratch, Z8_A1A_SCRATCH_BYTES,
                                    lm_roi_inv) == 0);
        z8_land5_roi_q12_to_frame_q8(&roi, lm_roi_inv, lm_fr_inv);
        CHECK(zf_face_landmarks_sane(lm_fr_inv, (int32_t)frame.width, (int32_t)frame.height,
                                     cc.w, cc.h) == 1);
        CHECK(z8_nv12_sim_align_64x64_rgb0(&frame, lm_fr_inv, crop_buf, NULL) != 0);
        rc = zf_face_enroll_capture(&g_br_db, &frame, 384, 256, &g_syn_a1a, &inv_l5,
                                    g_syn_ws, sizeof(g_syn_ws), 0, emb, &bw, &bh, &gid);
        CHECK(rc == ZF_FACE_CAP_BAD_LM);
    }

    br_db_reset();
    br_db_add_face(0, 192, 128, 40, 40);
    g_br_db.frame_id = 210u;
    rc = zf_face_enroll_capture(&g_br_db, &frame, 384, 256, &g_syn_a1a, &g_syn_land5,
                                g_syn_ws, sizeof(g_syn_ws), 0, emb, &bw, &bh, &gid);
    CHECK(rc == ZF_FACE_CAP_OK);
    CHECK(emb[0] == 127);

    zf_fg_init_empty(&g_syn_gal, fp, l5fp, 0u);
    CHECK(zf_fg_enroll(&g_syn_gal, 0u, emb, fp, l5fp) == 1);

    zf_bridge_reset(&ctx);
    memset(&st, 0, sizeof(st));
    st.magic = Z8_FACEPRIO_STATE_MAGIC;
    st.version = 1u;
    st.sim_thresh_q15 = 15073;
    st.margin_q15 = 0;
    rc = zf_reid_tick_a1a(&ctx, &st, &g_br_db, &g_syn_a1a, &g_syn_land5, &g_syn_gal,
                          &frame, 384, 256, g_syn_ws, sizeof(g_syn_ws), 0, 7000u);
    CHECK(rc == ZF_REID_TICK_MATCH);
    CHECK(st.reid_out.seq == 2u);
    CHECK(st.reid_out.matched_gid == 0);
    CHECK(st.reid_out.matched_person == 0);
    CHECK(st.reid_out.matched_frame_id == 210u);
    CHECK(st.reid_out.matched_sim_q15 > 32000);
    CHECK(st.reid_out.worker_runs == 1u && st.reid_out.worker_last_us == 7000u);
    CHECK(st.crops_extracted == 1u && st.gallery_persons == 1u);
    CHECK(st.active_backend == (uint32_t)Z8_FP_BACKEND_ARM_SCALAR);
    CHECK(atomic_load_explicit(&ctx.reid_seq, memory_order_relaxed) == 2u);
    CHECK(atomic_load_explicit(&ctx.reid_gid, memory_order_relaxed) == 0);
    CHECK(atomic_load_explicit(&ctx.reid_frame_id, memory_order_relaxed) == 210u);

    /* Cleared gallery -> NO_MATCH keeps prior mailbox (dispatch ages it out). */
    CHECK(zf_fg_clear_slot(&g_syn_gal, 0u, fp, l5fp) == 1);
    g_br_db.frame_id = 211u;
    rc = zf_reid_tick_a1a(&ctx, &st, &g_br_db, &g_syn_a1a, &g_syn_land5, &g_syn_gal,
                          &frame, 384, 256, g_syn_ws, sizeof(g_syn_ws), 0, 7001u);
    CHECK(rc == ZF_REID_TICK_NO_MATCH);
    CHECK(st.reid_out.seq == 4u && st.reid_out.matched_gid == -1);
    CHECK(atomic_load_explicit(&ctx.reid_seq, memory_order_relaxed) == 2u);

    /* frame_id == 0 guard -> STALE_FRAME and clear mailbox. */
    g_br_db.frame_id = 0u;
    rc = zf_reid_tick_a1a(&ctx, &st, &g_br_db, &g_syn_a1a, &g_syn_land5, &g_syn_gal,
                          &frame, 384, 256, g_syn_ws, sizeof(g_syn_ws), 0, 7002u);
    CHECK(rc == ZF_REID_TICK_STALE_FRAME);
    CHECK(atomic_load_explicit(&ctx.reid_seq, memory_order_relaxed) == 0u);

    /* Misaligned / undersized workspace -> INVALID. */
    g_br_db.frame_id = 212u;
    rc = zf_reid_tick_a1a(&ctx, &st, &g_br_db, &g_syn_a1a, &g_syn_land5, &g_syn_gal,
                          &frame, 384, 256, g_syn_ws + 1, sizeof(g_syn_ws) - 1, 0, 7003u);
    CHECK(rc == ZF_REID_TICK_INVALID);

    /* Bad model magic -> worker -2 -> BAD_MAGIC. */
    {
        static z8_a1a_model_t bad;
        memcpy(&bad, &g_syn_a1a, sizeof(bad));
        bad.magic = 0u;
        rc = zf_reid_tick_a1a(&ctx, &st, &g_br_db, &bad, &g_syn_land5, &g_syn_gal,
                              &frame, 384, 256, g_syn_ws, sizeof(g_syn_ws), 0, 7004u);
        CHECK(rc == ZF_REID_TICK_BAD_MAGIC);
    }
    return 0;
}

static uint8_t g_cio_data[131072];
static uint8_t g_cio_out[131072];
static uint32_t g_cio_size;
static uint32_t g_cio_pos;
static uint32_t g_cio_calls;
static uint32_t g_cio_max_req;
static uint32_t g_cio_cap;
static uint32_t g_cio_fail_at;
static uint32_t g_cio_fail_rc;
static int g_cio_zero;
static int g_cio_over;

static void cio_reset(void)
{
    g_cio_size = 0u;
    g_cio_pos = 0u;
    g_cio_calls = 0u;
    g_cio_max_req = 0u;
    g_cio_cap = 0u;
    g_cio_fail_at = 0u;
    g_cio_fail_rc = 0u;
    g_cio_zero = 0;
    g_cio_over = 0;
}

static uint32_t mock_cio_read(int32_t fd, void *buf, uint32_t bytes, uint32_t *done)
{
    (void)fd;
    g_cio_calls++;
    if (bytes > g_cio_max_req) {
        g_cio_max_req = bytes;
    }
    if (bytes > ZF_CARD_IO_CHUNK) {
        *done = 0u;
        return UINT32_C(0x80000002);
    }
    if (g_cio_fail_at != 0u && g_cio_pos >= g_cio_fail_at) {
        *done = 0u;
        return g_cio_fail_rc ? g_cio_fail_rc : UINT32_C(0x80000004);
    }
    if (g_cio_zero) {
        *done = 0u;
        return 0u;
    }
    if (g_cio_over) {
        *done = bytes + 1u;
        return 0u;
    }
    {
        uint32_t n = bytes;
        uint32_t avail = (g_cio_pos < g_cio_size) ? (g_cio_size - g_cio_pos) : 0u;
        if (n > avail) n = avail;
        if (g_cio_cap != 0u && n > g_cio_cap) n = g_cio_cap;
        if (n != 0u) memcpy(buf, g_cio_data + g_cio_pos, n);
        g_cio_pos += n;
        *done = n;
    }
    return 0u;
}

static uint32_t mock_cio_write(int32_t fd, const void *buf, uint32_t bytes, uint32_t *done,
                               void *ctx)
{
    (void)fd;
    (void)ctx;
    g_cio_calls++;
    if (bytes > g_cio_max_req) {
        g_cio_max_req = bytes;
    }
    if (bytes > ZF_CARD_IO_CHUNK) {
        *done = 0u;
        return UINT32_C(0x80000002);
    }
    if (g_cio_fail_at != 0u && g_cio_pos >= g_cio_fail_at) {
        *done = 0u;
        return g_cio_fail_rc ? g_cio_fail_rc : UINT32_C(0x80000004);
    }
    if (g_cio_zero) {
        *done = 0u;
        return 0u;
    }
    if (g_cio_over) {
        *done = bytes + 1u;
        return 0u;
    }
    {
        uint32_t n = bytes;
        if (g_cio_cap != 0u && n > g_cio_cap) n = g_cio_cap;
        if (g_cio_pos + n > (uint32_t)sizeof(g_cio_data)) {
            *done = 0u;
            return UINT32_C(0x80000003);
        }
        if (n != 0u) memcpy(g_cio_data + g_cio_pos, buf, n);
        g_cio_pos += n;
        *done = n;
    }
    return 0u;
}

static int test_card_io_chunks(void)
{
    uint32_t i, done, rc;

    for (i = 0u; i < 106592u; ++i) {
        g_cio_data[i] = (uint8_t)((i * 37u + 11u) & 0xffu);
    }

    /* A1A model size: 106,592 B = 209 requests of <=511 B. */
    cio_reset();
    g_cio_size = 106592u;
    memset(g_cio_out, 0, sizeof(g_cio_out));
    rc = zf_card_io_read_chunked(mock_cio_read, 7, g_cio_out, 106592u, &done);
    CHECK(rc == 0u);
    CHECK(done == 106592u);
    CHECK(g_cio_calls == 209u);
    CHECK(g_cio_max_req == ZF_CARD_IO_CHUNK);
    CHECK(g_cio_pos == 106592u);
    CHECK(memcmp(g_cio_out, g_cio_data, 106592u) == 0);

    /* L5 model size: 29,984 B = 59 requests. */
    cio_reset();
    g_cio_size = 29984u;
    memset(g_cio_out, 0, sizeof(g_cio_out));
    rc = zf_card_io_read_chunked(mock_cio_read, 7, g_cio_out, 29984u, &done);
    CHECK(rc == 0u);
    CHECK(done == 29984u);
    CHECK(g_cio_calls == 59u);
    CHECK(g_cio_max_req == ZF_CARD_IO_CHUNK);
    CHECK(memcmp(g_cio_out, g_cio_data, 29984u) == 0);

    /* Gallery size: 17,024 B = 34 requests. */
    cio_reset();
    g_cio_size = 17024u;
    memset(g_cio_out, 0, sizeof(g_cio_out));
    rc = zf_card_io_read_chunked(mock_cio_read, 7, g_cio_out, 17024u, &done);
    CHECK(rc == 0u);
    CHECK(done == 17024u);
    CHECK(g_cio_calls == 34u);
    CHECK(g_cio_max_req == ZF_CARD_IO_CHUNK);
    CHECK(memcmp(g_cio_out, g_cio_data, 17024u) == 0);

    /* Short reads still assemble the full request. */
    cio_reset();
    g_cio_size = 2048u;
    g_cio_cap = 100u;
    memset(g_cio_out, 0, sizeof(g_cio_out));
    rc = zf_card_io_read_chunked(mock_cio_read, 7, g_cio_out, 2048u, &done);
    CHECK(rc == 0u);
    CHECK(done == 2048u);
    CHECK(g_cio_calls == 21u);
    CHECK(g_cio_max_req <= ZF_CARD_IO_CHUNK);
    CHECK(memcmp(g_cio_out, g_cio_data, 2048u) == 0);

    /* EOF/short data: rc=0 with done<bytes (caller maps to state 1 '!'). */
    cio_reset();
    g_cio_size = 1000u;
    memset(g_cio_out, 0, sizeof(g_cio_out));
    rc = zf_card_io_read_chunked(mock_cio_read, 7, g_cio_out, 1024u, &done);
    CHECK(rc == 0u);
    CHECK(done == 1000u);
    CHECK(memcmp(g_cio_out, g_cio_data, 1000u) == 0);

    /* Device read error propagates with the partial byte count. */
    cio_reset();
    g_cio_size = 2048u;
    g_cio_fail_at = 600u;
    g_cio_fail_rc = UINT32_C(0x80000005);
    rc = zf_card_io_read_chunked(mock_cio_read, 7, g_cio_out, 2048u, &done);
    CHECK(rc == UINT32_C(0x80000005));
    CHECK(done > 0u && done < 2048u);

    /* done > want is rejected as an internal/status failure. */
    cio_reset();
    g_cio_size = 1024u;
    g_cio_over = 1;
    rc = zf_card_io_read_chunked(mock_cio_read, 7, g_cio_out, 1024u, &done);
    CHECK(rc == UINT32_C(0x80000001));
    CHECK(done == 0u);

    /* Zero-progress read stops cleanly as short/EOF. */
    cio_reset();
    g_cio_zero = 1;
    rc = zf_card_io_read_chunked(mock_cio_read, 7, g_cio_out, 64u, &done);
    CHECK(rc == 0u);
    CHECK(done == 0u);

    /* Invalid read arguments. */
    cio_reset();
    CHECK(zf_card_io_read_chunked(NULL, 0, g_cio_out, 16u, &done) != 0u);
    CHECK(zf_card_io_read_chunked(mock_cio_read, 0, g_cio_out, 16u, NULL) != 0u);
    CHECK(zf_card_io_read_chunked(mock_cio_read, 0, NULL, 16u, &done) != 0u);
    CHECK(zf_card_io_read_chunked(mock_cio_read, 0, g_cio_out, 0u, &done) == 0u && done == 0u);

    /* Writes: 17,024 B gallery in 34 requests of <=511 B. */
    for (i = 0u; i < 17024u; ++i) {
        g_cio_out[i] = (uint8_t)((i * 13u + 7u) & 0xffu);
    }
    cio_reset();
    memset(g_cio_data, 0, sizeof(g_cio_data));
    rc = zf_card_io_write_chunked(mock_cio_write, 3, g_cio_out, 17024u, &done);
    CHECK(rc == 0u);
    CHECK(done == 17024u);
    CHECK(g_cio_calls == 34u);
    CHECK(g_cio_max_req == ZF_CARD_IO_CHUNK);
    CHECK(g_cio_pos == 17024u);
    CHECK(memcmp(g_cio_data, g_cio_out, 17024u) == 0);

    /* Short writes advance by the reported count. */
    cio_reset();
    memset(g_cio_data, 0, sizeof(g_cio_data));
    g_cio_cap = 128u;
    rc = zf_card_io_write_chunked(mock_cio_write, 3, g_cio_out, 1024u, &done);
    CHECK(rc == 0u);
    CHECK(done == 1024u);
    CHECK(g_cio_calls == 8u);
    CHECK(g_cio_max_req <= ZF_CARD_IO_CHUNK);
    CHECK(memcmp(g_cio_data, g_cio_out, 1024u) == 0);

    /* Write error propagates. */
    cio_reset();
    g_cio_fail_at = 600u;
    g_cio_fail_rc = UINT32_C(0x80000006);
    rc = zf_card_io_write_chunked(mock_cio_write, 3, g_cio_out, 2048u, &done);
    CHECK(rc == UINT32_C(0x80000006));
    CHECK(done > 0u && done < 2048u);

    /* Zero-progress write fails (no infinite loop). */
    cio_reset();
    g_cio_zero = 1;
    rc = zf_card_io_write_chunked(mock_cio_write, 3, g_cio_out, 64u, &done);
    CHECK(rc == UINT32_C(0x80000001));
    CHECK(done == 0u);

    /* Write done > want fails. */
    cio_reset();
    g_cio_over = 1;
    rc = zf_card_io_write_chunked(mock_cio_write, 3, g_cio_out, 64u, &done);
    CHECK(rc == UINT32_C(0x80000001));
    CHECK(done == 0u);

    /* 64 B config write stays one request (no behavior change). */
    cio_reset();
    memset(g_cio_data, 0, 64u);
    rc = zf_card_io_write_chunked(mock_cio_write, 3, g_cio_out, 64u, &done);
    CHECK(rc == 0u);
    CHECK(done == 64u);
    CHECK(g_cio_calls == 1u);
    CHECK(g_cio_max_req == 64u);
    CHECK(memcmp(g_cio_data, g_cio_out, 64u) == 0);

    /* Invalid write arguments. */
    cio_reset();
    CHECK(zf_card_io_write_chunked(NULL, 0, g_cio_out, 16u, &done) != 0u);
    CHECK(zf_card_io_write_chunked(mock_cio_write, 0, g_cio_out, 16u, NULL) != 0u);
    CHECK(zf_card_io_write_chunked(mock_cio_write, 0, NULL, 16u, &done) != 0u);
    CHECK(zf_card_io_write_chunked(mock_cio_write, 0, g_cio_out, 0u, &done) == 0u && done == 0u);
    return 0;
}

static int test_face_img_format(void)
{
    static zf_face_img_file_t f;
    static zf_face_img_file_t g;
    static uint16_t pix[ZF_FACE_IMG_PIXELS];
    uint32_t i;

    CHECK(ZF_FACE_IMG_HEADER_BYTES == 64u);
    CHECK(ZF_FACE_IMG_PIXELS == 4096u);
    CHECK(ZF_FACE_IMG_TOTAL_BYTES == 8256u);
    CHECK(sizeof(zf_face_img_file_t) == ZF_FACE_IMG_TOTAL_BYTES);
    CHECK(zf_face_img_crc32("123456789", 9u) == UINT32_C(0xCBF43926));
    CHECK(zf_face_img_crc32(NULL, 9u) == 0u);

    for (i = 0u; i < ZF_FACE_IMG_PIXELS; ++i) {
        pix[i] = (uint16_t)((i * 31u) & 0xFFFFu);
    }
    zf_face_img_build(&f, 3u, pix);
    CHECK(f.hdr.magic == ZF_FACE_IMG_MAGIC);
    CHECK(f.hdr.version == ZF_FACE_IMG_VERSION);
    CHECK(f.hdr.header_bytes == ZF_FACE_IMG_HEADER_BYTES);
    CHECK(f.hdr.total_bytes == ZF_FACE_IMG_TOTAL_BYTES);
    CHECK(f.hdr.slot == 3u && f.hdr.valid == 1u);
    CHECK(f.hdr.width == 64u && f.hdr.height == 64u);
    CHECK(f.hdr.format == ZF_FACE_IMG_FORMAT_RGB565);
    CHECK(memcmp(f.pixels, pix, sizeof(pix)) == 0);
    CHECK(zf_face_img_valid(&f, 3u) == 1);
    CHECK(zf_face_img_valid(&f, 2u) == 0);
    CHECK(zf_face_img_valid(NULL, 3u) == 0);
    CHECK(zf_face_img_check(&f, 3u) == 0);
    CHECK(zf_face_img_check(&f, 2u) == 4);
    CHECK(zf_face_img_check(NULL, 3u) == 1);

    memcpy(&g, &f, sizeof(g));
    g.pixels[123] ^= 1u;
    CHECK(zf_face_img_valid(&g, 3u) == 0);
    memcpy(&g, &f, sizeof(g));
    g.hdr.crc32 ^= 1u;
    CHECK(zf_face_img_valid(&g, 3u) == 0);
    memcpy(&g, &f, sizeof(g));
    g.hdr.magic ^= 1u;
    CHECK(zf_face_img_valid(&g, 3u) == 0);
    memcpy(&g, &f, sizeof(g));
    g.hdr.version = 2u;
    CHECK(zf_face_img_valid(&g, 3u) == 0);
    memcpy(&g, &f, sizeof(g));
    g.hdr.total_bytes = 8255u;
    CHECK(zf_face_img_valid(&g, 3u) == 0);
    memcpy(&g, &f, sizeof(g));
    g.hdr.valid = 0u;
    CHECK(zf_face_img_valid(&g, 3u) == 0);
    memcpy(&g, &f, sizeof(g));
    g.hdr.width = 32u;
    CHECK(zf_face_img_valid(&g, 3u) == 0);
    memcpy(&g, &f, sizeof(g));
    g.hdr.header_bytes = 60u;
    CHECK(zf_face_img_valid(&g, 3u) == 0);

    memcpy(&g, &f, sizeof(g));
    g.hdr.magic ^= 1u;
    CHECK(zf_face_img_check(&g, 3u) == 2);
    memcpy(&g, &f, sizeof(g));
    g.hdr.width = 32u;
    CHECK(zf_face_img_check(&g, 3u) == 3);
    memcpy(&g, &f, sizeof(g));
    g.hdr.valid = 0u;
    CHECK(zf_face_img_check(&g, 3u) == 5);
    memcpy(&g, &f, sizeof(g));
    g.pixels[123] ^= 1u;
    CHECK(zf_face_img_check(&g, 3u) == 6);

    zf_face_img_clear(&g, 3u);
    CHECK(g.hdr.magic == ZF_FACE_IMG_MAGIC && g.hdr.valid == 0u);
    CHECK(zf_face_img_check(&g, 3u) == 5);
    CHECK(g.hdr.crc32 == zf_face_img_crc32((const uint8_t *)&g + 16u,
                                           ZF_FACE_IMG_TOTAL_BYTES - 16u));
    CHECK(zf_face_img_valid(&g, 3u) == 0);
    for (i = 0u; i < ZF_FACE_IMG_PIXELS; ++i) {
        CHECK(g.pixels[i] == 0u);
    }

    /* RGB565 -> RGBA8 expansion (pure red/green/blue/white/black). */
    {
        static uint16_t c5[ZF_FACE_IMG_PIXELS];
        static uint8_t rgba8[ZF_FACE_IMG_PIXELS * 4u];
        memset(c5, 0, sizeof(c5));
        c5[0] = 0xF800u;
        c5[1] = 0x07E0u;
        c5[2] = 0x001Fu;
        c5[3] = 0xFFFFu;
        c5[4] = 0x0000u;
        zf_face_img_to_rgba8(c5, rgba8);
        CHECK(rgba8[0] == 255u && rgba8[1] == 0u && rgba8[2] == 0u && rgba8[3] == 255u);
        CHECK(rgba8[4] == 0u && rgba8[5] == 255u && rgba8[6] == 0u && rgba8[7] == 255u);
        CHECK(rgba8[8] == 0u && rgba8[9] == 0u && rgba8[10] == 255u && rgba8[11] == 255u);
        CHECK(rgba8[12] == 255u && rgba8[13] == 255u && rgba8[14] == 255u && rgba8[15] == 255u);
        CHECK(rgba8[16] == 0u && rgba8[17] == 0u && rgba8[18] == 0u && rgba8[19] == 255u);
        CHECK(rgba8[20] == 0u && rgba8[21] == 0u && rgba8[22] == 0u && rgba8[23] == 255u);
        for (i = 0u; i < ZF_FACE_IMG_PIXELS; ++i) {
            uint32_t p = (uint32_t)c5[i];
            uint32_t r5 = (p >> 11) & 31u, g6 = (p >> 5) & 63u, b5 = p & 31u;
            CHECK(rgba8[i * 4u + 0u] == (uint8_t)((r5 << 3) | (r5 >> 2)));
            CHECK(rgba8[i * 4u + 1u] == (uint8_t)((g6 << 2) | (g6 >> 4)));
            CHECK(rgba8[i * 4u + 2u] == (uint8_t)((b5 << 3) | (b5 >> 2)));
            CHECK(rgba8[i * 4u + 3u] == 0xFFu);
        }
    }
    return 0;
}

static int test_face_img_pack(void)
{
    enum { W = 640, H = 480, STRIDE = 704, TH = 240 };
    static uint8_t y_s[STRIDE * H];
    static uint8_t uv_s[STRIDE * TH];
    static uint8_t y_t[W * H];
    static uint8_t uv_t[W * TH];
    static uint16_t out_s[ZF_FACE_IMG_PIXELS];
    static uint16_t out_t[ZF_FACE_IMG_PIXELS];
    static uint16_t ref[ZF_FACE_IMG_PIXELS];
    static uint16_t full[ZF_FACE_IMG_PIXELS];
    static zf_face_img_file_t f;
    z8_nv12_frame_t fs, ft, bad;
    uint32_t x, y;

    /* Deterministic gradient frame with distinct U/V pattern. */
    for (y = 0u; y < H; ++y) {
        for (x = 0u; x < W; ++x) {
            uint8_t v = (uint8_t)((x * 3u + y * 2u + ((x ^ y) & 31u)) & 0xFFu);
            y_s[y * STRIDE + x] = v;
            y_t[y * W + x] = v;
        }
        for (x = W; x < STRIDE; ++x) {
            y_s[y * STRIDE + x] = 0xAAu; /* padding must never be read */
        }
    }
    for (y = 0u; y < TH; ++y) {
        for (x = 0u; x < STRIDE; ++x) {
            uint8_t v = (uint8_t)((x * 5u + y * 7u + 64u) & 0xFFu);
            if (x < W) {
                uv_s[y * STRIDE + x] = v;
                uv_t[y * W + x] = v;
            } else {
                uv_s[y * STRIDE + x] = 0x55u;
            }
        }
    }
    memset(&fs, 0, sizeof(fs));
    fs.y_plane = y_s;
    fs.uv_plane = uv_s;
    fs.width = W;
    fs.height = H;
    fs.y_stride = STRIDE;
    fs.uv_stride = STRIDE;
    ft.y_plane = y_t;
    ft.uv_plane = uv_t;
    ft.width = W;
    ft.height = H;
    ft.y_stride = W;
    ft.uv_stride = W;

    CHECK(zf_face_img_pack_rgb565_from_nv12(&fs, 200, 120, 360, 320, out_s) == 1);
    CHECK(zf_face_img_pack_rgb565_from_nv12(&ft, 200, 120, 360, 320, out_t) == 1);
    CHECK(memcmp(out_s, out_t, sizeof(out_s)) == 0); /* stride-aware */
    CHECK(z8_face_vault_pack_rgb565_from_nv12(y_t, uv_t, W, H, 200, 120, 360, 320, ref) == 1);
    CHECK(memcmp(out_t, ref, sizeof(ref)) == 0); /* matches FaceVault at stride==width */

    /* bbox clamp (extends past frame) stays valid; degenerate box = full frame */
    CHECK(zf_face_img_pack_rgb565_from_nv12(&fs, 560, 400, 900, 700, out_t) == 1);
    CHECK(zf_face_img_pack_rgb565_from_nv12(&ft, 0, 0, W, H, full) == 1);
    CHECK(zf_face_img_pack_rgb565_from_nv12(&ft, 10, 10, 12, 12, out_t) == 1);
    CHECK(memcmp(out_t, full, sizeof(full)) == 0);
    CHECK(zf_face_img_pack_rgb565_from_nv12(&ft, -50, -50, -40, -30, out_t) == 1);
    CHECK(memcmp(out_t, full, sizeof(full)) == 0);

    /* invalid inputs */
    CHECK(zf_face_img_pack_rgb565_from_nv12(NULL, 0, 0, 4, 4, out_t) == 0);
    CHECK(zf_face_img_pack_rgb565_from_nv12(&ft, 0, 0, 4, 4, NULL) == 0);
    bad = ft;
    bad.y_plane = NULL;
    CHECK(zf_face_img_pack_rgb565_from_nv12(&bad, 0, 0, 4, 4, out_t) == 0);
    bad = ft;
    bad.uv_plane = NULL;
    CHECK(zf_face_img_pack_rgb565_from_nv12(&bad, 0, 0, 4, 4, out_t) == 0);
    bad = ft;
    bad.width = 4;
    bad.height = 4;
    CHECK(zf_face_img_pack_rgb565_from_nv12(&bad, 0, 0, 4, 4, out_t) == 0);
    bad = ft;
    bad.y_stride = 600;
    CHECK(zf_face_img_pack_rgb565_from_nv12(&bad, 0, 0, 4, 4, out_t) == 0);
    bad = ft;
    bad.uv_stride = 600;
    CHECK(zf_face_img_pack_rgb565_from_nv12(&bad, 0, 0, 4, 4, out_t) == 0);

    /* build_from_nv12 seals a valid container with the packed pixels */
    CHECK(zf_face_img_build_from_nv12(&f, 5u, &fs, 200, 120, 360, 320) == 1);
    CHECK(zf_face_img_valid(&f, 5u) == 1);
    CHECK(zf_face_img_valid(&f, 4u) == 0);
    CHECK(memcmp(f.pixels, out_s, sizeof(out_s)) == 0);
    CHECK(zf_face_img_build_from_nv12(&f, 5u, &bad, 0, 0, 4, 4) == 0);
    CHECK(f.hdr.magic == 0u && f.hdr.valid == 0u);
    return 0;
}

static int test_reid_diag_stats(void)
{
    z8_nv12_frame_t frame;
    zf_bridge_ctx_t ctx;
    z8_faceprio_state_t st;
    zf_face_worker_stats_t ws;
    zf_bridge_select_diag_t sd;
    z8_selection_list_t sl;
    int8_t emb[64];
    uint32_t fp, l5fp;
    int rc;
    uint64_t r;
    uint32_t applied_before;

    synth_a1a_init(&g_syn_a1a);
    synth_land5_init(&g_syn_land5);
    fp = g_syn_a1a.model_fingerprint;
    l5fp = g_syn_land5.model_fingerprint;
    memset(g_reid_y, 0x80, sizeof(g_reid_y));
    memset(g_reid_uv, 0x80, sizeof(g_reid_uv));
    memset(&frame, 0, sizeof(frame));
    frame.y_plane = g_reid_y;
    frame.uv_plane = g_reid_uv;
    frame.width = 1024u;
    frame.height = 682u;
    frame.y_stride = 1024u;
    frame.uv_stride = 1024u;

    br_db_reset();
    br_db_add_face(0, 192, 128, 40, 40);
    g_br_db.frame_id = 220u;
    memset(emb, 0, sizeof(emb));
    rc = zf_face_enroll_capture(&g_br_db, &frame, 384, 256, &g_syn_a1a, &g_syn_land5,
                                g_syn_ws, sizeof(g_syn_ws), 0, emb, NULL, NULL, NULL);
    CHECK(rc == ZF_FACE_CAP_OK);
    zf_fg_init_empty(&g_syn_gal, fp, l5fp, 0u);
    CHECK(zf_fg_enroll(&g_syn_gal, 0u, emb, fp, l5fp) == 1);

    zf_bridge_reset(&ctx);
    memset(&st, 0, sizeof(st));
    st.magic = Z8_FACEPRIO_STATE_MAGIC;
    st.version = 1u;
    st.sim_thresh_q15 = 15073;
    st.margin_q15 = 0;
    memset(&ws, 0xA5, sizeof(ws));
    rc = zf_reid_tick_a1a_stats(&ctx, &st, &g_br_db, &g_syn_a1a, &g_syn_land5, &g_syn_gal,
                                &frame, 384, 256, g_syn_ws, sizeof(g_syn_ws), 0, 4321u, &ws);
    CHECK(rc == ZF_REID_TICK_MATCH);
    CHECK(st.reid_out.matched_gid == 0);
    CHECK(ws.attempts == 1u && ws.align_ok == 1u);
    CHECK(ws.fallback == 0u && ws.fail == 0u);
    CHECK(ws.best_sim_q15 > 32000);
    CHECK(atomic_load_explicit(&ctx.reid_db, memory_order_relaxed) == (uintptr_t)&g_br_db);

    /* Matching db pointer: dispatch applies gid 0 (secondary -> primary). */
    g_br_orig_ret = 0x1234ULL;
    g_br_fill_mode = 1;
    atomic_store_explicit(&ctx.mode, (uint32_t)Z8_FP_MODE_REID, memory_order_relaxed);
    atomic_store_explicit(&ctx.db_ptr, (uintptr_t)&g_br_db, memory_order_relaxed);
    br_sl_reset(&sl);
    r = zf_bridge_dispatch(&ctx, br_fake_orig, ZF_BR_MSG_REQ_SELECT, &sl);
    CHECK(r == 0x1234ULL);
    zf_bridge_select_status(&ctx, &sd);
    CHECK(sd.why == ZF_BR_WHY_APPLIED && sd.gid == 0);
    CHECK(sl.entries[1].group_id == 0 && sl.entries[1].selection_rank == (uint32_t)Z8_RANK_PRIMARY);

    /* Different SubjectDb pointer: REID_DB (why 15), no swap, applied unchanged. */
    applied_before = atomic_load_explicit(&ctx.applied, memory_order_relaxed);
    zf_bridge_reid_publish_db(&ctx, 0, 220u, (uintptr_t)&g_br_db + 0x100u);
    br_sl_reset(&sl);
    r = zf_bridge_dispatch(&ctx, br_fake_orig, ZF_BR_MSG_REQ_SELECT, &sl);
    CHECK(r == 0x1234ULL);
    zf_bridge_select_status(&ctx, &sd);
    CHECK(sd.why == ZF_BR_WHY_REID_DB && sd.gid == 0);
    CHECK(sd.age == 0);
    CHECK(sl.entries[0].group_id == 1 && sl.entries[0].selection_rank == (uint32_t)Z8_RANK_PRIMARY);
    CHECK(atomic_load_explicit(&ctx.applied, memory_order_relaxed) == applied_before);

    /* Legacy publisher with db_ptr=0 is still accepted. */
    zf_bridge_reid_publish(&ctx, 0, 220u);
    br_sl_reset(&sl);
    r = zf_bridge_dispatch(&ctx, br_fake_orig, ZF_BR_MSG_REQ_SELECT, &sl);
    CHECK(r == 0x1234ULL);
    zf_bridge_select_status(&ctx, &sd);
    CHECK(sd.why == ZF_BR_WHY_APPLIED && sd.gid == 0);

    /* Early error still zeroes the stats struct. */
    memset(&ws, 0xA5, sizeof(ws));
    rc = zf_reid_tick_a1a_stats(&ctx, &st, &g_br_db, &g_syn_a1a, &g_syn_land5, &g_syn_gal,
                                &frame, 0, 256, g_syn_ws, sizeof(g_syn_ws), 0, 0u, &ws);
    CHECK(rc == ZF_REID_TICK_BAD_FRAME);
    CHECK(ws.attempts == 0u && ws.align_ok == 0u && ws.fallback == 0u && ws.fail == 0u);
    CHECK(ws.best_sim_q15 == -32768);
    return 0;
}


static int test_bridge_inject(void)
{
    zf_bridge_ctx_t ctx;
    zf_bridge_inj_view_t v;
    zf_bridge_inj_state_t st;
    zf_bridge_inj_diag_t dg;
    volatile uint32_t src_cmd, ss_cmd, ss_reason;
    volatile int32_t src_slot, src_gid, ss_slot, ss_gid;
    uint32_t main_track[64];
    uint32_t prev_snap[64];
    uint32_t wi;

    zf_bridge_reset(&ctx);
    zf_bridge_inj_status(&ctx, &dg);
    CHECK(dg.attempts == 0u && dg.last_cmd == ZF_BR_INJ_UNSET &&
          dg.last_reason == ZF_BR_INJ_UNSET && dg.rej_head == 0u &&
          dg.rej_src_cmd == 0u && dg.cmd_mask == 0u);
    zf_bridge_inj_status(NULL, &dg);
    CHECK(dg.attempts == 0u && dg.last_cmd == ZF_BR_INJ_UNSET &&
          dg.last_reason == ZF_BR_INJ_UNSET && dg.rej_head == 0u &&
          dg.rej_src_cmd == 0u && dg.cmd_mask == 0u);
    zf_bridge_inj_status(&ctx, NULL);

    src_cmd = 0u; src_slot = 7; src_gid = 0;
    ss_cmd = 99u; ss_slot = 99; ss_gid = 99; ss_reason = 0u;
    v.src_cmd = &src_cmd; v.src_slot = &src_slot; v.src_gid = &src_gid;
    v.ss_cmd = &ss_cmd; v.ss_slot = &ss_slot; v.ss_gid = &ss_gid;
    v.ss_reason = &ss_reason;
    for (wi = 0u; wi < 64u; ++wi) { main_track[wi] = 0x1000u + wi; prev_snap[wi] = 0u; }
    v.main_track = main_track; v.prev_snap = prev_snap;

    br_db_reset();
    br_db_add_face(1, 100, 50, 20, 20);
    br_db_add_head(1, 100, 50, 24, 24);
    br_db_add_face(2, 300, 50, 20, 20);
    br_db_add_head(2, 300, 50, 24, 24);
    g_br_db.frame_id = 100u;
    atomic_store_explicit(&ctx.mode, (uint32_t)Z8_FP_MODE_REID, memory_order_relaxed);
    atomic_store_explicit(&ctx.db_ptr, (uintptr_t)&g_br_db, memory_order_relaxed);
    zf_bridge_reid_publish_db(&ctx, 2, 100u, (uintptr_t)&g_br_db);

    /* reject non-REID mode before touching source */
    CHECK(zf_bridge_inj_prepare(&ctx, (uint32_t)Z8_FP_MODE_LEFTMOST, &g_br_db, 1, &v, &st) == 0);
    CHECK(src_cmd == 0u && src_gid == 0 && st.armed == 0);
    zf_bridge_inj_status(&ctx, &dg);
    CHECK(dg.last_reason == ZF_BR_INJ_BAD_MODE && dg.attempts == 0u && dg.last_cmd == 0u);

    /* success: gid first then cmd=6, verify, finish restores source + SS + reason */
    CHECK(zf_bridge_inj_prepare(&ctx, (uint32_t)Z8_FP_MODE_REID, &g_br_db, 1, &v, &st) == 1);
    CHECK(st.armed == 1 && st.target_gid == 2 && st.saved_cmd == 0u && st.saved_slot == 7 &&
          st.saved_gid == 0);
    CHECK(src_gid == 2 && src_cmd == 6u && src_slot == 7);
    zf_bridge_inj_status(&ctx, &dg);
    CHECK(dg.attempts == 1u && dg.last_cmd == 0u && dg.last_reason == ZF_BR_INJ_OK &&
          dg.rej_head == 0u && dg.rej_src_cmd == 0u && dg.cmd_mask == 1u);
    ss_cmd = 6u; ss_slot = 0; ss_gid = 2; ss_reason = 2u;
    zf_bridge_inj_finish(&v, &st);
    CHECK(st.armed == 0);
    CHECK(src_cmd == 0u && src_gid == 0 && src_slot == 7);
    CHECK(ss_cmd == 0u && ss_slot == 7 && ss_gid == 0 && ss_reason == 0u);
    for (wi = 0u; wi < 64u; ++wi) { CHECK(prev_snap[wi] == main_track[wi]); }
    zf_bridge_inj_finish(&v, &st); /* disarmed finish is a no-op */
    CHECK(src_cmd == 0u && src_gid == 0);

    /* source cmd != 0 (manual / non-auto) blocks injection */
    src_cmd = 2u; src_gid = 9; ss_cmd = 99u; ss_slot = 99; ss_gid = 99; ss_reason = 0u;
    CHECK(zf_bridge_inj_prepare(&ctx, (uint32_t)Z8_FP_MODE_REID, &g_br_db, 1, &v, &st) == 0);
    CHECK(src_cmd == 2u && src_gid == 9 && st.armed == 0);
    zf_bridge_inj_status(&ctx, &dg);
    CHECK(dg.last_reason == ZF_BR_INJ_SRC_CMD && dg.last_cmd == 2u && dg.attempts == 1u &&
          dg.rej_src_cmd == 1u && dg.cmd_mask == 5u);
    src_cmd = 0u; src_gid = 0;

    /* stale mailbox / different db pointer -> r2 */
    zf_bridge_reid_publish_db(&ctx, 2, 80u, (uintptr_t)&g_br_db);
    CHECK(zf_bridge_inj_prepare(&ctx, (uint32_t)Z8_FP_MODE_REID, &g_br_db, 1, &v, &st) == 0);
    zf_bridge_inj_status(&ctx, &dg);
    CHECK(dg.last_reason == ZF_BR_INJ_MAILBOX && src_cmd == 0u);
    zf_bridge_reid_publish_db(&ctx, 2, 100u, (uintptr_t)&g_br_db + 0x100u);
    CHECK(zf_bridge_inj_prepare(&ctx, (uint32_t)Z8_FP_MODE_REID, &g_br_db, 1, &v, &st) == 0);
    zf_bridge_inj_status(&ctx, &dg);
    CHECK(dg.last_reason == ZF_BR_INJ_MAILBOX);
    zf_bridge_reid_publish_db(&ctx, 2, 100u, (uintptr_t)&g_br_db);

    /* group_id != slot -> r3; inactive/expired -> r3 */
    g_br_db.groups[2].group_id = 5;
    CHECK(zf_bridge_inj_prepare(&ctx, (uint32_t)Z8_FP_MODE_REID, &g_br_db, 1, &v, &st) == 0);
    zf_bridge_inj_status(&ctx, &dg);
    CHECK(dg.last_reason == ZF_BR_INJ_BAD_GROUP && src_cmd == 0u && src_gid == 0);
    g_br_db.groups[2].group_id = 2;
    g_br_db.groups[2].all_parts_expired = 1u;
    CHECK(zf_bridge_inj_prepare(&ctx, (uint32_t)Z8_FP_MODE_REID, &g_br_db, 1, &v, &st) == 0);
    zf_bridge_inj_status(&ctx, &dg);
    CHECK(dg.last_reason == ZF_BR_INJ_BAD_GROUP);
    g_br_db.groups[2].all_parts_expired = 0u;

    /* no active face/head part -> r4 */
    g_br_db.banks[Z8_CAT_FACE_IND].parts[2].expired_flag = 1u;
    g_br_db.banks[Z8_CAT_HEAD_IND].parts[2].expired_flag = 1u;
    CHECK(zf_bridge_inj_prepare(&ctx, (uint32_t)Z8_FP_MODE_REID, &g_br_db, 1, &v, &st) == 0);
    zf_bridge_inj_status(&ctx, &dg);
    CHECK(dg.last_reason == ZF_BR_INJ_NO_PART);
    g_br_db.banks[Z8_CAT_FACE_IND].parts[2].expired_flag = 0u;
    g_br_db.banks[Z8_CAT_HEAD_IND].parts[2].expired_flag = 0u;

    /* FaceInd-only (no active HeadInd) -> r5 */
    g_br_db.banks[Z8_CAT_HEAD_IND].parts[2].expired_flag = 1u;
    CHECK(zf_bridge_inj_prepare(&ctx, (uint32_t)Z8_FP_MODE_REID, &g_br_db, 1, &v, &st) == 0);
    zf_bridge_inj_status(&ctx, &dg);
    CHECK(dg.last_reason == ZF_BR_INJ_NO_HEAD && dg.rej_head == 1u);
    g_br_db.banks[Z8_CAT_HEAD_IND].parts[2].expired_flag = 0u;

    /* finish does not clobber a concurrent source writer (mismatch -> leave) */
    CHECK(zf_bridge_inj_prepare(&ctx, (uint32_t)Z8_FP_MODE_REID, &g_br_db, 1, &v, &st) == 1);
    src_cmd = 3u; src_gid = 9; ss_cmd = 99u; ss_slot = 99; ss_gid = 99; ss_reason = 0u;
    zf_bridge_inj_finish(&v, &st);
    CHECK(src_cmd == 3u && src_gid == 9);
    CHECK(ss_cmd == 0u && ss_slot == 7 && ss_gid == 0 && ss_reason == 0u);
    for (wi = 0u; wi < 64u; ++wi) { CHECK(prev_snap[wi] == main_track[wi]); }
    src_cmd = 0u; src_gid = 0;
    zf_bridge_reid_publish_db(&ctx, 2, 100u, (uintptr_t)&g_br_db);

    /* single human and already selected -> r7; single but not selected -> inject */
    br_db_reset();
    br_db_add_face(2, 300, 50, 20, 20);
    br_db_add_head(2, 300, 50, 24, 24);
    g_br_db.frame_id = 100u;
    zf_bridge_reid_publish_db(&ctx, 2, 100u, (uintptr_t)&g_br_db);
    CHECK(zf_bridge_inj_prepare(&ctx, (uint32_t)Z8_FP_MODE_REID, &g_br_db, 2, &v, &st) == 0);
    zf_bridge_inj_status(&ctx, &dg);
    CHECK(dg.last_reason == ZF_BR_INJ_SINGLE && src_cmd == 0u && src_gid == 0);
    CHECK(zf_bridge_inj_prepare(&ctx, (uint32_t)Z8_FP_MODE_REID, &g_br_db, 1, &v, &st) == 1);
    CHECK(src_cmd == 6u && src_gid == 2);
    ss_cmd = 6u; ss_slot = 0; ss_gid = 2; ss_reason = 2u;
    zf_bridge_inj_finish(&v, &st);
    CHECK(src_cmd == 0u && src_gid == 0 && ss_reason == 0u);
    zf_bridge_inj_status(&ctx, &dg);
    CHECK(dg.attempts == 3u && dg.last_reason == ZF_BR_INJ_OK && dg.last_cmd == 0u);

    /* reset clears diagnostics; zf_bridge_set_mode change clears global diag */
    zf_bridge_reset(&ctx);
    zf_bridge_inj_status(&ctx, &dg);
    CHECK(dg.attempts == 0u && dg.last_cmd == ZF_BR_INJ_UNSET &&
          dg.last_reason == ZF_BR_INJ_UNSET && dg.rej_head == 0u &&
          dg.rej_src_cmd == 0u && dg.cmd_mask == 0u);
    {
        zf_bridge_ctx_t *g = zf_bridge_global();
        zf_bridge_reset(g);
        atomic_store_explicit(&g->inj_attempts, 7u, memory_order_relaxed);
        atomic_store_explicit(&g->inj_last_cmd, 0u, memory_order_relaxed);
        atomic_store_explicit(&g->inj_last_reason, 0u, memory_order_relaxed);
        zf_bridge_set_mode((uint32_t)Z8_FP_MODE_REID);
        zf_bridge_inj_status(g, &dg);
        CHECK(dg.attempts == 0u && dg.last_cmd == ZF_BR_INJ_UNSET &&
              dg.last_reason == ZF_BR_INJ_UNSET);
        zf_bridge_reset(g);
    }
    return 0;
}

int main(void)
{
    struct {
        const char *name;
        int (*fn)(void);
    } tests[] = {
        {"crc32", test_crc32},
        {"cfg_codec", test_cfg_codec},
        {"cfg_slot_paths", test_cfg_slot_and_paths},
        {"gallery_v2", test_gallery_v2},
        {"vault", test_vault},
        {"model_probe", test_model_probe},
        {"p0_fsm", test_p0_fsm},
        {"bridge_mode_predicate", test_bridge_mode_predicate},
        {"bridge_caller_gate", test_bridge_caller_gate},
        {"bridge_policy", test_bridge_policy},
        {"bridge_dispatch", test_bridge_dispatch},
        {"bridge_gid_policy", test_bridge_gid_policy},
        {"bridge_reid_dispatch", test_bridge_reid_dispatch},
        {"bridge_select_diag", test_bridge_select_diag},
        {"bridge_inject", test_bridge_inject},
        {"reid_diag_stats", test_reid_diag_stats},
        {"bridge_db_ptr_windows", test_bridge_db_ptr_windows},
        {"bridge_record_table", test_bridge_record_table},
        {"box_scene", test_box_scene},
        {"card_io_chunks", test_card_io_chunks},
        {"frame_snapshot", test_frame_snapshot},
        {"reid_tick", test_reid_tick},
        {"face_gallery_a1a", test_face_gallery_a1a},
        {"face_engine_a1a", test_face_engine_a1a},
        {"face_img_format", test_face_img_format},
        {"face_img_pack", test_face_img_pack},
    };
    size_t i;
    int failed = 0;

    for (i = 0; i < sizeof(tests) / sizeof(tests[0]); ++i) {
        int rc = tests[i].fn();
        printf("%s %s\n", rc == 0 ? "PASS" : "FAIL", tests[i].name);
        if (rc != 0) {
            failed = 1;
        }
    }
    printf("checks=%d tests=%u failed=%d\n", g_checks,
           (unsigned)(sizeof(tests) / sizeof(tests[0])), failed);
    return failed;
}
