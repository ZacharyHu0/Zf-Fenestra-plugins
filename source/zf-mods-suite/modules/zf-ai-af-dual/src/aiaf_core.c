/* SPDX-License-Identifier: GPL-3.0-only
 * aiaf_core.c - Fenestra v1.0 Zf plugin adapter for the portable config /
 * preset / style layer of z8-extended modules/ai-af (Nikon Z8).
 *
 * The on-card format is byte-compatible with z8-extended AFOPT0/1.CFG
 * (64 B, magic 'ZAF1', version 1, IEEE CRC32 over the 64 B with crc32 zeroed).
 * No Z8 firmware address is referenced anywhere in this file.
 */
#include "aiaf_core.h"

#include <string.h>

#include "z8_af_b1_abi.h"
#include "z8_subject_policy_v2_abi.h"

/* ------------------------------------------------------------------ */
/* IEEE 802.3 CRC32                                                    */
/* ------------------------------------------------------------------ */
uint32_t aiaf_crc32(const uint8_t *data, uint32_t len)
{
    uint32_t crc = UINT32_C(0xFFFFFFFF);
    uint32_t i;
    if (!data && len != 0u) {
        return 0u;
    }
    for (i = 0u; i < len; ++i) {
        uint32_t k;
        crc ^= (uint32_t)data[i];
        for (k = 0u; k < 8u; ++k) {
            crc = (crc >> 1) ^ (UINT32_C(0xEDB88320) & (uint32_t)(-(int32_t)(crc & 1u)));
        }
    }
    return ~crc;
}

/* ------------------------------------------------------------------ */
/* ExtAfOptCfg codec (AFOPT0/1.CFG)                                    */
/* ------------------------------------------------------------------ */
static uint32_t aiaf_cfg_crc(const ExtAfOptCfg *c)
{
    uint8_t raw[EXT_AFOPT_CFG_BYTES];
    memcpy(raw, c, sizeof(raw));
    raw[12] = 0u;
    raw[13] = 0u;
    raw[14] = 0u;
    raw[15] = 0u;
    return aiaf_crc32(raw, EXT_AFOPT_CFG_BYTES);
}

void aiaf_cfg_default(ExtAfOptCfg *c)
{
    if (!c) {
        return;
    }
    memset(c, 0, sizeof(*c));
    c->master_on = 0u; /* opt-in OFF until enabled in the menu */
    c->preset = (uint8_t)Z8_AF_PRESET_BIRD;
    /* Wave2 / Core2 HD are abandoned in this port; keep the 64 B ABI fields
     * present for legacy CFG compatibility but write them disabled. */
    c->wave2_on = 0u;
    c->b1_enabled = 1u;
    c->c2_hd_mode = (uint8_t)Z8_AF_C2_OFF;
    c->pol_feat_mask = Z8_POL_V2_FEAT_ALL;
    c->b1_feat_mask = Z8_B1_FEAT_ALL & ~Z8_B1_FEAT_WAVE2_MBOX;
    aiaf_cfg_finalize(c, 0u);
}

void aiaf_cfg_finalize(ExtAfOptCfg *c, uint32_t seq)
{
    if (!c) {
        return;
    }
    c->magic = EXT_AFOPT_CFG_MAGIC;
    c->version = (uint16_t)EXT_AFOPT_CFG_VERSION;
    c->bytes = (uint16_t)EXT_AFOPT_CFG_BYTES;
    c->seq = seq;
    c->master_on = c->master_on ? 1u : 0u;
    if (c->preset >= Z8_AF_PRESET_COUNT) {
        c->preset = (uint8_t)Z8_AF_PRESET_BIRD;
    }
    /* Wave2 / Core2 HD abandoned: normalize on every new write, while
     * aiaf_cfg_valid() still accepts older nonzero CFG values. */
    c->wave2_on = 0u;
    c->b1_enabled = c->b1_enabled ? 1u : 0u;
    c->follow_subject = c->follow_subject ? 1u : 0u;
    c->c2_hd_mode = (uint8_t)Z8_AF_C2_OFF;
    if (c->bird_af != EXT_AFOPT_BIRD_OFF) {
        c->bird_af = 0u;
    }
    c->pol_feat_mask &= Z8_POL_V2_FEAT_ALL;
    c->b1_feat_mask &= Z8_AF_UI_MASK;
    c->b1_feat_mask &= ~Z8_B1_FEAT_WAVE2_MBOX;
    memset(c->reserved, 0, sizeof(c->reserved));
    c->crc32 = 0u;
    c->crc32 = aiaf_cfg_crc(c);
}

