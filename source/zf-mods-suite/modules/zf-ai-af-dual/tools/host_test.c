/* SPDX-License-Identifier: GPL-3.0-only
 * Host unit tests for the zf-ai-af port.
 * Covers: AFOPT0/1.CFG codec, dual-slot selection, preset/style/depth helpers,
 * menu action state machine (mirrors ext_menu_ui.c), plus a few smoke tests of
 * the vendored portable ai-af units compiled into the module.
 */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "aiaf_port_config.h"
#include "aiaf_core.h"
#include "z8_af_b1_abi.h"
#include "z8_subject_policy_abi.h"
#include "z8_subject_policy_v2_abi.h"
#include "zf_bridge.h"

extern uint32_t z8_ai_crc32_buf(const uint8_t *buf, uint32_t len);

static int g_asserts;
static int g_failures;

#define CHECK(cond) do { \
    ++g_asserts; \
    if (!(cond)) { \
        ++g_failures; \
        printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
    } \
} while (0)

static void test_crc32(void)
{
    static const uint8_t tv[9] = {'1','2','3','4','5','6','7','8','9'};
    uint8_t buf[257];
    uint32_t i;
    CHECK(aiaf_crc32(tv, 9u) == UINT32_C(0xCBF43926));
    CHECK(aiaf_crc32(NULL, 0u) == 0u);
    for (i = 0u; i < (uint32_t)sizeof(buf); ++i) {
        buf[i] = (uint8_t)(i * 37u + 11u);
    }
    CHECK(aiaf_crc32(buf, (uint32_t)sizeof(buf)) == z8_ai_crc32_buf(buf, (uint32_t)sizeof(buf)));
    CHECK(aiaf_crc32(buf, 1u) != aiaf_crc32(buf, 2u));
}

static void test_cfg_default(void)
{
    ExtAfOptCfg c;
    memset(&c, 0xA5, sizeof(c));
    aiaf_cfg_default(&c);
    CHECK(sizeof(ExtAfOptCfg) == 64u);
    CHECK(offsetof(ExtAfOptCfg, magic) == 0x00u);
    CHECK(offsetof(ExtAfOptCfg, version) == 0x04u);
    CHECK(offsetof(ExtAfOptCfg, bytes) == 0x06u);
    CHECK(offsetof(ExtAfOptCfg, seq) == 0x08u);
    CHECK(offsetof(ExtAfOptCfg, crc32) == 0x0Cu);
    CHECK(offsetof(ExtAfOptCfg, master_on) == 0x10u);
    CHECK(offsetof(ExtAfOptCfg, preset) == 0x11u);
    CHECK(offsetof(ExtAfOptCfg, wave2_on) == 0x12u);
    CHECK(offsetof(ExtAfOptCfg, b1_enabled) == 0x13u);
    CHECK(offsetof(ExtAfOptCfg, pol_feat_mask) == 0x14u);
    CHECK(offsetof(ExtAfOptCfg, b1_feat_mask) == 0x18u);
    CHECK(offsetof(ExtAfOptCfg, follow_subject) == 0x1Cu);
    CHECK(offsetof(ExtAfOptCfg, c2_hd_mode) == 0x1Du);
    CHECK(offsetof(ExtAfOptCfg, bird_af) == 0x1Eu);
    CHECK(offsetof(ExtAfOptCfg, reserved) == 0x1Fu);
    CHECK(c.magic == EXT_AFOPT_CFG_MAGIC);
    CHECK(c.version == EXT_AFOPT_CFG_VERSION);
    CHECK(c.bytes == EXT_AFOPT_CFG_BYTES);
    CHECK(c.seq == 0u);
    CHECK(c.master_on == 0u);
    CHECK(c.preset == Z8_AF_PRESET_BIRD);
    CHECK(c.wave2_on == 0u);
    CHECK(c.b1_enabled == 1u);
    CHECK(c.c2_hd_mode == Z8_AF_C2_OFF);
    CHECK(c.pol_feat_mask == Z8_POL_V2_FEAT_ALL);
    CHECK(c.b1_feat_mask == (Z8_B1_FEAT_ALL & ~Z8_B1_FEAT_WAVE2_MBOX));
    CHECK(c.follow_subject == 0u);
    CHECK(c.bird_af == 0u);
    CHECK(aiaf_cfg_valid(&c) == 1);
}

static void test_cfg_finalize_and_valid(void)
{
    ExtAfOptCfg c, t;
    uint8_t raw[64];
    uint32_t i;

    aiaf_cfg_default(&c);
    c.preset = 9u;
    c.c2_hd_mode = (uint8_t)Z8_AF_C2_RETIRED;
    c.bird_af = 1u;
    c.pol_feat_mask = 0xFFFFFFFFu;
    c.b1_feat_mask = 0xFFFFFFFFu;
    c.master_on = 7u;
    c.wave2_on = 9u;
    c.follow_subject = 5u;
    memset(c.reserved, 0x77, sizeof(c.reserved));
    aiaf_cfg_finalize(&c, 42u);
    CHECK(c.magic == EXT_AFOPT_CFG_MAGIC);
    CHECK(c.version == EXT_AFOPT_CFG_VERSION);
    CHECK(c.bytes == EXT_AFOPT_CFG_BYTES);
    CHECK(c.seq == 42u);
    CHECK(c.master_on == 1u);
    CHECK(c.preset == Z8_AF_PRESET_BIRD);
    CHECK(c.wave2_on == 0u);
    CHECK(c.b1_enabled == 1u);
    CHECK(c.follow_subject == 1u);
    CHECK(c.c2_hd_mode == Z8_AF_C2_OFF);
    CHECK(c.bird_af == 0u);
    CHECK(c.pol_feat_mask == Z8_POL_V2_FEAT_ALL);
    CHECK(c.b1_feat_mask == (Z8_AF_UI_MASK & ~Z8_B1_FEAT_WAVE2_MBOX));
    for (i = 0u; i < (uint32_t)sizeof(c.reserved); ++i) {
        CHECK(c.reserved[i] == 0u);
    }
    CHECK(aiaf_cfg_valid(&c) == 1);
    memcpy(raw, &c, sizeof(raw));
    CHECK(raw[0] == 'Z' && raw[1] == 'A' && raw[2] == 'F' && raw[3] == '1');
    CHECK(raw[8] == 42u && raw[9] == 0u && raw[10] == 0u && raw[11] == 0u);
    CHECK(raw[12] != 0u); /* CRC field filled */

    t = c; t.magic ^= 1u;          CHECK(aiaf_cfg_valid(&t) == 0);
    t = c; t.version = 2u;         CHECK(aiaf_cfg_valid(&t) == 0);
    t = c; t.bytes = 63u;          CHECK(aiaf_cfg_valid(&t) == 0);
    t = c; t.master_on = 2u;       CHECK(aiaf_cfg_valid(&t) == 0);
    t = c; t.preset = 5u;          CHECK(aiaf_cfg_valid(&t) == 0);
    t = c; t.wave2_on = 2u;        CHECK(aiaf_cfg_valid(&t) == 0);
    t = c; t.follow_subject = 2u;  CHECK(aiaf_cfg_valid(&t) == 0);
    t = c; t.b1_enabled = 2u;      CHECK(aiaf_cfg_valid(&t) == 0);
    t = c; t.c2_hd_mode = Z8_AF_C2_COUNT; CHECK(aiaf_cfg_valid(&t) == 0);
    t = c; t.bird_af = 3u;         CHECK(aiaf_cfg_valid(&t) == 0);
    t = c; t.reserved[0] = 1u;     CHECK(aiaf_cfg_valid(&t) == 0);
    t = c; t.crc32 ^= 1u;          CHECK(aiaf_cfg_valid(&t) == 0);
    CHECK(aiaf_cfg_valid(NULL) == 0);

    aiaf_cfg_default(&c);
    c.c2_hd_mode = (uint8_t)Z8_AF_C2_RETIRED;
    aiaf_cfg_finalize(&c, 1u);
    CHECK(c.c2_hd_mode == Z8_AF_C2_OFF);
    CHECK(aiaf_cfg_valid(&c) == 1);
}

static void test_cfg_parse_pick_slot(void)
{
    ExtAfOptCfg a, b, pick;
    uint8_t raw[64];
    uint32_t slot = 9u;

    aiaf_cfg_default(&a);
    aiaf_cfg_finalize(&a, 3u);
    aiaf_cfg_default(&b);
    b.master_on = 1u;
    aiaf_cfg_finalize(&b, 4u);

    memcpy(raw, &a, sizeof(raw));
    CHECK(aiaf_cfg_parse(&pick, raw) == 1);
    CHECK(memcmp(&pick, &a, sizeof(a)) == 0);
    raw[20] ^= 0x40u;
    CHECK(aiaf_cfg_parse(&pick, raw) == 0);
    CHECK(aiaf_cfg_parse(NULL, raw) == 0);
    CHECK(aiaf_cfg_parse(&pick, NULL) == 0);

    CHECK(aiaf_cfg_pick(&a, &b, &pick, &slot) == 1);
    CHECK(slot == 1u && pick.seq == 4u && pick.master_on == 1u);
    b.seq = 3u;
    aiaf_cfg_finalize(&b, 3u);
    CHECK(aiaf_cfg_pick(&a, &b, &pick, &slot) == 1);
    CHECK(slot == 0u && pick.master_on == 0u);
    CHECK(aiaf_cfg_pick(NULL, &b, &pick, &slot) == 1);
    CHECK(slot == 1u && pick.master_on == 1u);
    CHECK(aiaf_cfg_pick(&a, NULL, &pick, &slot) == 1);
    CHECK(slot == 0u && pick.master_on == 0u);
    CHECK(aiaf_cfg_pick(NULL, NULL, &pick, &slot) == 0);
    CHECK(aiaf_cfg_pick(&a, &b, NULL, &slot) == 0);
    CHECK(aiaf_cfg_pick(&a, &b, &pick, NULL) == 0);
    CHECK(aiaf_cfg_write_slot(0u, 0u) == 0u);
    CHECK(aiaf_cfg_write_slot(0u, 1u) == 0u);
    CHECK(aiaf_cfg_write_slot(1u, 0u) == 1u);
    CHECK(aiaf_cfg_write_slot(1u, 1u) == 0u);
}

