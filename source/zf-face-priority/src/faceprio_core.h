/* SPDX-License-Identifier: GPL-3.0-only
 * faceprio_core.h - Fenestra v1.0 Zf plugin adapter for the z8-extended
 * modules/face-priority portable core (config, gallery, vault, model probes).
 *
 * All functions here are pure (no firmware addresses, no MMIO, no card I/O) and
 * are exercised by tools/host_test.c on the host as well as by the native v4
 * module on the camera.
 */
#ifndef FACEPRIO_CORE_H
#define FACEPRIO_CORE_H

#include <stdint.h>

#include "z8_ai_ui_abi.h"     /* ExtFacePrioCfg (FACECFG0/1.CFG 64 B 'ZFP2') */
#include "z8_face_geom_v2.h"  /* Z8FaceGalleryV2 (FACEGAL2.BIN 17,024 B)     */
#include "z8_face_vault.h"    /* Z8FaceVault (FACETHM.BIN 528,448 B)         */

/* v1 has no verified Zf C3.01 firmware slot for the subject-selection bridge.
 * The Z8 ROM hook table in z8-extended is bound to Nikon Z8 C3.11/C4.71
 * addresses and must not be installed on Zf C3.01. */
#define FACEPRIO_BRIDGE_NONE 0u

/* IEEE 802.3 CRC32 matching z8-extended (z8_facenp_crc32 / ext_crc32_ieee). */
uint32_t faceprio_crc32(const uint8_t *data, uint32_t len);

/* ---- ExtFacePrioCfg codec (identical on-card format to z8-extended) ---- */
void faceprio_cfg_default(ExtFacePrioCfg *c);
void faceprio_cfg_finalize(ExtFacePrioCfg *c, uint32_t seq);
int  faceprio_cfg_valid(const ExtFacePrioCfg *c);
int  faceprio_cfg_parse(ExtFacePrioCfg *out, const uint8_t raw[64]);

/* UI choice index (0 Off, 1 Registered priority, 2 Leftmost, 3 Rightmost)
 * <-> ExtFacePrioCfg.mode (0 Off, 1 Leftmost, 2 Rightmost, 3 REID). */
uint8_t  faceprio_mode_from_choice(uint32_t choice);
uint32_t faceprio_mode_to_choice(uint8_t mode);

/* Dual-slot FACECFG0/1 selection and alternation (pure, host-tested).
 * slot0/slot1 are the parsed contents of FACECFG0.CFG/FACECFG1.CFG or NULL when
 * the file is absent or failed validation. Returns 1 and fills out/slot_out when
 * at least one slot is valid (higher seq wins), 0 when neither is valid. */
int      faceprio_cfg_pick(const ExtFacePrioCfg *slot0, const ExtFacePrioCfg *slot1,
                           ExtFacePrioCfg *out, uint32_t *slot_out);
/* Slot index to write next: 0 on first save, otherwise the slot not holding
 * the current valid config. */
uint32_t faceprio_cfg_write_slot(uint32_t slot_valid, uint32_t current_slot);

/* On-card model path table: kind = FACEPRIO_MODEL_*, alt = 0..FACEPRIO_MODEL_PATH_ALTS-1
 * in priority order (alt = 0 primary; NULL when no further candidate exists). */
#define FACEPRIO_MODEL_PATH_ALTS 6u
const char *faceprio_model_path(uint32_t kind, uint32_t alt);

/* ---- Gallery V2 (FACEGAL2.BIN, 17,024 B) ---- */
int      faceprio_gallery_parse(Z8FaceGalleryV2 *out, const uint8_t *raw, uint32_t bytes);
uint32_t faceprio_gallery_person_count(const Z8FaceGalleryV2 *gal);

/* ---- Thumbnail vault (FACETHM.BIN, 528,448 B) ---- */
int faceprio_vault_parse(Z8FaceVault *out, const uint8_t *raw, uint32_t bytes);

/* ---- Model header probes (prefix bytes read from card) ---- */
enum {
    FACEPRIO_MODEL_FACENP = 0,
    FACEPRIO_MODEL_A1A,
    FACEPRIO_MODEL_LAND5,
    FACEPRIO_MODEL_BODYNP,
    FACEPRIO_MODEL_COUNT
};
#define FACEPRIO_MODEL_PREFIX_BYTES 256u

typedef struct faceprio_model_probe {
    uint32_t kind;
    uint32_t present;       /* magic matched in the read prefix */
    uint32_t valid;         /* structural header checks passed */
    uint32_t crc_verified;  /* full-payload CRC verified (prefix-only => 0) */
    uint32_t total_bytes;   /* total_bytes field from the model header */
    uint32_t fingerprint;   /* model_fingerprint / model_build_id / crc32 field */
} faceprio_model_probe_t;

int faceprio_model_probe(uint32_t kind, const uint8_t *prefix, uint32_t prefix_bytes,
                         faceprio_model_probe_t *out);

/* Sensitivity preset -> Re-ID acceptance threshold / top1-top2 margin (Q15).
 * Values mirror z8-extended fp_enroll_sync_thresholds (z8_ai_ui_abi.h):
 * Loose 13107/1966, Standard 15073/2621, Strict 17695/3277; invalid => Standard. */
void faceprio_sens_thresholds(uint8_t sens, int32_t *thresh_q15, int32_t *margin_q15);

#endif /* FACEPRIO_CORE_H */