int aiaf_cfg_valid(const ExtAfOptCfg *c)
{
    uint32_t i;
    if (!c) {
        return 0;
    }
    if (c->magic != EXT_AFOPT_CFG_MAGIC || c->version != EXT_AFOPT_CFG_VERSION ||
        c->bytes != EXT_AFOPT_CFG_BYTES) {
        return 0;
    }
    if (c->master_on > 1u || c->preset >= Z8_AF_PRESET_COUNT ||
        c->wave2_on > 1u || c->follow_subject > 1u || c->b1_enabled > 1u ||
        c->c2_hd_mode >= Z8_AF_C2_COUNT || c->bird_af > EXT_AFOPT_BIRD_OFF) {
        return 0;
    }
    for (i = 0u; i < (uint32_t)sizeof(c->reserved); ++i) {
        if (c->reserved[i] != 0u) {
            return 0;
        }
    }
    return (c->crc32 == aiaf_cfg_crc(c)) ? 1 : 0;
}

int aiaf_cfg_parse(ExtAfOptCfg *out, const uint8_t raw[64])
{
    ExtAfOptCfg tmp;
    if (!out || !raw) {
        return 0;
    }
    memcpy(&tmp, raw, sizeof(tmp));
    if (!aiaf_cfg_valid(&tmp)) {
        return 0;
    }
    *out = tmp;
    return 1;
}

/* ------------------------------------------------------------------ */
/* AIAF_L4.CFG codec (16 B 'ZFL1' v1, separate from AFOPT)              */
/* ------------------------------------------------------------------ */
int aiaf_l4_cfg_encode(uint8_t raw[AIAF_L4_CFG_BYTES], int on)
{
    uint32_t crc;
    if (!raw) {
        return 0;
    }
    raw[0] = (uint8_t)(AIAF_L4_CFG_MAGIC & 0xFFu);
    raw[1] = (uint8_t)((AIAF_L4_CFG_MAGIC >> 8) & 0xFFu);
    raw[2] = (uint8_t)((AIAF_L4_CFG_MAGIC >> 16) & 0xFFu);
    raw[3] = (uint8_t)((AIAF_L4_CFG_MAGIC >> 24) & 0xFFu);
    raw[4] = (uint8_t)(AIAF_L4_CFG_VERSION & 0xFFu);
    raw[5] = (uint8_t)((AIAF_L4_CFG_VERSION >> 8) & 0xFFu);
    raw[6] = (uint8_t)(AIAF_L4_CFG_BYTES & 0xFFu);
    raw[7] = (uint8_t)((AIAF_L4_CFG_BYTES >> 8) & 0xFFu);
    raw[8] = on ? 1u : 0u;
    raw[9] = 0u;
    raw[10] = 0u;
    raw[11] = 0u;
    raw[12] = 0u;
    raw[13] = 0u;
    raw[14] = 0u;
    raw[15] = 0u;
    crc = aiaf_crc32(raw, AIAF_L4_CFG_BYTES);
    raw[12] = (uint8_t)(crc & 0xFFu);
    raw[13] = (uint8_t)((crc >> 8) & 0xFFu);
    raw[14] = (uint8_t)((crc >> 16) & 0xFFu);
    raw[15] = (uint8_t)((crc >> 24) & 0xFFu);
    return 1;
}