static void test_l4_cfg_codec(void)
{
    uint8_t raw[AIAF_L4_CFG_BYTES];
    uint8_t t[AIAF_L4_CFG_BYTES];
    int on = 7;

    CHECK(AIAF_L4_CFG_BYTES == 16u);
    CHECK(AIAF_L4_CFG_VERSION == 1u);
    CHECK(AIAF_L4_CFG_MAGIC == UINT32_C(0x314C465A));
    CHECK(aiaf_l4_cfg_encode(NULL, 1) == 0);
    memset(raw, 0xAA, sizeof(raw));
    CHECK(aiaf_l4_cfg_encode(raw, 0) == 1);
    CHECK(raw[0] == 'Z' && raw[1] == 'F' && raw[2] == 'L' && raw[3] == '1');
    CHECK(raw[4] == 1u && raw[5] == 0u && raw[6] == 16u && raw[7] == 0u);
    CHECK(raw[8] == 0u && raw[9] == 0u && raw[10] == 0u && raw[11] == 0u);
    CHECK(aiaf_l4_cfg_parse(raw, &on) == 1 && on == 0);
    CHECK(aiaf_l4_cfg_parse(raw, NULL) == 0);
    CHECK(aiaf_l4_cfg_parse(NULL, &on) == 0);
    CHECK(aiaf_l4_cfg_encode(raw, 9) == 1);
    CHECK(raw[8] == 1u);
    on = 0;
    CHECK(aiaf_l4_cfg_parse(raw, &on) == 1 && on == 1);

    /* Any corrupt field fails closed; the output is untouched on rejection. */
    memcpy(t, raw, sizeof(t)); t[0] ^= 1u; CHECK(aiaf_l4_cfg_parse(t, &on) == 0);
    memcpy(t, raw, sizeof(t)); t[1] ^= 1u; CHECK(aiaf_l4_cfg_parse(t, &on) == 0);
    memcpy(t, raw, sizeof(t)); t[4] = 2u; CHECK(aiaf_l4_cfg_parse(t, &on) == 0);
    memcpy(t, raw, sizeof(t)); t[6] = 15u; CHECK(aiaf_l4_cfg_parse(t, &on) == 0);
    memcpy(t, raw, sizeof(t)); t[8] = 2u; CHECK(aiaf_l4_cfg_parse(t, &on) == 0);
    memcpy(t, raw, sizeof(t)); t[9] = 1u; CHECK(aiaf_l4_cfg_parse(t, &on) == 0);
    memcpy(t, raw, sizeof(t)); t[12] ^= 1u; CHECK(aiaf_l4_cfg_parse(t, &on) == 0);
    CHECK(on == 1);
    CHECK(raw[12] != 0u || raw[13] != 0u || raw[14] != 0u || raw[15] != 0u);
}

static void test_preset_params(void)
{
    uint32_t prof = 99u, pfm = 0u, bfm = 0u;
    const uint32_t b1_all = Z8_B1_FEAT_ALL & ~Z8_B1_FEAT_WAVE2_MBOX;
    uint8_t w2 = 9u;

    aiaf_preset_params(Z8_AF_PRESET_BIRD, &prof, &pfm, &bfm, &w2);
    CHECK(prof == Z8_POL_PROFILE_BIRD_ANIMAL);
    CHECK(pfm == Z8_POL_V2_FEAT_ALL);
    CHECK(bfm == b1_all);
    CHECK(w2 == 0u);

    aiaf_preset_params(Z8_AF_PRESET_PORTRAIT, &prof, &pfm, &bfm, &w2);
    CHECK(prof == Z8_POL_PROFILE_PEOPLE);
    CHECK(pfm == Z8_POL_V2_FEAT_ALL);
    CHECK(bfm == (Z8_B1_FEAT_BIAS_CANCEL | Z8_B1_FEAT_COAST_REFRESH));
    CHECK(w2 == 0u);

    aiaf_preset_params(Z8_AF_PRESET_SPORTS, &prof, &pfm, &bfm, &w2);
    CHECK(prof == Z8_POL_PROFILE_FOREGROUND);
    CHECK(pfm == Z8_POL_V2_FEAT_ALL);
    CHECK(bfm == (Z8_B1_FEAT_PART_TIGHTEN | Z8_B1_FEAT_DEPTH_SHRINK |
                  Z8_B1_FEAT_BIAS_CANCEL | Z8_B1_FEAT_COAST_REFRESH));
    CHECK(w2 == 0u);

    aiaf_preset_params(Z8_AF_PRESET_VEHICLE, &prof, &pfm, &bfm, &w2);
    CHECK(prof == Z8_POL_PROFILE_VEHICLE);
    CHECK(pfm == Z8_POL_V2_FEAT_ALL);
    CHECK(bfm == (Z8_B1_FEAT_PART_TIGHTEN | Z8_B1_FEAT_DEPTH_SHRINK |
                  Z8_B1_FEAT_BIAS_CANCEL | Z8_B1_FEAT_COAST_REFRESH));
    CHECK(w2 == 0u);

    aiaf_preset_params(Z8_AF_PRESET_CUSTOM, &prof, &pfm, &bfm, &w2);
    CHECK(prof == Z8_POL_PROFILE_BIRD_ANIMAL);
    CHECK(pfm == Z8_POL_V2_FEAT_ALL);
    CHECK(bfm == b1_all);
    CHECK(w2 == 0u);

    aiaf_preset_params(Z8_AF_PRESET_PORTRAIT, NULL, NULL, NULL, NULL);
}

static void test_effective_b1(void)
{
    const uint32_t all = Z8_B1_FEAT_ALL & ~Z8_B1_FEAT_WAVE2_MBOX;
    const uint32_t style = (1u << 30);
    uint32_t m;

    CHECK(aiaf_effective_b1(Z8_AF_PRESET_PORTRAIT, all | style) ==
          (all | style | Z8_AF_DEPTH_PAIR));
    CHECK(aiaf_effective_b1(Z8_AF_PRESET_PORTRAIT, all) == all);
    CHECK(aiaf_effective_b1(Z8_AF_PRESET_SPORTS, all | style) == (all | style));
    m = (Z8_B1_FEAT_BIAS_CANCEL | Z8_B1_FEAT_COAST_REFRESH) | style;
    CHECK(aiaf_effective_b1(Z8_AF_PRESET_PORTRAIT, m) == (m | Z8_AF_DEPTH_PAIR));
    m = style; /* no B1 feature bit set */
    CHECK(aiaf_effective_b1(Z8_AF_PRESET_PORTRAIT, m) == m);
    m = all | style | Z8_AF_DEPTH_VETO;
    CHECK(aiaf_effective_b1(Z8_AF_PRESET_PORTRAIT, m) == (m & Z8_AF_B1_CONFIG_MASK));
    m = (all & ~Z8_B1_FEAT_DEPTH_SHRINK) | style; /* partial depth pair */
    CHECK(aiaf_effective_b1(Z8_AF_PRESET_PORTRAIT, m) == m);
    m = all | Z8_AF_DEPTH_VETO | (1u << 31);
    CHECK(aiaf_effective_b1(Z8_AF_PRESET_PORTRAIT, m) == (m & Z8_AF_B1_CONFIG_MASK));
    /* Abandoned Wave2 bit is always stripped, even from legacy masks. */
    CHECK(aiaf_effective_b1(Z8_AF_PRESET_PORTRAIT, all | Z8_B1_FEAT_WAVE2_MBOX) == all);
    CHECK(aiaf_effective_b1(Z8_AF_PRESET_PORTRAIT, Z8_B1_FEAT_WAVE2_MBOX | style) == style);
}

