/* SPDX-License-Identifier: GPL-3.0-only
 * aiaf_core.h - Fenestra v1.0 Zf plugin adapter for the z8-extended
 * modules/ai-af "AF Strategy" configuration (AFOPT0/1.CFG, 64 B 'ZAF1' v1).
 *
 * All functions here are pure (no firmware addresses, no MMIO, no card I/O)
 * and are exercised by tools/host_test.c on the host as well as by the native
 * v4 module on the camera.
 */
#ifndef AIAF_CORE_H
#define AIAF_CORE_H

#include <stdint.h>

#include "z8_ai_ui_abi.h"   /* ExtAfOptCfg, Z8_AF_PRESET_*, Z8_AF_C2_* */

/* v1 has no verified Zf C3.01 firmware bridge: the Z8 ROM hook addresses in
 * z8-extended belong to Nikon Z8 C3.11/C4.71 and must not be used on Zf. */
#define AIAF_BRIDGE_NONE 0u

/* Menu actions = the setting rows of the WonderLantern page. */
enum {
    AIAF_ACT_MASTER = 0,   /* AI AF Enhancement            (master_on)            */
    AIAF_ACT_PRESET,       /* Scene Preset                 (preset)               */
    AIAF_ACT_STYLE,        /* AF Style                     (b1 bits 30..31)       */
    AIAF_ACT_STICKY,       /* Anti-Decoy Lock              (Z8_POL_FEAT_STICKY)   */
    AIAF_ACT_COAST,        /* Occlusion Coast              (pol + b1 bits)        */
    AIAF_ACT_PART,         /* Part Stability               (pol + b1 bits)        */
    AIAF_ACT_DEPTH,        /* AF Depth Shrink              (b1 pair + veto)       */
    AIAF_ACT_COUNT
};

/* IEEE 802.3 CRC32 matching z8-extended ext_crc32_ieee / z8_facenp_crc32. */
uint32_t aiaf_crc32(const uint8_t *data, uint32_t len);

/* ---- ExtAfOptCfg codec (identical on-card format to z8-extended) ---- */
void aiaf_cfg_default(ExtAfOptCfg *c);
void aiaf_cfg_finalize(ExtAfOptCfg *c, uint32_t seq);
int  aiaf_cfg_valid(const ExtAfOptCfg *c);
int  aiaf_cfg_parse(ExtAfOptCfg *out, const uint8_t raw[64]);

/* ---- AIAF_L4.CFG codec: persisted optional AF box sync toggle ---- */
#define AIAF_L4_CFG_MAGIC   UINT32_C(0x314C465A) /* 'ZFL1' little-endian */
#define AIAF_L4_CFG_VERSION 1u
#define AIAF_L4_CFG_BYTES   16u

/* 16 B standalone record: magic/version/size/on/reserved[3]/crc32.
 * Kept outside AFOPT0/1.CFG so the 64 B ZAF1 v1 layout stays unchanged.
 * encode returns 1 on success (0 if raw is NULL).
 * parse returns 1 only for a valid record and writes 0/1 to *out_on; a
 * missing/corrupt record must be treated as Off by the caller. */
int aiaf_l4_cfg_encode(uint8_t raw[AIAF_L4_CFG_BYTES], int on);
int aiaf_l4_cfg_parse(const uint8_t raw[AIAF_L4_CFG_BYTES], int *out_on);

/* Dual-slot AFOPT0.CFG / AFOPT1.CFG selection and alternation (pure).
 * Returns 1 and fills out/slot_out when at least one slot is valid (higher
 * seq wins; equal seq keeps slot 0, matching upstream "tmp.seq > best_seq"). */
int      aiaf_cfg_pick(const ExtAfOptCfg *slot0, const ExtAfOptCfg *slot1,
                       ExtAfOptCfg *out, uint32_t *slot_out);
/* Next slot to write: 0 on first save, otherwise the slot not holding the
 * current valid config. */
uint32_t aiaf_cfg_write_slot(uint32_t slot_valid, uint32_t current_slot);

/* ---- Preset / style helpers (mirror z8_af_preset_params + Z8_AF_EFFECTIVE_B1) ---- */
void aiaf_preset_params(uint32_t preset, uint32_t *out_pol_profile,
                        uint32_t *out_pol_feat, uint32_t *out_b1_feat,
                        uint8_t *out_wave2);
uint32_t aiaf_effective_b1(uint32_t preset, uint32_t mask);
uint32_t aiaf_style_get(const ExtAfOptCfg *c);

/* 1 when a toggle row is currently On (for UI display and host tests). */
int aiaf_feature_on(const ExtAfOptCfg *c, uint32_t action);

/* Apply one user click/cycle to cfg, mirroring the upstream ext_menu_ui.c
 * handlers (including the saved b1_enabled rule from ext_cfg.c). Does not
 * recompute the CRC; the caller calls aiaf_cfg_finalize(c, seq) afterwards. */
void aiaf_apply_action(ExtAfOptCfg *c, uint32_t action);

/* Direct setters used by the native choice pickers (Scene Preset / AF Style). */
void aiaf_set_preset(ExtAfOptCfg *c, uint32_t preset);
void aiaf_set_style(ExtAfOptCfg *c, uint32_t style);

/* 1 when the row is rewritten by the selected scene preset and therefore must
 * be read-only unless preset == Custom CFG (Z8_AF_PRESET_CUSTOM). */
int aiaf_row_locked_by_preset(const ExtAfOptCfg *c, uint32_t action);

#endif /* AIAF_CORE_H */