int aiaf_l4_cfg_parse(const uint8_t raw[AIAF_L4_CFG_BYTES], int *out_on)
{
    uint8_t tmp[AIAF_L4_CFG_BYTES];
    uint32_t want;
    uint16_t ver;
    uint16_t bytes;
    if (!raw || !out_on) {
        return 0;
    }
    if (raw[0] != 'Z' || raw[1] != 'F' || raw[2] != 'L' || raw[3] != '1') {
        return 0;
    }
    ver = (uint16_t)raw[4] | (uint16_t)((uint16_t)raw[5] << 8);
    bytes = (uint16_t)raw[6] | (uint16_t)((uint16_t)raw[7] << 8);
    if (ver != (uint16_t)AIAF_L4_CFG_VERSION || bytes != (uint16_t)AIAF_L4_CFG_BYTES) {
        return 0;
    }
    if (raw[8] > 1u || raw[9] != 0u || raw[10] != 0u || raw[11] != 0u) {
        return 0;
    }
    memcpy(tmp, raw, sizeof(tmp));
    tmp[12] = 0u;
    tmp[13] = 0u;
    tmp[14] = 0u;
    tmp[15] = 0u;
    want = (uint32_t)raw[12] |
           ((uint32_t)raw[13] << 8) |
           ((uint32_t)raw[14] << 16) |
           ((uint32_t)raw[15] << 24);
    if (aiaf_crc32(tmp, AIAF_L4_CFG_BYTES) != want) {
        return 0;
    }
    *out_on = raw[8] ? 1 : 0;
    return 1;
}

int aiaf_cfg_pick(const ExtAfOptCfg *slot0, const ExtAfOptCfg *slot1,
                  ExtAfOptCfg *out, uint32_t *slot_out)
{
    int v0;
    int v1;
    if (!out || !slot_out) {
        return 0;
    }
    v0 = (slot0 && aiaf_cfg_valid(slot0)) ? 1 : 0;
    v1 = (slot1 && aiaf_cfg_valid(slot1)) ? 1 : 0;
    if (v0 && v1) {
        if (slot1->seq > slot0->seq) {
            *out = *slot1;
            *slot_out = 1u;
        } else {
            *out = *slot0;
            *slot_out = 0u;
        }
        return 1;
    }
    if (v0) {
        *out = *slot0;
        *slot_out = 0u;
        return 1;
    }
    if (v1) {
        *out = *slot1;
        *slot_out = 1u;
        return 1;
    }
    return 0;
}

uint32_t aiaf_cfg_write_slot(uint32_t slot_valid, uint32_t current_slot)
{
    if (!slot_valid) {
        return 0u;
    }
    return current_slot ? 0u : 1u;
}

/* ------------------------------------------------------------------ */
/* Presets / style (z8_af_preset_params, Z8_AF_EFFECTIVE_B1)           */
/* ------------------------------------------------------------------ */
void aiaf_preset_params(uint32_t preset, uint32_t *out_pol_profile,
                        uint32_t *out_pol_feat, uint32_t *out_b1_feat,
                        uint8_t *out_wave2)
{
    uint32_t prof = Z8_POL_PROFILE_BIRD_ANIMAL;
    uint32_t pfm = Z8_POL_V2_FEAT_ALL;
    uint32_t bfm = Z8_B1_FEAT_ALL & ~Z8_B1_FEAT_WAVE2_MBOX;
    uint8_t w2 = 0u; /* Wave2 abandoned in this port */

    if (preset == Z8_AF_PRESET_PORTRAIT) {
        prof = Z8_POL_PROFILE_PEOPLE;
        pfm = Z8_POL_V2_FEAT_ALL;
        bfm = Z8_B1_FEAT_BIAS_CANCEL | Z8_B1_FEAT_COAST_REFRESH;
    } else if (preset == Z8_AF_PRESET_SPORTS) {
        prof = Z8_POL_PROFILE_FOREGROUND;
        pfm = Z8_POL_V2_FEAT_ALL;
        bfm = Z8_B1_FEAT_PART_TIGHTEN | Z8_B1_FEAT_DEPTH_SHRINK |
              Z8_B1_FEAT_BIAS_CANCEL | Z8_B1_FEAT_COAST_REFRESH;
    } else if (preset == Z8_AF_PRESET_VEHICLE) {
        prof = Z8_POL_PROFILE_VEHICLE;
        pfm = Z8_POL_V2_FEAT_ALL;
        bfm = Z8_B1_FEAT_PART_TIGHTEN | Z8_B1_FEAT_DEPTH_SHRINK |
              Z8_B1_FEAT_BIAS_CANCEL | Z8_B1_FEAT_COAST_REFRESH;
    }
    if (out_pol_profile) {
        *out_pol_profile = prof;
    }
    if (out_pol_feat) {
        *out_pol_feat = pfm;
    }
    if (out_b1_feat) {
        *out_b1_feat = bfm & ~Z8_B1_FEAT_WAVE2_MBOX;
    }
    if (out_wave2) {
        *out_wave2 = w2;
    }
}