static void test_menu_actions(void)
{
    ExtAfOptCfg c;
    const uint32_t b1_all = Z8_B1_FEAT_ALL & ~Z8_B1_FEAT_WAVE2_MBOX;
    uint32_t style;

    aiaf_cfg_default(&c);
    CHECK(aiaf_feature_on(&c, AIAF_ACT_MASTER) == 0);
    CHECK(aiaf_feature_on(&c, AIAF_ACT_STICKY) == 1);
    CHECK(aiaf_feature_on(&c, AIAF_ACT_COAST) == 1);
    CHECK(aiaf_feature_on(&c, AIAF_ACT_PART) == 1);
    CHECK(aiaf_feature_on(&c, AIAF_ACT_DEPTH) == 1);

    aiaf_apply_action(&c, AIAF_ACT_MASTER);
    CHECK(c.master_on == 1u && c.b1_enabled == 1u);
    aiaf_apply_action(&c, AIAF_ACT_MASTER);
    CHECK(c.master_on == 0u && c.b1_enabled == 0u);

    /* Scene preset cycle: Bird -> Portrait -> Sports -> Vehicle -> Custom -> Bird */
    aiaf_cfg_default(&c);
    aiaf_apply_action(&c, AIAF_ACT_PRESET);
    CHECK(c.preset == Z8_AF_PRESET_PORTRAIT);
    CHECK(c.pol_feat_mask == Z8_POL_V2_FEAT_ALL);
    CHECK(c.b1_feat_mask == (Z8_B1_FEAT_BIAS_CANCEL | Z8_B1_FEAT_COAST_REFRESH));
    CHECK(c.wave2_on == 0u);
    CHECK(aiaf_style_get(&c) == 0u);
    CHECK(aiaf_feature_on(&c, AIAF_ACT_DEPTH) == 0);
    aiaf_apply_action(&c, 99u); /* unknown action: no-op */
    CHECK(c.preset == Z8_AF_PRESET_PORTRAIT);

    /* AF Style: 0 -> 1 -> 2 -> 3 -> 0 on bits 30..31, preserved across presets */
    aiaf_apply_action(&c, AIAF_ACT_STYLE);
    CHECK(aiaf_style_get(&c) == 1u);
    CHECK((c.b1_feat_mask >> Z8_AF_STRATEGY_SHIFT) == 1u);
    CHECK(aiaf_feature_on(&c, AIAF_ACT_DEPTH) == 1);
    aiaf_apply_action(&c, AIAF_ACT_DEPTH); /* manual Off sets veto */
    CHECK((c.b1_feat_mask & Z8_AF_DEPTH_VETO) != 0u);
    CHECK((c.b1_feat_mask & Z8_AF_DEPTH_PAIR) == 0u);
    CHECK(aiaf_feature_on(&c, AIAF_ACT_DEPTH) == 0);
    aiaf_apply_action(&c, AIAF_ACT_DEPTH); /* manual On clears veto, sets pair */
    CHECK((c.b1_feat_mask & Z8_AF_DEPTH_VETO) == 0u);
    CHECK((c.b1_feat_mask & Z8_AF_DEPTH_PAIR) == Z8_AF_DEPTH_PAIR);
    CHECK(aiaf_feature_on(&c, AIAF_ACT_DEPTH) == 1);

    style = aiaf_style_get(&c);
    aiaf_apply_action(&c, AIAF_ACT_PRESET); /* -> Sports */
    CHECK(c.preset == Z8_AF_PRESET_SPORTS);
    CHECK(c.wave2_on == 0u);
    CHECK((c.b1_feat_mask & Z8_AF_STRATEGY_MASK) == (style << Z8_AF_STRATEGY_SHIFT));
    CHECK((c.b1_feat_mask & Z8_B1_FEAT_ALL) ==
          (Z8_B1_FEAT_PART_TIGHTEN | Z8_B1_FEAT_DEPTH_SHRINK |
           Z8_B1_FEAT_BIAS_CANCEL | Z8_B1_FEAT_COAST_REFRESH));
    CHECK(aiaf_feature_on(&c, AIAF_ACT_DEPTH) == 1);

    aiaf_apply_action(&c, AIAF_ACT_PRESET); /* -> Vehicle */
    CHECK(c.preset == Z8_AF_PRESET_VEHICLE);
    CHECK((c.b1_feat_mask & Z8_B1_FEAT_ALL) ==
          (Z8_B1_FEAT_PART_TIGHTEN | Z8_B1_FEAT_DEPTH_SHRINK |
           Z8_B1_FEAT_BIAS_CANCEL | Z8_B1_FEAT_COAST_REFRESH));
    CHECK((c.b1_feat_mask & Z8_AF_STRATEGY_MASK) == (style << Z8_AF_STRATEGY_SHIFT));

    /* Vehicle -> Custom keeps masks */
    {
        uint32_t before_pol = c.pol_feat_mask, before_b1 = c.b1_feat_mask;
        aiaf_apply_action(&c, AIAF_ACT_PRESET);
        CHECK(c.preset == Z8_AF_PRESET_CUSTOM);
        CHECK(c.pol_feat_mask == before_pol && c.b1_feat_mask == before_b1 &&
              c.wave2_on == 0u);
    }
    /* Custom -> Bird reloads preset params, preserves style bits */
    aiaf_apply_action(&c, AIAF_ACT_PRESET);
    CHECK(c.preset == Z8_AF_PRESET_BIRD);
    CHECK(c.pol_feat_mask == Z8_POL_V2_FEAT_ALL);
    CHECK(c.wave2_on == 0u);
    CHECK((c.b1_feat_mask & Z8_AF_STRATEGY_MASK) == (style << Z8_AF_STRATEGY_SHIFT));
    CHECK((c.b1_feat_mask & Z8_B1_FEAT_ALL) == b1_all);

    /* Style full cycle 1 -> 2 -> 3 -> 0 */
    aiaf_apply_action(&c, AIAF_ACT_STYLE);
    CHECK(aiaf_style_get(&c) == 2u);
    aiaf_apply_action(&c, AIAF_ACT_STYLE);
    CHECK(aiaf_style_get(&c) == 3u);
    aiaf_apply_action(&c, AIAF_ACT_STYLE);
    CHECK(aiaf_style_get(&c) == 0u);

    /* Anti-decoy lock (pol bit only) */
    aiaf_cfg_default(&c);
    aiaf_apply_action(&c, AIAF_ACT_STICKY);
    CHECK((c.pol_feat_mask & Z8_POL_FEAT_STICKY) == 0u);
    aiaf_apply_action(&c, AIAF_ACT_STICKY);
    CHECK((c.pol_feat_mask & Z8_POL_FEAT_STICKY) != 0u);

    /* Occlusion coast: pol + b1 pair */
    aiaf_cfg_default(&c);
    aiaf_apply_action(&c, AIAF_ACT_COAST);
    CHECK((c.pol_feat_mask & Z8_POL_FEAT_COAST_REACQ) == 0u);
    CHECK((c.b1_feat_mask & Z8_B1_FEAT_COAST_REFRESH) == 0u);
    aiaf_apply_action(&c, AIAF_ACT_COAST);
    CHECK((c.pol_feat_mask & Z8_POL_FEAT_COAST_REACQ) != 0u);
    CHECK((c.b1_feat_mask & Z8_B1_FEAT_COAST_REFRESH) != 0u);

    /* Part stability: pol + b1 pair */
    aiaf_cfg_default(&c);
    aiaf_apply_action(&c, AIAF_ACT_PART);
    CHECK((c.pol_feat_mask & Z8_POL_FEAT_PART_STAB) == 0u);
    CHECK((c.b1_feat_mask & Z8_B1_FEAT_BIAS_CANCEL) == 0u);
    aiaf_apply_action(&c, AIAF_ACT_PART);
    CHECK((c.pol_feat_mask & Z8_POL_FEAT_PART_STAB) != 0u);
    CHECK((c.b1_feat_mask & Z8_B1_FEAT_BIAS_CANCEL) != 0u);

    /* b1_enabled rule: master_on && any real B1 feature bit (Wave2 excluded) */
    aiaf_cfg_default(&c);
    c.master_on = 1u;
    c.b1_feat_mask = (2u << Z8_AF_STRATEGY_SHIFT) | Z8_AF_DEPTH_VETO;
    aiaf_apply_action(&c, AIAF_ACT_MASTER); /* master off */
    CHECK(c.master_on == 0u && c.b1_enabled == 0u);
    aiaf_apply_action(&c, AIAF_ACT_MASTER); /* master on, no low B1 bits */
    CHECK(c.master_on == 1u && c.b1_enabled == 0u);
    c.b1_feat_mask = (2u << Z8_AF_STRATEGY_SHIFT) | Z8_AF_DEPTH_VETO |
                     Z8_B1_FEAT_WAVE2_MBOX;
    aiaf_apply_action(&c, AIAF_ACT_MASTER); /* off */
    CHECK(c.b1_enabled == 0u);
    aiaf_apply_action(&c, AIAF_ACT_MASTER); /* on: Wave2-only must not enable B1 */
    CHECK(c.master_on == 1u && c.b1_enabled == 0u);
    c.b1_feat_mask = (2u << Z8_AF_STRATEGY_SHIFT) | Z8_AF_DEPTH_VETO |
                     Z8_B1_FEAT_COAST_REFRESH;
    aiaf_apply_action(&c, AIAF_ACT_MASTER); /* off */
    aiaf_apply_action(&c, AIAF_ACT_MASTER); /* on: real B1 bit -> enabled */
    CHECK(c.master_on == 1u && c.b1_enabled == 1u);
    CHECK((c.b1_feat_mask & Z8_B1_FEAT_WAVE2_MBOX) == 0u);
}

static void test_crc_roundtrip_after_actions(void)
{
    ExtAfOptCfg c, parsed;
    uint8_t raw[64];
    uint32_t actions[] = {
        AIAF_ACT_MASTER, AIAF_ACT_PRESET, AIAF_ACT_STYLE, AIAF_ACT_STYLE,
        AIAF_ACT_COAST, AIAF_ACT_PART, AIAF_ACT_DEPTH
    };
    size_t i;

    aiaf_cfg_default(&c);
    for (i = 0u; i < sizeof(actions) / sizeof(actions[0]); ++i) {
        aiaf_apply_action(&c, actions[i]);
    }
    aiaf_cfg_finalize(&c, 7u);
    CHECK(aiaf_cfg_valid(&c) == 1);
    memcpy(raw, &c, sizeof(raw));
    CHECK(raw[0] == 0x5A && raw[1] == 0x41 && raw[2] == 0x46 && raw[3] == 0x31);
    CHECK(raw[8] == 7u && raw[9] == 0u && raw[10] == 0u && raw[11] == 0u);
    CHECK(aiaf_cfg_parse(&parsed, raw) == 1);
    CHECK(memcmp(&parsed, &c, sizeof(c)) == 0);
}

static void test_ported_b1_defaults(void)
{
    Z8AfB1State st;
    memset(&st, 0xAA, sizeof(st));
    z8_af_b1_init_defaults(&st);
    CHECK(sizeof(Z8AfB1State) == 256u);
    CHECK(st.magic == Z8_AF_B1_MAGIC);
    CHECK(st.version == Z8_AF_B1_VERSION);
    CHECK(st.enabled == 0u);
    CHECK(st.feature_mask == Z8_B1_FEAT_ALL);
    CHECK(st.flags == Z8_B1_FLAG_DEFAULT_MASK);
    CHECK(st.body_shrink_pct == 68u);
    CHECK(st.head_shrink_pct == 100u);
    CHECK(st.depth_gap_bins == 3u);
    CHECK(st.min_roi_px == 12u);
    CHECK(st.coast_cap_us == 600000u);
    CHECK(st.bias_gid == -1);
    CHECK(st.pol_coast_gid == -1);
    CHECK(st.filt_x_q8 == (int32_t)(0xFFu << 24));
    CHECK(st.filt_y_q8 == (int32_t)((0xFFu << 24) | (0xFFu << 16) | 0xFFu));
    CHECK(st.coast_cache.group_id == -1);
    CHECK(st.last_near_bin == -1);
    CHECK(st.last_far_bin == -1);
    CHECK(st.reserved[2] == 0xFF000000u);
}

