/* SPDX-License-Identifier: GPL-3.0-only
 * faceprio_core.c - Fenestra v1.0 Zf plugin adapter for the portable core of
 * z8-extended modules/face-priority (Nikon Z8).
 *
 * Ported policy/formats keep byte-identical on-card compatibility with
 * z8-extended (FACECFG0/1.CFG 'ZFP2' v2, FACEGAL2.BIN 'Z8F2', FACETHM.BIN 'Z8FV').
 * No Z8 firmware address is referenced anywhere in this file.
 */
#include "faceprio_core.h"

#include <string.h>

#include "z8_facenp_abi.h"
#include "z8_facenp_runtime.h"
#include "z8_a1a_reid.h"
#include "z8_land5_int8.h"
#include "z8_bodynp_abi.h"

/* Local voice-mode constants (z8_voice_prompt.h is not part of the v1 port). */
#define FACEPRIO_VOICE_VOICE 0u
#define FACEPRIO_VOICE_COUNT 3u

/* ------------------------------------------------------------------ */
/* CRC32 + symbols required by the verbatim ported units              */
/* ------------------------------------------------------------------ */

uint32_t faceprio_crc32(const uint8_t *data, uint32_t len)
{
    return z8_facenp_crc32(data, len);
}

/* Referenced by gallery/z8_face_geom_v2.c (host test stub in z8-extended). */
uint32_t z8_ai_crc32_buf(const uint8_t *buf, uint32_t len)
{
    return z8_facenp_crc32(buf, len);
}

/* Referenced by ui/z8_face_vault.c (defined in z8_face_inspector.c upstream,
 * which is not part of the v1 port). The plugin never allocates the inspector
 * canvas, so the release hook is a no-op. */
void z8_face_insp_release_heap_buf(void)
{
}

/* ------------------------------------------------------------------ */
/* ExtFacePrioCfg codec (FACECFG0/1.CFG, 64 B, 'ZFP2' v2, IEEE CRC32) */
/* ------------------------------------------------------------------ */

static uint32_t fp_cfg_crc(const ExtFacePrioCfg *c)
{
    uint8_t raw[EXT_FACEPRIO_CFG_BYTES];
    memcpy(raw, c, sizeof(raw));
    raw[12] = raw[13] = raw[14] = raw[15] = 0u;
    return faceprio_crc32(raw, EXT_FACEPRIO_CFG_BYTES);
}

void faceprio_cfg_default(ExtFacePrioCfg *c)
{
    if (!c) {
        return;
    }
    memset(c, 0, sizeof(*c));
    c->mode = (uint8_t)Z8_FP_MODE_OFF;
    c->blue_box_on = 1u;
    c->sensitivity = (uint8_t)Z8_FP_SENS_STANDARD;
    c->multi_vip_policy = (uint8_t)Z8_FP_VIP_POLICY_ORDER;
    c->hotkey_btn = (uint8_t)Z8_FP_HOTKEY_OFF;
    c->confirm_frames = (uint8_t)Z8_FP_DEFAULT_CONFIRM_FRAMES;
    c->hold_frames = (uint8_t)Z8_FP_DEFAULT_HOLD_FRAMES;
    c->reserved[1] = 1u;
    faceprio_cfg_finalize(c, 0u);
}