uint32_t aiaf_effective_b1(uint32_t preset, uint32_t mask)
{
    uint32_t b1 = (mask & Z8_AF_B1_CONFIG_MASK) & ~Z8_B1_FEAT_WAVE2_MBOX;
    uint32_t real_b1 = Z8_B1_FEAT_ALL & ~Z8_B1_FEAT_WAVE2_MBOX;
    if (preset == Z8_AF_PRESET_PORTRAIT && (mask & (1u << 30)) &&
        (mask & real_b1) &&
        !(mask & (Z8_AF_DEPTH_VETO | Z8_AF_DEPTH_PAIR))) {
        b1 |= Z8_AF_DEPTH_PAIR;
    }
    return b1 & ~Z8_B1_FEAT_WAVE2_MBOX;
}

uint32_t aiaf_style_get(const ExtAfOptCfg *c)
{
    if (!c) {
        return 0u;
    }
    return (c->b1_feat_mask >> Z8_AF_STRATEGY_SHIFT) & 3u;
}

int aiaf_feature_on(const ExtAfOptCfg *c, uint32_t action)
{
    if (!c) {
        return 0;
    }
    switch (action) {
    case AIAF_ACT_MASTER:
        return c->master_on ? 1 : 0;
    case AIAF_ACT_STICKY:
        return (c->pol_feat_mask & Z8_POL_FEAT_STICKY) ? 1 : 0;
    case AIAF_ACT_COAST:
        return (c->pol_feat_mask & Z8_POL_FEAT_COAST_REACQ) ? 1 : 0;
    case AIAF_ACT_PART:
        return (c->pol_feat_mask & Z8_POL_FEAT_PART_STAB) ? 1 : 0;
    case AIAF_ACT_DEPTH:
        return (aiaf_effective_b1(c->preset, c->b1_feat_mask) & Z8_B1_FEAT_DEPTH_SHRINK) ? 1 : 0;
    default:
        return 0;
    }
}

void aiaf_set_preset(ExtAfOptCfg *c, uint32_t preset)
{
    if (!c) {
        return;
    }
    if (preset >= Z8_AF_PRESET_COUNT) {
        preset = 0u;
    }
    if (preset < Z8_AF_PRESET_CUSTOM) {
        uint32_t pfm = c->pol_feat_mask;
        uint32_t bfm = c->b1_feat_mask;
        aiaf_preset_params(preset, NULL, &pfm, &bfm, NULL);
        bfm |= c->b1_feat_mask & Z8_AF_STRATEGY_MASK;
        bfm &= ~Z8_B1_FEAT_WAVE2_MBOX;
        c->pol_feat_mask = pfm;
        c->b1_feat_mask = bfm;
    }
    c->wave2_on = 0u;
    c->preset = (uint8_t)preset;
    c->b1_enabled = (c->master_on && (c->b1_feat_mask & (Z8_B1_FEAT_ALL & ~Z8_B1_FEAT_WAVE2_MBOX))) ? 1u : 0u;
}