static void test_ported_policy_defaults(void)
{
    z8_subject_policy_state_t st;
    memset(&st, 0xAA, sizeof(st));
    z8_subject_policy_init_defaults(&st);
    CHECK(st.magic == Z8_SUBJ_POLICY_MAGIC);
    CHECK(st.version == Z8_SUBJ_POLICY_VERSION);
    CHECK(st.enabled == 0u);
    CHECK(st.profile == Z8_POL_PROFILE_STOCK);
    CHECK(st.feature_mask == Z8_POL_V2_FEAT_ALL);
    CHECK(st.flags == Z8_POL_FLAG_DEFAULT_MASK);
    CHECK(st.hyst_margin_pct == Z8_POL_DEF_HYST_MARGIN_PCT);
    CHECK(st.normal_confirm_frames == Z8_POL_DEF_NORMAL_CONFIRM);
    CHECK(st.decoy_confirm_frames == 12u);
    CHECK(st.pan_confirm_frames == Z8_POL_DEF_PAN_CONFIRM);
    CHECK(st.coast_max_frames == 24u);
    CHECK(st.part_downgrade_frames == 4u);
    CHECK(st.pan_shift_thresh_q12 == Z8_POL_DEF_PAN_SHIFT_Q12);
    CHECK(st.reacq_gate_base_q12 == Z8_POL_DEF_REACQ_BASE_Q12);
    CHECK(st.reacq_gate_step_q12 == Z8_POL_DEF_REACQ_STEP_Q12);
    CHECK(st.last_chosen_gid == -1);
    CHECK(st.last_orig_primary_gid == -1);
    CHECK(z8_subject_policy_cat_to_family(0) == Z8_POL_FAM_PEOPLE);
    CHECK(z8_subject_policy_cat_to_family(2) == Z8_POL_FAM_PEOPLE);
    CHECK(z8_subject_policy_cat_to_family(3) == Z8_POL_FAM_OTHER);
    CHECK(z8_subject_policy_cat_to_family(6) == Z8_POL_FAM_ANIMAL);
    CHECK(z8_subject_policy_cat_to_family(8) == Z8_POL_FAM_VEHICLE);
    CHECK(z8_subject_policy_cat_to_family(13) == Z8_POL_FAM_VEHICLE);
    CHECK(z8_subject_policy_cat_to_family(-1) == Z8_POL_FAM_OTHER);
    CHECK(z8_subject_policy_cat_to_family(14) == Z8_POL_FAM_OTHER);
}

static void h_wr_u16(uint8_t *p, uint16_t v) { memcpy(p, &v, 2u); }
static void h_wr_u32(uint8_t *p, uint32_t v) { memcpy(p, &v, 4u); }
static int16_t h_rd_i16(const uint8_t *p) { int16_t v; memcpy(&v, p, 2u); return v; }

static void test_bridge_stock_page(void)
{
    static uint8_t page[4096];
    static uint8_t shadow[4096];
    uint32_t words[5] = {ZF_BRIDGE_PROLOGUE_W0, ZF_BRIDGE_PROLOGUE_W1,
                         ZF_BRIDGE_PROLOGUE_W2, ZF_BRIDGE_PROLOGUE_W3,
                         UINT32_C(0xA90457F6)};
    uintptr_t gate = (uintptr_t)UINT64_C(0x0A1234ABCD);
    uint32_t i;

    memset(page, 0x5A, sizeof(page));
    for (i = 0u; i < 5u; ++i) {
        memcpy(page + ZF_BRIDGE_COMMIT_OFF + 4u * i, &words[i], 4u);
    }
    CHECK(zf_bridge_verify_stock_page(page) == ZF_BRIDGE_OK);
    page[ZF_BRIDGE_COMMIT_OFF + 4u] ^= 1u;
    CHECK(zf_bridge_verify_stock_page(page) == ZF_BRIDGE_ERR_PREIMAGE);
    page[ZF_BRIDGE_COMMIT_OFF + 4u] ^= 1u;
    page[ZF_BRIDGE_COMMIT_OFF + 16u] ^= 1u;
    CHECK(zf_bridge_verify_stock_page(page) == ZF_BRIDGE_ERR_PREIMAGE);
    page[ZF_BRIDGE_COMMIT_OFF + 16u] ^= 1u;
    CHECK(zf_bridge_verify_stock_page(NULL) == ZF_BRIDGE_ERR_PREIMAGE);

    memset(shadow, 0, sizeof(shadow));
    CHECK(zf_bridge_build_shadow_page(shadow, page, gate) == ZF_BRIDGE_OK);
    {
        uint32_t w[4];
        memcpy(w, shadow + ZF_BRIDGE_COMMIT_OFF, sizeof(w));
        CHECK(w[0] == (UINT32_C(0xD2800010) | ((uint32_t)(gate & 0xFFFFu) << 5)));
        CHECK(w[1] == (UINT32_C(0xF2A00010) | ((uint32_t)((gate >> 16) & 0xFFFFu) << 5)));
        CHECK(w[2] == (UINT32_C(0xF2C00010) | ((uint32_t)((gate >> 32) & 0xFFFFu) << 5)));
        CHECK(w[3] == UINT32_C(0xD61F0200));
    }
    CHECK(memcmp(shadow, page, ZF_BRIDGE_COMMIT_OFF) == 0);
    CHECK(memcmp(shadow + ZF_BRIDGE_COMMIT_OFF + 16u,
                 page + ZF_BRIDGE_COMMIT_OFF + 16u,
                 4096u - ZF_BRIDGE_COMMIT_OFF - 16u) == 0);
    CHECK(zf_bridge_build_shadow_page(NULL, page, gate) == ZF_BRIDGE_ERR_STATE);
    CHECK(zf_bridge_build_shadow_page(shadow, page, (uintptr_t)UINT64_C(0x0001000000000000)) ==
          ZF_BRIDGE_ERR_STATE);
    page[ZF_BRIDGE_COMMIT_OFF] ^= 1u;
    CHECK(zf_bridge_build_shadow_page(shadow, page, gate) == ZF_BRIDGE_ERR_PREIMAGE);
}

static void test_bridge_l4_shadow_page(void)
{
    static uint8_t page[4096];
    static uint8_t shadow[4096];
    uint32_t words[7] = {ZF_L4_COPY_MOV_W, ZF_L4_COPY_BL_W, ZF_L4_HOOK_W0,
                         ZF_L4_HOOK_W1, ZF_L4_HOOK_W2, ZF_L4_HOOK_W3,
                         ZF_L4_RESUME_WORD};
    uintptr_t gate = (uintptr_t)UINT64_C(0x0A1234ABCD);
    uint32_t i;

    memset(page, 0x5A, sizeof(page));
    for (i = 0u; i < 7u; ++i) {
        memcpy(page + (ZF_L4_HOOK_OFF - 8u) + 4u * i, &words[i], 4u);
    }
    CHECK(zf_bridge_verify_l4_stock_page(page) == ZF_BRIDGE_OK);
    CHECK(zf_bridge_verify_l4_stock_page(NULL) == ZF_BRIDGE_ERR_PREIMAGE);
    for (i = 0u; i < 7u; ++i) {
        size_t off = (size_t)(ZF_L4_HOOK_OFF - 8u) + 4u * (size_t)i;
        page[off] ^= 1u;
        CHECK(zf_bridge_verify_l4_stock_page(page) == ZF_BRIDGE_ERR_PREIMAGE);
        page[off] ^= 1u;
    }

    memset(shadow, 0, sizeof(shadow));
    CHECK(zf_bridge_build_l4_shadow_page(shadow, page, gate) == ZF_BRIDGE_OK);
    {
        uint32_t w[4];
        memcpy(w, shadow + ZF_L4_HOOK_OFF, sizeof(w));
        CHECK(w[0] == (UINT32_C(0xD2800010) | ((uint32_t)(gate & 0xFFFFu) << 5)));
        CHECK(w[1] == (UINT32_C(0xF2A00010) | ((uint32_t)((gate >> 16) & 0xFFFFu) << 5)));
        CHECK(w[2] == (UINT32_C(0xF2C00010) | ((uint32_t)((gate >> 32) & 0xFFFFu) << 5)));
        CHECK(w[3] == UINT32_C(0xD61F0200));
    }
    CHECK(memcmp(shadow, page, ZF_L4_HOOK_OFF) == 0);
    CHECK(memcmp(shadow + ZF_L4_HOOK_OFF + 16u,
                 page + ZF_L4_HOOK_OFF + 16u,
                 4096u - ZF_L4_HOOK_OFF - 16u) == 0);
    CHECK(zf_bridge_build_l4_shadow_page(NULL, page, gate) == ZF_BRIDGE_ERR_STATE);
    CHECK(zf_bridge_build_l4_shadow_page(shadow, page, (uintptr_t)UINT64_C(0x0001000000000000)) ==
          ZF_BRIDGE_ERR_STATE);
    page[ZF_L4_HOOK_OFF] ^= 1u;
    CHECK(zf_bridge_build_l4_shadow_page(shadow, page, gate) == ZF_BRIDGE_ERR_PREIMAGE);
}