void faceprio_cfg_finalize(ExtFacePrioCfg *c, uint32_t seq)
{
    uint8_t vmode;
    uint8_t learn;
    uint8_t tmode;
    uint8_t f2_raw[8];

    if (!c) {
        return;
    }
    c->magic = EXT_FACEPRIO_CFG_MAGIC;
    c->version = EXT_FACEPRIO_CFG_VERSION;
    c->bytes = EXT_FACEPRIO_CFG_BYTES;
    c->seq = seq;
    if (c->mode > (uint8_t)Z8_FP_MODE_REID) {
        c->mode = (uint8_t)Z8_FP_MODE_OFF;
    }
    c->blue_box_on = c->blue_box_on ? 1u : 0u;
    if (c->sensitivity >= Z8_FP_SENS_COUNT) {
        c->sensitivity = (uint8_t)Z8_FP_SENS_STANDARD;
    }
    if (c->multi_vip_policy >= Z8_FP_VIP_POLICY_COUNT) {
        c->multi_vip_policy = (uint8_t)Z8_FP_VIP_POLICY_ORDER;
    }
    c->hotkey_btn = (uint8_t)Z8_FP_HOTKEY_OFF;
    if (c->confirm_frames < 1u || c->confirm_frames > 10u) {
        c->confirm_frames = (uint8_t)Z8_FP_DEFAULT_CONFIRM_FRAMES;
    }
    if (c->hold_frames < 5u || c->hold_frames > 45u) {
        c->hold_frames = (uint8_t)Z8_FP_DEFAULT_HOLD_FRAMES;
    }
    c->reserved0 = 0u;
    vmode = (c->reserved[0] < FACEPRIO_VOICE_COUNT) ? c->reserved[0] : (uint8_t)FACEPRIO_VOICE_VOICE;
    learn = (c->reserved[1] == 2u) ? 2u : 1u;
    tmode = (c->reserved[2] < Z8_ENROLL_TRIG_COUNT) ? c->reserved[2] : (uint8_t)Z8_ENROLL_TRIG_MANUAL;
    memcpy(f2_raw, &c->reserved[4], sizeof(f2_raw));
    memset(c->reserved, 0, sizeof(c->reserved));
    c->reserved[0] = vmode;
    c->reserved[1] = learn;
    c->reserved[2] = tmode;
    memcpy(&c->reserved[4], f2_raw, sizeof(f2_raw));
    c->crc32 = 0u;
    c->crc32 = fp_cfg_crc(c);
}

int faceprio_cfg_valid(const ExtFacePrioCfg *c)
{
    uint32_t i;
    if (!c) {
        return 0;
    }
    if (c->magic != EXT_FACEPRIO_CFG_MAGIC || c->version != EXT_FACEPRIO_CFG_VERSION ||
        c->bytes != EXT_FACEPRIO_CFG_BYTES) {
        return 0;
    }
    if (c->mode > (uint8_t)Z8_FP_MODE_REID || c->blue_box_on > 1u ||
        c->sensitivity >= Z8_FP_SENS_COUNT || c->multi_vip_policy >= Z8_FP_VIP_POLICY_COUNT ||
        c->hotkey_btn >= Z8_FP_HOTKEY_COUNT || c->confirm_frames < 1u ||
        c->confirm_frames > 10u || c->hold_frames < 5u || c->hold_frames > 45u ||
        c->reserved0 != 0u) {
        return 0;
    }
    if (c->reserved[0] >= FACEPRIO_VOICE_COUNT) {
        return 0;
    }
    if (c->reserved[1] > 2u) {
        return 0;
    }
    if (c->reserved[2] >= Z8_ENROLL_TRIG_COUNT) {
        return 0;
    }
    if (c->reserved[3] != 0u) {
        return 0;
    }
    for (i = 12u; i < sizeof(c->reserved); ++i) {
        if (c->reserved[i] != 0u) {
            return 0;
        }
    }
    return c->crc32 == fp_cfg_crc(c) ? 1 : 0;
}

int faceprio_cfg_parse(ExtFacePrioCfg *out, const uint8_t raw[64])
{
    ExtFacePrioCfg tmp;
    if (!out || !raw) {
        return 0;
    }
    memcpy(&tmp, raw, sizeof(tmp));
    if (!faceprio_cfg_valid(&tmp)) {
        return 0;
    }
    *out = tmp;
    return 1;
}