void aiaf_set_style(ExtAfOptCfg *c, uint32_t style)
{
    uint32_t bits;
    if (!c) {
        return;
    }
    style &= 3u;
    bits = c->b1_feat_mask & (Z8_B1_FEAT_ALL | Z8_AF_DEPTH_VETO);
    bits &= ~Z8_B1_FEAT_WAVE2_MBOX;
    c->b1_feat_mask = bits | (style << Z8_AF_STRATEGY_SHIFT);
    c->b1_enabled = (c->master_on &&
                     (c->b1_feat_mask & (Z8_B1_FEAT_ALL & ~Z8_B1_FEAT_WAVE2_MBOX))) ? 1u : 0u;
}

int aiaf_row_locked_by_preset(const ExtAfOptCfg *c, uint32_t action)
{
    if (!c || c->preset == Z8_AF_PRESET_CUSTOM) {
        return 0;
    }
    switch (action) {
    case AIAF_ACT_STICKY:
    case AIAF_ACT_COAST:
    case AIAF_ACT_PART:
    case AIAF_ACT_DEPTH:
        return 1;
    default:
        return 0;
    }
}

void aiaf_apply_action(ExtAfOptCfg *c, uint32_t action)
{
    if (!c) {
        return;
    }
    switch (action) {
    case AIAF_ACT_MASTER:
        c->master_on = c->master_on ? 0u : 1u;
        break;
    case AIAF_ACT_PRESET:
        aiaf_set_preset(c, (c->preset + 1u) % Z8_AF_PRESET_COUNT);
        break;
    case AIAF_ACT_STYLE:
        aiaf_set_style(c, ((c->b1_feat_mask >> Z8_AF_STRATEGY_SHIFT) + 1u) & 3u);
        break;
    case AIAF_ACT_STICKY:
        c->pol_feat_mask ^= Z8_POL_FEAT_STICKY;
        break;
    case AIAF_ACT_COAST: {
        uint32_t on = (c->pol_feat_mask & Z8_POL_FEAT_COAST_REACQ) ? 0u : 1u;
        if (on) {
            c->pol_feat_mask |= Z8_POL_FEAT_COAST_REACQ;
            c->b1_feat_mask |= Z8_B1_FEAT_COAST_REFRESH;
        } else {
            c->pol_feat_mask &= ~Z8_POL_FEAT_COAST_REACQ;
            c->b1_feat_mask &= ~Z8_B1_FEAT_COAST_REFRESH;
        }
        break;
    }
    case AIAF_ACT_PART: {
        uint32_t on = (c->pol_feat_mask & Z8_POL_FEAT_PART_STAB) ? 0u : 1u;
        if (on) {
            c->pol_feat_mask |= Z8_POL_FEAT_PART_STAB;
            c->b1_feat_mask |= Z8_B1_FEAT_BIAS_CANCEL;
        } else {
            c->pol_feat_mask &= ~Z8_POL_FEAT_PART_STAB;
            c->b1_feat_mask &= ~Z8_B1_FEAT_BIAS_CANCEL;
        }
        break;
    }
    case AIAF_ACT_DEPTH: {
        uint32_t on = (aiaf_effective_b1(c->preset, c->b1_feat_mask) & Z8_B1_FEAT_DEPTH_SHRINK) ? 0u : 1u;
        uint32_t pair = Z8_B1_FEAT_PART_TIGHTEN | Z8_B1_FEAT_DEPTH_SHRINK;
        if (on) {
            c->b1_feat_mask = (c->b1_feat_mask | pair) & ~Z8_AF_DEPTH_VETO;
        } else {
            c->b1_feat_mask = (c->b1_feat_mask & ~pair) | Z8_AF_DEPTH_VETO;
        }
        break;
    }
    default:
        break;
    }
    /* ext_cfg.c save path: b1_enabled = master_on && (b1 mask has any B1 feat). */
    c->b1_feat_mask &= ~Z8_B1_FEAT_WAVE2_MBOX;
    c->wave2_on = 0u;
    c->b1_enabled = (c->master_on &&
                     (c->b1_feat_mask & (Z8_B1_FEAT_ALL & ~Z8_B1_FEAT_WAVE2_MBOX))) ? 1u : 0u;
}