static void test_bridge_cfg_and_commit(void)
{
    ExtAfOptCfg cfg;
    ExtAfOptCfg c;
    z8_commit_ctx_t ctx;
    z8_selection_list_t sl;
    uint32_t calls;

    aiaf_cfg_default(&cfg);
    memset(&c, 0, sizeof(c));
    memset(&ctx, 0, sizeof(ctx));
    memset(&sl, 0, sizeof(sl));
    ctx.selection_list = &sl;
    ctx.frame_id = 1u;

    zf_bridge_reset();
    CHECK(zf_bridge_installed() == 0);
    CHECK(zf_bridge_enabled() == 0);
    CHECK(zf_bridge_policy_calls() == 0u);
    CHECK(zf_bridge_last_error() == ZF_BRIDGE_ERR_STATE);
    /* Master Off: gate must not enter the policy at all. */
    zf_bridge_commit(&ctx);
    CHECK(zf_bridge_policy_calls() == 0u);

    /* Simulate a successful hook install (host cannot shadow-map EG). */
    zf_bridge_note_install(ZF_BRIDGE_OK);
    CHECK(zf_bridge_installed() == 1);
    CHECK(zf_bridge_last_error() == ZF_BRIDGE_OK);

    /* Master On + Wildlife preset -> BirdAnimal profile, full feature mask. */
    cfg.master_on = 1u;
    cfg.preset = (uint8_t)Z8_AF_PRESET_BIRD;
    aiaf_cfg_finalize(&cfg, 1u);
    zf_bridge_apply_cfg(&cfg);
    CHECK(zf_bridge_enabled() == 1);
    CHECK(zf_bridge_policy_state()->enabled == 1u);
    CHECK(zf_bridge_policy_state()->profile == Z8_POL_PROFILE_BIRD_ANIMAL);
    CHECK(zf_bridge_policy_state()->feature_mask == Z8_POL_V2_FEAT_ALL);
    CHECK((zf_bridge_policy_state()->flags & Z8_POL_FLAG_STANDALONE_NO_NF) != 0u);

    /* Synthetic Zf commit context: 1 primary animal-head candidate. Policy
     * must keep the selection-list invariants and count the hook call. */
    sl.count = 1;
    sl.entries[0] = (z8_selection_entry_t){
        .action_mode = 2, .group_id = 1, .input_cat = Z8_CAT_ANIMAL_HEAD,
        .selection_rank = Z8_RANK_PRIMARY, .priority_flag = 1u,
        .selected_part_cat = Z8_CAT_ANIMAL_HEAD,
        .rect_x = 187, .rect_y = 123, .rect_w = 10, .rect_h = 10
    };
    zf_bridge_commit(&ctx);
    CHECK(zf_bridge_policy_calls() == 1u);
    CHECK(g_zf_aiaf_diag.magic == ZF_AIAF_DIAG_MAGIC);
    CHECK(g_zf_aiaf_diag.installed == 1u);
    CHECK(g_zf_aiaf_diag.enabled == 1u);
    CHECK(g_zf_aiaf_diag.gate_calls == 1u);
    CHECK(g_zf_aiaf_diag.policy_calls == 1u);
    CHECK(g_zf_aiaf_diag.profile == (uint32_t)Z8_POL_PROFILE_BIRD_ANIMAL);
    CHECK(g_zf_aiaf_diag.state_magic == Z8_SUBJ_POLICY_MAGIC);
    CHECK(g_zf_aiaf_diag.version == 5u);
    CHECK(g_zf_aiaf_diag.depth_grid_checks >= 1u);
    CHECK(g_zf_aiaf_diag.depth_grid_pol_ok == 0u); /* host resolver = NULL */
    CHECK(g_zf_aiaf_diag.depth_grid_last_slot == 0xFFFFFFFFu);
    calls = zf_bridge_policy_calls();
    CHECK(z8_subject_policy_check_invariants(&sl) == 0);
    CHECK(sl.entries[0].selection_rank == Z8_RANK_PRIMARY);
    CHECK(sl.entries[0].group_id == 1);

    /* A few more frames keep the list valid. */
    {
        unsigned t;
        for (t = 2u; t <= 6u; ++t) {
            ctx.frame_id = t;
            zf_bridge_commit(&ctx);
            CHECK(z8_subject_policy_check_invariants(&sl) == 0);
        }
        CHECK(zf_bridge_policy_calls() == calls + 5u);
    }

    /* Preset -> profile mapping. */
    cfg.preset = (uint8_t)Z8_AF_PRESET_PORTRAIT;
    aiaf_cfg_finalize(&cfg, 2u);
    zf_bridge_apply_cfg(&cfg);
    CHECK(zf_bridge_policy_state()->profile == Z8_POL_PROFILE_PEOPLE);
    cfg.preset = (uint8_t)Z8_AF_PRESET_SPORTS;
    aiaf_cfg_finalize(&cfg, 3u);
    zf_bridge_apply_cfg(&cfg);
    CHECK(zf_bridge_policy_state()->profile == Z8_POL_PROFILE_FOREGROUND);
    cfg.preset = (uint8_t)Z8_AF_PRESET_VEHICLE;
    aiaf_cfg_finalize(&cfg, 4u);
    zf_bridge_apply_cfg(&cfg);
    CHECK(zf_bridge_policy_state()->profile == Z8_POL_PROFILE_VEHICLE);
    cfg.preset = (uint8_t)Z8_AF_PRESET_CUSTOM;
    aiaf_cfg_finalize(&cfg, 5u);
    zf_bridge_apply_cfg(&cfg);
    CHECK(zf_bridge_policy_state()->profile == Z8_POL_PROFILE_VEHICLE); /* custom keeps profile */

    /* Feature mask follows cfg; zero mask disables entry into policy. */
    cfg.pol_feat_mask = Z8_POL_FEAT_STICKY;
    aiaf_cfg_finalize(&cfg, 6u);
    zf_bridge_apply_cfg(&cfg);
    CHECK(zf_bridge_policy_state()->feature_mask == Z8_POL_FEAT_STICKY);
    cfg.pol_feat_mask = 0u;
    aiaf_cfg_finalize(&cfg, 7u);
    zf_bridge_apply_cfg(&cfg);
    CHECK(zf_bridge_enabled() == 0);
    ctx.frame_id = 7u;
    calls = zf_bridge_policy_calls();
    zf_bridge_commit(&ctx);
    CHECK(zf_bridge_policy_calls() == calls);

    /* Master Off disables again. */
    cfg.pol_feat_mask = Z8_POL_V2_FEAT_ALL;
    cfg.master_on = 0u;
    aiaf_cfg_finalize(&cfg, 8u);
    zf_bridge_apply_cfg(&cfg);
    CHECK(zf_bridge_enabled() == 0);
    zf_bridge_commit(&ctx);
    CHECK(zf_bridge_policy_calls() == calls);

    /* Commit retry policy: pre-allocation failures may retry; any failure
     * after a shadow-pool allocation must be permanent/fail-closed. */
    CHECK(zf_bridge_commit_failure_is_permanent(ZF_BRIDGE_OK, 0u, 1u) == 0);
    CHECK(zf_bridge_commit_failure_is_permanent(ZF_BRIDGE_ERR_MMU, 1u, 1u) == 0);
    CHECK(zf_bridge_commit_failure_is_permanent(ZF_BRIDGE_ERR_PREIMAGE, 2u, 2u) == 0);
    CHECK(zf_bridge_commit_failure_is_permanent(ZF_BRIDGE_ERR_MMU, 1u, 2u) == 1);
    CHECK(zf_bridge_commit_failure_is_permanent(ZF_BRIDGE_ERR_VERIFY, 2u, 3u) == 1);

    /* Reset clears state. */
    zf_bridge_reset();
    CHECK(zf_bridge_installed() == 0);
    CHECK(zf_bridge_enabled() == 0);
    CHECK(zf_bridge_policy_calls() == 0u);
}


static void test_bridge_b1(void)
{
    ExtAfOptCfg cfg;
    z8_af_subject_packet_t pkt;
    uint32_t calls;

    aiaf_cfg_default(&cfg);
    memset(&pkt, 0, sizeof(pkt));
    zf_bridge_reset();
    CHECK(zf_bridge_b1_installed() == 0);
    CHECK(zf_bridge_b1_last_error() == ZF_BRIDGE_ERR_STATE);
    CHECK(zf_bridge_b1_gate_calls() == 0u);
    CHECK(zf_bridge_b1_state()->magic == Z8_AF_B1_MAGIC);
    CHECK((zf_bridge_b1_state()->flags & Z8_B1_FLAG_STANDALONE_NO_NF) != 0u);

    zf_bridge_note_install(ZF_BRIDGE_OK);
    zf_bridge_note_b1_install(ZF_BRIDGE_OK);
    CHECK(zf_bridge_b1_installed() == 1);
    CHECK(zf_bridge_b1_last_error() == ZF_BRIDGE_OK);

    cfg.master_on = 1u;
    aiaf_cfg_finalize(&cfg, 1u);
    zf_bridge_apply_cfg(&cfg);
    CHECK(zf_bridge_b1_state()->enabled == 1u);
    CHECK((zf_bridge_b1_state()->feature_mask & Z8_B1_FEAT_ALL) ==
          (Z8_B1_FEAT_ALL & ~Z8_B1_FEAT_WAVE2_MBOX));
    CHECK((zf_bridge_b1_state()->feature_mask & Z8_B1_FEAT_WAVE2_MBOX) == 0u);
    CHECK(zf_bridge_b1_state()->body_shrink_pct == 68u);
    CHECK(zf_bridge_b1_state()->head_shrink_pct == 100u);
    CHECK(g_zf_aiaf_diag.b1_installed == 1u);
    CHECK(g_zf_aiaf_diag.b1_enabled == 1u);
    CHECK(g_zf_aiaf_diag.b1_state_magic == Z8_AF_B1_MAGIC);

    /* Synthetic Zf/shape AF targets packet (same layout as Z8). */
    pkt.frame_id = 43u;
    pkt.entry_count = 1u;
    pkt.entries[0].group_id = 7;
    pkt.entries[0].priority_inv = 0u;
    pkt.entries[0].subject_type = 2u;
    pkt.entries[0].face.detect_status = 1u;
    pkt.entries[0].face.cx = 192;
    pkt.entries[0].face.cy = 128;
    pkt.entries[0].face.w = 32;
    pkt.entries[0].face.h = 32;
    pkt.flag_848 = 1u;
    pkt.roi_w = 384;
    pkt.roi_h = 256;
    calls = zf_bridge_b1_gate_calls();
    zf_bridge_b1_apply_packet(&pkt);
    CHECK(zf_bridge_b1_gate_calls() == calls + 1u);
    CHECK(zf_bridge_b1_state()->hook_calls >= 1u);
    CHECK(zf_bridge_b1_state()->last_frame_id == 43u);
    CHECK(g_zf_aiaf_diag.b1_gate_calls == calls + 1u);
    CHECK(g_zf_aiaf_diag.depth_grid_checks >= 1u);
    CHECK(g_zf_aiaf_diag.depth_grid_b1_ok == 0u); /* host resolver = NULL */
    CHECK(pkt.roi_w == 384 && pkt.roi_h == 256); /* frame rect read-only */

    /* Master Off -> packet gate inactive. */
    cfg.master_on = 0u;
    aiaf_cfg_finalize(&cfg, 2u);
    zf_bridge_apply_cfg(&cfg);
    CHECK(zf_bridge_b1_state()->enabled == 0u);
    calls = zf_bridge_b1_gate_calls();
    zf_bridge_b1_apply_packet(&pkt);
    CHECK(zf_bridge_b1_gate_calls() == calls);

    /* Legacy CFG carrying Wave2 bits is accepted but runtime strips them. */
    aiaf_cfg_default(&cfg);
    cfg.master_on = 1u;
    cfg.wave2_on = 1u;
    cfg.b1_feat_mask = Z8_B1_FEAT_ALL; /* raw includes WAVE2_MBOX */
    zf_bridge_apply_cfg(&cfg);
    CHECK((zf_bridge_b1_state()->feature_mask & Z8_B1_FEAT_WAVE2_MBOX) == 0u);

    /* Portrait + non-Standard style -> effective depth pair enters B1 mask. */
    cfg.preset = (uint8_t)Z8_AF_PRESET_PORTRAIT;
    cfg.wave2_on = 0u;
    cfg.b1_feat_mask = Z8_B1_FEAT_BIAS_CANCEL | Z8_B1_FEAT_COAST_REFRESH |
                       (1u << 30);
    aiaf_cfg_finalize(&cfg, 4u);
    zf_bridge_apply_cfg(&cfg);
    CHECK((zf_bridge_b1_state()->feature_mask & Z8_AF_DEPTH_PAIR) == Z8_AF_DEPTH_PAIR);
    CHECK((zf_bridge_b1_state()->feature_mask & Z8_AF_DEPTH_VETO) == 0u);
}