uint8_t faceprio_mode_from_choice(uint32_t choice)
{
    switch (choice) {
    case 1u: return (uint8_t)Z8_FP_MODE_REID;
    case 2u: return (uint8_t)Z8_FP_MODE_LEFTMOST;
    case 3u: return (uint8_t)Z8_FP_MODE_RIGHTMOST;
    default: return (uint8_t)Z8_FP_MODE_OFF;
    }
}

uint32_t faceprio_mode_to_choice(uint8_t mode)
{
    switch (mode) {
    case (uint8_t)Z8_FP_MODE_REID: return 1u;
    case (uint8_t)Z8_FP_MODE_LEFTMOST: return 2u;
    case (uint8_t)Z8_FP_MODE_RIGHTMOST: return 3u;
    default: return 0u;
    }
}

int faceprio_cfg_pick(const ExtFacePrioCfg *slot0, const ExtFacePrioCfg *slot1,
                      ExtFacePrioCfg *out, uint32_t *slot_out)
{
    int v0;
    int v1;
    if (!out || !slot_out) {
        return 0;
    }
    v0 = (slot0 && faceprio_cfg_valid(slot0)) ? 1 : 0;
    v1 = (slot1 && faceprio_cfg_valid(slot1)) ? 1 : 0;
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

uint32_t faceprio_cfg_write_slot(uint32_t slot_valid, uint32_t current_slot)
{
    if (!slot_valid) {
        return 0u;
    }
    return current_slot ? 0u : 1u;
}

const char *faceprio_model_path(uint32_t kind, uint32_t alt)
{
    /* v2.8 candidate order:
     *   A1A (Z8FA v2, 106,592 B): NIKON\\FACEID\\ARCINT8.BIN first (zf-mods doc),
     *     then legacy FACE_VIP\\FACEMDL_A1A[_V2].BIN, then FENESTRA fallbacks.
     *   LAND5 (Z8L5 v1, 29,984 B): NIKON\\FACEID\\L5NET.BIN first, then
     *     legacy FACE_VIP\\LAND5MDL[_V2].BIN, then FENESTRA fallbacks.
     * FACENP/BODYNP keep their single historical FENESTRA path. */
    static const char *const paths[FACEPRIO_MODEL_COUNT][FACEPRIO_MODEL_PATH_ALTS] = {
        {"A:\\FENESTRA\\FACENP.BIN", NULL, NULL, NULL, NULL, NULL},
        {"A:\\NIKON\\FACEID\\ARCINT8.BIN",
         "A:\\FACE_VIP\\FACEMDL_A1A_V2.BIN",
         "A:\\FACE_VIP\\FACEMDL_A1A.BIN",
         "A:\\FENESTRA\\FACEMDL_A1A_V2.BIN",
         "A:\\FENESTRA\\FACEMDL_A1A.BIN",
         "A:\\FENESTRA\\FACEA1A.BIN"},
        {"A:\\NIKON\\FACEID\\L5NET.BIN",
         "A:\\FACE_VIP\\LAND5MDL_V2.BIN",
         "A:\\FACE_VIP\\LAND5MDL.BIN",
         "A:\\FENESTRA\\LAND5MDL_V2.BIN",
         "A:\\FENESTRA\\LAND5MDL.BIN",
         "A:\\FENESTRA\\LAND5.BIN"},
        {"A:\\FENESTRA\\BODYNP.BIN", NULL, NULL, NULL, NULL, NULL}
    };
    if (kind >= FACEPRIO_MODEL_COUNT || alt >= FACEPRIO_MODEL_PATH_ALTS) {
        return NULL;
    }
    return paths[kind][alt];
}

/* ------------------------------------------------------------------ */
/* Gallery V2 / Vault containers                                       */
/* ------------------------------------------------------------------ */

int faceprio_gallery_parse(Z8FaceGalleryV2 *out, const uint8_t *raw, uint32_t bytes)
{
    Z8FaceGalleryV2 tmp;
    if (!out || !raw || bytes != (uint32_t)sizeof(tmp)) {
        return 0;
    }
    memcpy(&tmp, raw, sizeof(tmp));
    if (!z8_face_gallery_v2_verify_crc(&tmp)) {
        return 0;
    }
    *out = tmp;
    return 1;
}

uint32_t faceprio_gallery_person_count(const Z8FaceGalleryV2 *gal)
{
    uint32_t i;
    uint32_t n = 0u;
    if (!gal || gal->person_count > Z8_FACE_V2_MAX_PERSONS) {
        return 0u;
    }
    for (i = 0u; i < Z8_FACE_V2_MAX_PERSONS; ++i) {
        if (i < Z8_FACE_V2_ADAPT_OFFSET) {
            /* Only the 8 primary VIP slots are user-registered persons;
             * persons[8..15] hold the shadow adaptive bank. */
            if (gal->persons[i].enabled && gal->persons[i].template_count > 0u) {
                ++n;
            }
        }
    }
    return n;
}

int faceprio_vault_parse(Z8FaceVault *out, const uint8_t *raw, uint32_t bytes)
{
    Z8FaceVault tmp;
    if (!out || !raw || bytes != (uint32_t)sizeof(tmp)) {
        return 0;
    }
    memcpy(&tmp, raw, sizeof(tmp));
    if (!z8_face_vault_verify_crc(&tmp)) {
        return 0;
    }
    *out = tmp;
    return 1;
}

/* ------------------------------------------------------------------ */
/* Model header probes                                                 */
/* ------------------------------------------------------------------ */

static uint32_t rd_u32le(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static int rd_le32_ok(const uint8_t *p, uint32_t bytes, uint32_t off, uint32_t *out)
{
    if (off + 4u > bytes) {
        return 0;
    }
    *out = rd_u32le(p + off);
    return 1;
}

static int probe_facenp(const uint8_t *prefix, uint32_t bytes, faceprio_model_probe_t *out)
{
    uint8_t tmp[sizeof(Z8FaceNpHeader)];
    uint32_t magic, version, total, hcrc, hcrc_at, stem_off, stem_n, r1_off, r1_n, r2_off, r2_n,
        hd_off, hd_n;

    if (bytes < (uint32_t)sizeof(Z8FaceNpHeader)) {
        return 0;
    }
    magic = rd_u32le(prefix + 0x00u);
    version = rd_u32le(prefix + 0x04u);
    total = rd_u32le(prefix + 0x0Cu);
    hcrc = rd_u32le(prefix + 0x14u);
    stem_off = rd_u32le(prefix + 0x18u);
    stem_n = rd_u32le(prefix + 0x1Cu);
    r1_off = rd_u32le(prefix + 0x20u);
    r1_n = rd_u32le(prefix + 0x24u);
    r2_off = rd_u32le(prefix + 0x28u);
    r2_n = rd_u32le(prefix + 0x2Cu);
    hd_off = rd_u32le(prefix + 0x30u);
    hd_n = rd_u32le(prefix + 0x34u);

    out->total_bytes = total;
    out->fingerprint = rd_u32le(prefix + 0x58u);
    if (magic != Z8_FACENP_MAGIC) {
        return 0;
    }
    out->present = 1u;
    if (version != Z8_FACENP_VERSION && version != Z8_FACENP_V2_VERSION) {
        return 0;
    }
    if (total < (uint32_t)sizeof(Z8FaceNpHeader) || total > Z8_FACENP_SLOT3_MAX_PAYLOAD) {
        return 0;
    }
    memcpy(tmp, prefix, sizeof(tmp));
    hcrc_at = 0x14u;
    tmp[hcrc_at] = tmp[hcrc_at + 1u] = tmp[hcrc_at + 2u] = tmp[hcrc_at + 3u] = 0u;
    if (z8_facenp_crc32(tmp, (uint32_t)sizeof(tmp)) != hcrc) {
        return 0;
    }
    if (stem_n == 0u || r1_n == 0u || r2_n == 0u || hd_n == 0u) {
        return 0;
    }
    if ((uint64_t)stem_off + stem_n > total || (uint64_t)r1_off + r1_n > total ||
        (uint64_t)r2_off + r2_n > total || (uint64_t)hd_off + hd_n > total) {
        return 0;
    }
    out->valid = 1u;
    return 1;
}

static int probe_fixed32(const uint8_t *prefix, uint32_t bytes, faceprio_model_probe_t *out,
                         uint32_t magic_exp, uint32_t version_exp, uint32_t total_exp)
{
    uint32_t magic, version, fp, total;
    if (!rd_le32_ok(prefix, bytes, 0x00u, &magic) || !rd_le32_ok(prefix, bytes, 0x04u, &version) ||
        !rd_le32_ok(prefix, bytes, 0x08u, &fp) || !rd_le32_ok(prefix, bytes, 0x0Cu, &total)) {
        return 0;
    }
    out->fingerprint = fp;
    out->total_bytes = total;
    if (magic != magic_exp) {
        return 0;
    }
    out->present = 1u;
    if (version != version_exp || total != total_exp) {
        return 0;
    }
    out->valid = 1u;
    return 1;
}

static int probe_bodynp(const uint8_t *prefix, uint32_t bytes, faceprio_model_probe_t *out)
{
    z8_bodynp_hdr_t hdr;
    if (bytes < (uint32_t)sizeof(hdr)) {
        return 0;
    }
    memcpy(&hdr, prefix, sizeof(hdr));
    out->fingerprint = hdr.crc32;
    out->total_bytes = hdr.total_bytes;
    if (hdr.magic != Z8_BODYNP_MAGIC) {
        return 0;
    }
    out->present = 1u;
    if (hdr.version != Z8_BODYNP_VERSION || hdr.total_bytes < (uint32_t)sizeof(hdr) ||
        hdr.total_bytes > UINT32_C(0x800000) || hdr.in_w != 48u || hdr.in_h != 96u ||
        hdr.emb_dim != 64u) {
        return 0;
    }
    out->valid = 1u;
    return 1;
}

int faceprio_model_probe(uint32_t kind, const uint8_t *prefix, uint32_t prefix_bytes,
                         faceprio_model_probe_t *out)
{
    if (!out) {
        return 0;
    }
    memset(out, 0, sizeof(*out));
    out->kind = kind;
    if (!prefix || prefix_bytes == 0u) {
        return 0;
    }
    switch (kind) {
    case FACEPRIO_MODEL_FACENP:
        return probe_facenp(prefix, prefix_bytes, out);
    case FACEPRIO_MODEL_A1A:
        return probe_fixed32(prefix, prefix_bytes, out, Z8_A1A_MODEL_MAGIC,
                             Z8_A1A_MODEL_VERSION, (uint32_t)sizeof(z8_a1a_model_t));
    case FACEPRIO_MODEL_LAND5:
        return probe_fixed32(prefix, prefix_bytes, out, Z8_LAND5_MAGIC, Z8_LAND5_VERSION,
                             (uint32_t)sizeof(z8_land5_model_t));
    case FACEPRIO_MODEL_BODYNP:
        return probe_bodynp(prefix, prefix_bytes, out);
    default:
        return 0;
    }
}

void faceprio_sens_thresholds(uint8_t sens, int32_t *thresh_q15, int32_t *margin_q15)
{
    int32_t th = 15073;
    int32_t mg = 2621;
    if (sens == (uint8_t)Z8_FP_SENS_LOOSE) {
        th = 13107;
        mg = 1966;
    } else if (sens == (uint8_t)Z8_FP_SENS_STRICT) {
        th = 17695;
        mg = 3277;
    }
    if (thresh_q15) {
        *thresh_q15 = th;
    }
    if (margin_q15) {
        *margin_q15 = mg;
    }
}