static void test_bridge_depth_grid(void)
{
    uint8_t grid[0xE84];
    uint16_t v;

    memset(grid, 0, sizeof(grid));
    CHECK(zf_bridge_depth_slot_from_index(0u) == 8);
    CHECK(zf_bridge_depth_slot_from_index(1u) == 9);
    CHECK(zf_bridge_depth_slot_from_index(2u) == 0);
    CHECK(zf_bridge_depth_slot_from_index(5u) == 3);
    CHECK(zf_bridge_depth_slot_from_index(9u) == 7);
    CHECK(zf_bridge_depth_slot_from_index(10u) == -1);
    CHECK(zf_bridge_depth_slot_from_index(0xFFFFFFFFu) == -1);
    CHECK(zf_bridge_validate_depth_grid(NULL) == 0);
    CHECK(zf_bridge_validate_depth_grid(grid) == 0);
    v = 37u; memcpy(grid + ZF_PDAF_GRID_COLS_OFF, &v, 2u);
    v = 25u; memcpy(grid + ZF_PDAF_GRID_ROWS_OFF, &v, 2u);
    v = 110u; memcpy(grid + ZF_PDAF_GRID_CELL_W_OFF, &v, 2u);
    v = 160u; memcpy(grid + ZF_PDAF_GRID_CELL_H_OFF, &v, 2u);
    CHECK(zf_bridge_validate_depth_grid(grid) == 1);
    v = 36u; memcpy(grid + ZF_PDAF_GRID_COLS_OFF, &v, 2u);
    CHECK(zf_bridge_validate_depth_grid(grid) == 0);
    v = 37u; memcpy(grid + ZF_PDAF_GRID_COLS_OFF, &v, 2u);
    v = 24u; memcpy(grid + ZF_PDAF_GRID_ROWS_OFF, &v, 2u);
    CHECK(zf_bridge_validate_depth_grid(grid) == 0);
    v = 25u; memcpy(grid + ZF_PDAF_GRID_ROWS_OFF, &v, 2u);
    v = 0u; memcpy(grid + ZF_PDAF_GRID_CELL_W_OFF, &v, 2u);
    CHECK(zf_bridge_validate_depth_grid(grid) == 0);
    v = 110u; memcpy(grid + ZF_PDAF_GRID_CELL_W_OFF, &v, 2u);
    v = 0u; memcpy(grid + ZF_PDAF_GRID_CELL_H_OFF, &v, 2u);
    CHECK(zf_bridge_validate_depth_grid(grid) == 0);
    v = 160u; memcpy(grid + ZF_PDAF_GRID_CELL_H_OFF, &v, 2u);
    v = 0x7001u; memcpy(grid + ZF_PDAF_GRID_CELL_W_OFF, &v, 2u);
    CHECK(zf_bridge_validate_depth_grid(grid) == 0);
    /* Host build has no Zf DRAM ring: resolver must fail closed. */
    CHECK(zf_bridge_depth_grid_resolve() == NULL);
}

static void fill_b1_test_packet(z8_af_subject_packet_t *p)
{
    memset(p, 0, sizeof(*p));
    p->frame_id = 43u;
    p->entry_count = 1u;
    p->entries[0].group_id = 7;
    p->entries[0].priority_inv = 0u;
    p->entries[0].subject_type = 2u;
    p->entries[0].face.detect_status = 1u;
    p->entries[0].face.cx = 192;
    p->entries[0].face.cy = 128;
    p->entries[0].face.w = 32;
    p->entries[0].face.h = 32;
    p->flag_848 = 1u;
    p->roi_w = 384;
    p->roi_h = 256;
}

static void test_bridge_depth_invalid_grid_equiv(void)
{
    static uint8_t grid[0xE84];
    ExtAfOptCfg cfg;
    z8_af_subject_packet_t pa, pb;
    int i;
    uint16_t v;

    memset(grid, 0, sizeof(grid));
    v = 37u; memcpy(grid + ZF_PDAF_GRID_COLS_OFF, &v, 2u);
    v = 25u; memcpy(grid + ZF_PDAF_GRID_ROWS_OFF, &v, 2u);
    v = 173u; memcpy(grid + ZF_PDAF_GRID_CELL_W_OFF, &v, 2u);
    v = 294u; memcpy(grid + ZF_PDAF_GRID_CELL_H_OFF, &v, 2u);
    for (i = 0; i < 37 * 25; ++i) {
        int16_t dv = 0x7fff;
        memcpy(grid + 4 + (size_t)i * 2u, &dv, 2u);
        grid[0x73E + i] = 30u; /* invalid depth bin */
        grid[0xADB + i] = 1u;  /* invalid flag */
    }
    CHECK(zf_bridge_validate_depth_grid(grid) == 1);

    /* Run A: depth_grid = NULL. */
    zf_bridge_test_set_depth_grid(NULL);
    zf_bridge_reset();
    zf_bridge_note_install(ZF_BRIDGE_OK);
    zf_bridge_note_b1_install(ZF_BRIDGE_OK);
    aiaf_cfg_default(&cfg);
    cfg.master_on = 1u;
    aiaf_cfg_finalize(&cfg, 1u);
    zf_bridge_apply_cfg(&cfg);
    fill_b1_test_packet(&pa);
    zf_bridge_b1_apply_packet(&pa);
    CHECK(g_zf_aiaf_diag.depth_grid_b1_ok == 0u);

    /* Run B: valid geometry but every depth cell invalid (QEMU state). */
    zf_bridge_test_set_depth_grid(grid);
    zf_bridge_reset();
    zf_bridge_note_install(ZF_BRIDGE_OK);
    zf_bridge_note_b1_install(ZF_BRIDGE_OK);
    aiaf_cfg_default(&cfg);
    cfg.master_on = 1u;
    aiaf_cfg_finalize(&cfg, 1u);
    zf_bridge_apply_cfg(&cfg);
    fill_b1_test_packet(&pb);
    zf_bridge_b1_apply_packet(&pb);
    CHECK(g_zf_aiaf_diag.depth_grid_b1_ok >= 1u);
    CHECK(g_zf_aiaf_diag.depth_grid_checks >= 1u);
    CHECK(memcmp(&pa, &pb, sizeof(pa)) == 0);
    zf_bridge_test_set_depth_grid(NULL);
}

static void test_preset_lock_and_setters(void)
{
    ExtAfOptCfg c;
    uint32_t pol_before, b1_before;

    aiaf_cfg_default(&c);
    c.master_on = 1u;
    CHECK(c.preset == Z8_AF_PRESET_BIRD);
    CHECK(aiaf_row_locked_by_preset(&c, AIAF_ACT_STICKY) == 1);
    CHECK(aiaf_row_locked_by_preset(&c, AIAF_ACT_COAST) == 1);
    CHECK(aiaf_row_locked_by_preset(&c, AIAF_ACT_PART) == 1);
    CHECK(aiaf_row_locked_by_preset(&c, AIAF_ACT_DEPTH) == 1);
    CHECK(aiaf_row_locked_by_preset(&c, AIAF_ACT_MASTER) == 0);
    CHECK(aiaf_row_locked_by_preset(&c, AIAF_ACT_PRESET) == 0);
    CHECK(aiaf_row_locked_by_preset(&c, AIAF_ACT_STYLE) == 0);

    /* Direct setters used by the native choice pickers. */
    aiaf_set_style(&c, 3u);
    CHECK(aiaf_style_get(&c) == 3u);
    aiaf_set_preset(&c, Z8_AF_PRESET_PORTRAIT);
    CHECK(c.preset == Z8_AF_PRESET_PORTRAIT);
    CHECK(aiaf_style_get(&c) == 3u);
    CHECK(c.pol_feat_mask == Z8_POL_V2_FEAT_ALL);
    CHECK((c.b1_feat_mask & Z8_B1_FEAT_WAVE2_MBOX) == 0u);
    CHECK((c.b1_feat_mask & Z8_B1_FEAT_DEPTH_SHRINK) == 0u);
    CHECK(c.wave2_on == 0u);

    /* Selecting Custom keeps the current masks and unlocks. */
    pol_before = c.pol_feat_mask;
    b1_before = c.b1_feat_mask;
    aiaf_set_preset(&c, Z8_AF_PRESET_CUSTOM);
    CHECK(c.preset == Z8_AF_PRESET_CUSTOM);
    CHECK(c.pol_feat_mask == pol_before);
    CHECK(c.b1_feat_mask == b1_before);
    CHECK(c.wave2_on == 0u);
    CHECK(aiaf_row_locked_by_preset(&c, AIAF_ACT_STICKY) == 0);
    CHECK(aiaf_row_locked_by_preset(&c, AIAF_ACT_COAST) == 0);
    CHECK(aiaf_row_locked_by_preset(&c, AIAF_ACT_PART) == 0);
    CHECK(aiaf_row_locked_by_preset(&c, AIAF_ACT_DEPTH) == 0);

    /* Out-of-range preset falls back to 0 (Wildlife). */
    aiaf_set_preset(&c, 99u);
    CHECK(c.preset == Z8_AF_PRESET_BIRD);

    /* Style setter preserves low B1 bits and the UI-only depth veto bit. */
    aiaf_cfg_default(&c);
    c.b1_feat_mask = (Z8_B1_FEAT_ALL & ~Z8_B1_FEAT_WAVE2_MBOX) |
                     Z8_AF_DEPTH_VETO | (2u << Z8_AF_STRATEGY_SHIFT);
    aiaf_set_style(&c, 1u);
    CHECK(aiaf_style_get(&c) == 1u);
    CHECK((c.b1_feat_mask & (Z8_B1_FEAT_ALL | Z8_AF_DEPTH_VETO)) ==
          ((Z8_B1_FEAT_ALL & ~Z8_B1_FEAT_WAVE2_MBOX) | Z8_AF_DEPTH_VETO));

    /* Cycling helpers still step preset/style by one. */
    aiaf_cfg_default(&c);
    {
        uint8_t p0 = c.preset;
        uint32_t s0 = aiaf_style_get(&c);
        aiaf_apply_action(&c, AIAF_ACT_PRESET);
        CHECK(c.preset == (uint8_t)((p0 + 1u) % Z8_AF_PRESET_COUNT));
        aiaf_apply_action(&c, AIAF_ACT_STYLE);
        CHECK(aiaf_style_get(&c) == ((s0 + 1u) & 3u));
    }
}

static void test_bridge_coast_inputs(void)
{
    ExtAfOptCfg cfg;
    uint64_t lease;

    /* Manual latch lease + override/reason predicate (mirrors host-branch semantics). */
    lease = 0u;
    CHECK(zf_bridge_manual_active_step(0u, 1000u, &lease) == 0u);
    CHECK(lease == 0u);
    CHECK(zf_bridge_manual_active_step(1u, 1000u, &lease) == 1u);
    CHECK(lease == 1000u);
    CHECK(zf_bridge_manual_active_step(1u, 1000u + 5999999u, &lease) == 1u);
    CHECK(zf_bridge_manual_active_step(1u, 1000u + 6000000u, &lease) == 0u);
    CHECK(zf_bridge_manual_active_step(0u, 9000000u, &lease) == 0u);
    CHECK(lease == 0u);
    CHECK(zf_bridge_manual_active_step(1u, 9000000u, &lease) == 1u);
    CHECK(lease == 9000000u);
    /* now_us==0 (clock unavailable) must fail-safe, not pin a permanent lease. */
    lease = 123u;
    CHECK(zf_bridge_manual_active_step(1u, 0u, &lease) == 0u);
    CHECK(lease == 123u);
    lease = 0u;
    CHECK(zf_bridge_manual_active_step(1u, 0u, &lease) == 0u);
    CHECK(lease == 0u);
    CHECK(zf_bridge_manual_override_pred(2u, 2u) == 2u);
    CHECK(zf_bridge_manual_override_pred(2u, 0u) == 0u);
    CHECK(zf_bridge_manual_override_pred(1u, 2u) == 0u);

    /* SubjectDb pointer range matches Z8 b1_valid_dram_ptr(): 0x0A/0x0E,
     * low < 0x3FFF0000, 8-byte aligned. */
    CHECK(zf_bridge_valid_dram_ptr(UINT64_C(0x0A00001000)) == 1);
    CHECK(zf_bridge_valid_dram_ptr(UINT64_C(0x0E21580600)) == 1);
    CHECK(zf_bridge_valid_dram_ptr(UINT64_C(0x0A3FFEFFF8)) == 1);
    CHECK(zf_bridge_valid_dram_ptr(UINT64_C(0x0A3FFF0000)) == 0);
    CHECK(zf_bridge_valid_dram_ptr(UINT64_C(0x0A3FFFFFF8)) == 0);
    CHECK(zf_bridge_valid_dram_ptr(UINT64_C(0x0B00001000)) == 0);
    CHECK(zf_bridge_valid_dram_ptr(UINT64_C(0x0A00001004)) == 0);
    CHECK(zf_bridge_valid_dram_ptr(0ULL) == 0);

    zf_bridge_reset();
    aiaf_cfg_default(&cfg);
    cfg.master_on = 1u;
    aiaf_cfg_finalize(&cfg, 1u);
    zf_bridge_apply_cfg(&cfg);
    CHECK(g_zf_aiaf_diag.version == 5u);
    CHECK(g_zf_aiaf_diag.subject_db_valid == 0u);
}

static void l4_fill_sync_mbox(z8_b1_l4_sync_mbox_t *m, uint32_t frame_id, uint8_t flags,
                              int8_t final_slot, int16_t post_cx, int16_t post_cy,
                              int16_t post_w, int16_t post_h, int16_t pre_cx,
                              int16_t pre_cy, int16_t cv_w, int16_t cv_h)
{
    memset(m, 0, sizeof(*m));
    m->seq = 2u;
    m->magic = Z8_B1_L4_SYNC_MAGIC;
    m->frame_id = frame_id;
    m->flags = flags;
    m->final_slot = final_slot;
    m->post_cx = post_cx;
    m->post_cy = post_cy;
    m->post_w = post_w;
    m->post_h = post_h;
    m->pre_cx = pre_cx;
    m->pre_cy = pre_cy;
    m->cv_w = cv_w;
    m->cv_h = cv_h;
}

static void test_bridge_l4_sync(void)
{
    static _Alignas(16) uint8_t l4[0x2B68];
    static uint16_t grid[4];
    ExtAfOptCfg cfg;
    z8_af_subject_packet_t pkt;
    z8_b1_l4_sync_mbox_t *mb;
    z8_b1_l4_sync_telem_t *tm;
    uint8_t *rec;
    uint32_t hook_before;
    uint32_t floor_before;

    zf_bridge_reset();
    aiaf_cfg_default(&cfg);
    cfg.master_on = 1u;
    cfg.preset = (uint8_t)Z8_AF_PRESET_BIRD;
    aiaf_cfg_finalize(&cfg, 1u);
    zf_bridge_note_install(ZF_BRIDGE_OK);
    zf_bridge_note_b1_install(ZF_BRIDGE_OK);
    zf_bridge_apply_cfg(&cfg);
    CHECK(g_zf_aiaf_diag.version == 5u);
    mb = zf_bridge_test_l4_mbox();
    tm = zf_bridge_test_l4_telem();
    CHECK(mb != NULL && tm != NULL);
    CHECK(zf_bridge_l4_requested() == 0);
    CHECK(zf_bridge_l4_installed() == 0);
    CHECK(zf_bridge_l4_active() == 0);
    CHECK(zf_bridge_l4_attempted() == 0);
    CHECK(g_zf_aiaf_diag.l4_requested == 0u);
    CHECK(g_zf_aiaf_diag.l4_active == 0u);

    memset(grid, 0, sizeof(grid));
    memset(l4, 0, sizeof(l4));
    h_wr_u32(l4 + 4u, 123u);
    l4[8] = 1u;
    zf_bridge_test_set_l4_buffers(l4, grid);
    l4_fill_sync_mbox(mb, 123u, Z8_B1_L4_FL_VALID | Z8_B1_L4_FL_MUTATED | Z8_B1_L4_FL_VETOED,
                      -1, 0, 0, 0, 0, 0, 0, 384, 256);
    zf_bridge_l4_post_copy();
    CHECK(zf_bridge_l4_gate_calls() == 1u);
    CHECK(zf_bridge_l4_hook_calls() == 0u);
    CHECK(zf_bridge_l4_sync_hits() == 0u);
    CHECK(l4[8] == 1u && l4[0x10u + 8u] == 0u);

    /* Enable requested + simulate successful install; the next B1 packet must
     * re-attach the host L4 buffers cleared by z8_af_b1_set_host_env(). */
    zf_bridge_set_l4_writeback(1);
    CHECK(zf_bridge_l4_requested() == 1);
    CHECK(zf_bridge_l4_installed() == 0);
    CHECK(zf_bridge_l4_active() == 0);
    zf_bridge_note_l4_install(ZF_BRIDGE_OK);
    CHECK(zf_bridge_l4_installed() == 1);
    CHECK(zf_bridge_l4_active() == 1);
    CHECK(zf_bridge_l4_attempted() == 1);
    CHECK(zf_bridge_l4_last_error() == ZF_BRIDGE_OK);
    CHECK(g_zf_aiaf_diag.l4_requested == 1u);
    CHECK(g_zf_aiaf_diag.l4_installed == 1u);
    CHECK(g_zf_aiaf_diag.l4_active == 1u);

    memset(&pkt, 0, sizeof(pkt));
    pkt.frame_id = 43u;
    pkt.entry_count = 1u;
    pkt.entries[0].group_id = 7;
    pkt.entries[0].subject_type = 2u;
    pkt.entries[0].face.detect_status = 1u;
    pkt.entries[0].face.cx = 192;
    pkt.entries[0].face.cy = 128;
    pkt.entries[0].face.w = 32;
    pkt.entries[0].face.h = 32;
    pkt.flag_848 = 1u;
    pkt.roi_w = 384;
    pkt.roi_h = 256;
    zf_bridge_b1_apply_packet(&pkt);

    /* VETOED exact same frame clears the L4 primary valid + marks rec[8]. */
    memset(l4, 0, sizeof(l4));
    h_wr_u32(l4 + 4u, 123u);
    l4[8] = 1u;
    l4_fill_sync_mbox(mb, 123u, Z8_B1_L4_FL_VALID | Z8_B1_L4_FL_MUTATED | Z8_B1_L4_FL_VETOED,
                      -1, 0, 0, 0, 0, 0, 0, 384, 256);
    zf_bridge_l4_post_copy();
    CHECK(l4[8] == 0u);
    CHECK(l4[0x10u + 8u] == 1u);
    CHECK(tm->l4_hook_calls == 1u);
    CHECK(tm->l4_sync_hits == 1u);
    CHECK(zf_bridge_l4_hook_calls() == 1u);
    CHECK(zf_bridge_l4_sync_hits() == 1u);
    CHECK(zf_bridge_l4_gate_calls() == 2u);
    CHECK(g_zf_aiaf_diag.l4_hook_calls == 1u);
    CHECK(g_zf_aiaf_diag.l4_sync_hits == 1u);
    CHECK(g_zf_aiaf_diag.l4_gate_calls == 2u);

    /* Stale frame VETOED and non-MUTATED flags are rejected. */
    l4[8] = 1u;
    l4[0x10u + 8u] = 0u;
    l4_fill_sync_mbox(mb, 124u, Z8_B1_L4_FL_VALID | Z8_B1_L4_FL_MUTATED | Z8_B1_L4_FL_VETOED,
                      -1, 0, 0, 0, 0, 0, 0, 384, 256);
    zf_bridge_l4_post_copy();
    CHECK(l4[8] == 1u && l4[0x10u + 8u] == 0u);
    CHECK(tm->l4_hook_calls == 2u);
    CHECK(tm->l4_sync_hits == 1u);
    l4_fill_sync_mbox(mb, 123u, Z8_B1_L4_FL_VALID | Z8_B1_L4_FL_SAME_GRP, 0,
                      110, 90, 20, 64, 100, 80, 384, 256);
    zf_bridge_l4_post_copy();
    CHECK(l4[8] == 1u && l4[0x10u + 8u] == 0u);
    CHECK(tm->l4_hook_calls == 3u);
    CHECK(tm->l4_sync_hits == 1u);

    /* SAME_GRP + MUTATED updates slot 2 fields from synthetic primary slot 0. */
    memset(l4, 0, sizeof(l4));
    h_wr_u32(l4 + 4u, 200u);
    l4[8] = 1u;
    rec = l4 + 0x10u;
    h_wr_u32(rec + 0x20u, 1u);
    h_wr_u16(rec + 0x24u, 2100u);
    h_wr_u16(rec + 0x26u, 1700u);
    h_wr_u16(rec + 0x28u, 100u);
    h_wr_u16(rec + 0x2Au, 120u);
    h_wr_u16(rec + 0x2Cu, 0x0190u);
    rec[0x2Eu] = 1u;
    l4_fill_sync_mbox(mb, 200u, (uint8_t)(Z8_B1_L4_FL_VALID | Z8_B1_L4_FL_MUTATED |
                                          Z8_B1_L4_FL_SAME_GRP | (0u << Z8_B1_L4_ORIG_SLOT_SHIFT)),
                      2, 110, 90, 20, 64, 100, 80, 384, 256);
    floor_before = tm->l4_eye_floor_hits;
    zf_bridge_l4_post_copy();
    CHECK(tm->l4_hook_calls == 4u);
    CHECK(tm->l4_sync_hits == 2u);
    CHECK(tm->l4_eye_floor_hits == floor_before + (1380 >= (int32_t)Z8_L4_EYE_MIN_L4_DIM ? 1u : 0u));
    {
        uint32_t status;
        memcpy(&status, rec + 0x5Cu, 4u);
        CHECK(status == 2u);
        CHECK(h_rd_i16(rec + 0x60u) == 2315);
        CHECK(h_rd_i16(rec + 0x62u) == 1915);
        CHECK(h_rd_i16(rec + 0x64u) == 431);
        CHECK(h_rd_i16(rec + 0x66u) == 1380);
        CHECK(h_rd_i16(rec + 0x68u) == 400);
        CHECK(rec[0x6Au] == 1u);
        CHECK(rec[0x14u] == 1u);
        CHECK(tm->l4_last_sens_wh == (UINT32_C(431) | (UINT32_C(1380) << 16)));
    }

    /* Veto/fallback from eye slot 2 to slot 0 clears the stale eye part. */
    memset(l4, 0, sizeof(l4));
    h_wr_u32(l4 + 4u, 201u);
    l4[8] = 1u;
    rec = l4 + 0x10u;
    h_wr_u32(rec + 0x5Cu, 1u);
    h_wr_u16(rec + 0x60u, 2100u);
    h_wr_u16(rec + 0x62u, 1700u);
    h_wr_u16(rec + 0x64u, 14u);
    h_wr_u16(rec + 0x66u, 14u);
    h_wr_u16(rec + 0x68u, 700u);
    rec[0x6Eu] = 1u;
    l4_fill_sync_mbox(mb, 201u, (uint8_t)(Z8_B1_L4_FL_VALID | Z8_B1_L4_FL_MUTATED |
                                          Z8_B1_L4_FL_SAME_GRP | (2u << Z8_B1_L4_ORIG_SLOT_SHIFT)),
                      0, 110, 90, 20, 20, 100, 80, 384, 256);
    zf_bridge_l4_post_copy();
    CHECK(rec[0x14u] == 3u);
    {
        uint32_t status, eye_status;
        memcpy(&status, rec + 0x20u, 4u);
        memcpy(&eye_status, rec + 0x5Cu, 4u);
        CHECK(status == 2u);
        CHECK(eye_status == 0u);
        CHECK(h_rd_i16(rec + 0x64u) == 0);
        CHECK(h_rd_i16(rec + 0x66u) == 0);
        CHECK(rec[0x6Au] == 0u);
    }

    /* NULL grid-rect pointer must take the coordinate-mismatch DX fallback
     * (span 5400x3600): orig center 1000/1700 vs expected 2156/1725 > 360. */
    zf_bridge_test_set_l4_buffers(l4, NULL);
    memset(l4, 0, sizeof(l4));
    h_wr_u32(l4 + 4u, 202u);
    l4[8] = 1u;
    rec = l4 + 0x10u;
    h_wr_u32(rec + 0x20u, 1u);
    h_wr_u16(rec + 0x24u, 1000u);
    h_wr_u16(rec + 0x26u, 1700u);
    h_wr_u16(rec + 0x28u, 100u);
    h_wr_u16(rec + 0x2Au, 120u);
    h_wr_u16(rec + 0x2Cu, 0x0190u);
    rec[0x2Eu] = 1u;
    l4_fill_sync_mbox(mb, 202u, (uint8_t)(Z8_B1_L4_FL_VALID | Z8_B1_L4_FL_MUTATED |
                                          Z8_B1_L4_FL_SAME_GRP | (0u << Z8_B1_L4_ORIG_SLOT_SHIFT)),
                      2, 100, 80, 20, 64, 100, 80, 384, 256);
    zf_bridge_l4_post_copy();
    {
        uint32_t status;
        memcpy(&status, rec + 0x5Cu, 4u);
        CHECK(status == 2u);
        CHECK(h_rd_i16(rec + 0x60u) == 1000);
        CHECK(h_rd_i16(rec + 0x62u) == 1700);
        CHECK(h_rd_i16(rec + 0x64u) == 281);
        CHECK(h_rd_i16(rec + 0x66u) == 900);
        CHECK(tm->l4_last_sens_wh == (UINT32_C(281) | (UINT32_C(900) << 16)));
    }
    zf_bridge_test_set_l4_buffers(l4, grid);

    /* Master Off: Plan 2B gate returns immediately before z8_l4_post_copy_sync(). */
    cfg.master_on = 0u;
    aiaf_cfg_finalize(&cfg, 2u);
    zf_bridge_apply_cfg(&cfg);
    memset(l4, 0, sizeof(l4));
    h_wr_u32(l4 + 4u, 300u);
    l4[8] = 1u;
    l4_fill_sync_mbox(mb, 300u, Z8_B1_L4_FL_VALID | Z8_B1_L4_FL_MUTATED | Z8_B1_L4_FL_VETOED,
                      -1, 0, 0, 0, 0, 0, 0, 384, 256);
    hook_before = tm->l4_hook_calls;
    zf_bridge_l4_post_copy();
    CHECK(tm->l4_hook_calls == hook_before);
    CHECK(l4[8] == 1u && l4[0x10u + 8u] == 0u);

    /* Toggle OFF: gate returns before entering z8_l4_post_copy_sync(). */
    cfg.master_on = 1u;
    aiaf_cfg_finalize(&cfg, 3u);
    zf_bridge_apply_cfg(&cfg);
    zf_bridge_set_l4_writeback(0);
    CHECK(zf_bridge_l4_requested() == 0);
    CHECK(zf_bridge_l4_active() == 0);
    hook_before = tm->l4_hook_calls;
    l4[8] = 1u;
    l4[0x10u + 8u] = 0u;
    zf_bridge_l4_post_copy();
    CHECK(tm->l4_hook_calls == hook_before);
    CHECK(l4[8] == 1u && l4[0x10u + 8u] == 0u);
    zf_bridge_set_l4_writeback(1);
    CHECK(zf_bridge_l4_active() == 1);

    /* Install failure is one-shot fail-closed and never activates the gate. */
    zf_bridge_reset();
    zf_bridge_note_install(ZF_BRIDGE_OK);
    zf_bridge_note_b1_install(ZF_BRIDGE_OK);
    zf_bridge_note_l4_install(ZF_BRIDGE_ERR_VERIFY);
    CHECK(zf_bridge_l4_installed() == 0);
    CHECK(zf_bridge_l4_attempted() == 1);
    CHECK(zf_bridge_l4_last_error() == ZF_BRIDGE_ERR_VERIFY);
    zf_bridge_set_l4_writeback(1);
    CHECK(zf_bridge_l4_requested() == 1);
    CHECK(zf_bridge_l4_active() == 0);
    CHECK(zf_bridge_l4_install() == ZF_BRIDGE_ERR_VERIFY);
    CHECK(g_zf_aiaf_diag.l4_last_error == (uint32_t)ZF_BRIDGE_ERR_VERIFY);
    CHECK(g_zf_aiaf_diag.l4_active == 0u);
}

int main(void)
{
    test_crc32();
    test_cfg_default();
    test_cfg_finalize_and_valid();
    test_cfg_parse_pick_slot();
    test_l4_cfg_codec();
    test_preset_params();
    test_effective_b1();
    test_menu_actions();
    test_crc_roundtrip_after_actions();
    test_ported_b1_defaults();
    test_ported_policy_defaults();
    test_bridge_stock_page();
    test_bridge_l4_shadow_page();
    test_bridge_cfg_and_commit();
    test_bridge_b1();
    test_bridge_depth_grid();
    test_bridge_depth_invalid_grid_equiv();
    test_preset_lock_and_setters();
    test_bridge_coast_inputs();
    test_bridge_l4_sync();

    printf("host_test: %d assertions, %d failures\n", g_asserts, g_failures);
    if (g_failures == 0) {
        printf("PASS all tests\n");
        return 0;
    }
    return 1;
}
