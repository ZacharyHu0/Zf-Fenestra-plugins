/* SPDX-License-Identifier: GPL-3.0-only
 * zf_face_gallery.h - A1A (Z8FA v2, 64-D) 8-slot gallery helpers on the
 * existing Z8FaceGalleryV2 (FACEGAL2.BIN, 17,024 B, 'Z8F2' v2) container.
 *
 * Pure functions (no firmware addresses, no MMIO, no card I/O); host-tested
 * and called only by the Zf native REID task. The gallery keeps the validated
 * Z8F2 container instead of inventing a binary layout for zf-mods' FPG2 file
 * (whose format is not published). Slots are persons[0..7]; templates use the
 * A1A backend tag (0x80 | frontal) so only Z8FA v2 embeddings are matched.
 */
#ifndef ZF_FACE_GALLERY_H
#define ZF_FACE_GALLERY_H

#include <stddef.h>
#include <stdint.h>

#include "z8_ai_ui_abi.h"
#include "z8_face_geom_v2.h"

#ifdef __cplusplus
extern "C" {
#endif

#define ZF_FG_SLOTS 8u
#define ZF_FG_SLOT_RESERVED_INDEX 8u /* gallery header reserved[8] = selected slot */

#define ZF_FG_TAG_A1A_FRONTAL ((uint8_t)(Z8_FACE_TAG_BACKEND_A1A | Z8_FACE_TAG_FRONTAL_BIT))

typedef struct zf_fg_match {
    int32_t  person;        /* 0..7 or -1 when rejected / no match */
    int32_t  best_q15;      /* top-1 person similarity in Q15         */
    int32_t  second_q15;    /* top-2 person similarity (-32768 if none)*/
    uint8_t  priority_rank; /* winning person priority_rank           */
    uint8_t  _pad[3];
} zf_fg_match_t;

/* Container check: magic/version, max_templates == 8, person_count <= 16,
 * embed_dim in {64,128} and persons[] CRC32 valid (a valid 128-D Z8F2 file is
 * a valid container but NOT compatible: caller must mark it old/read-only
 * instead of treating it as missing and overwriting it). */
int zf_fg_container_ok(const Z8FaceGalleryV2 *gal);

/* Compatible 64-D A1A gallery structure: container_ok && embed_dim == 64. */
int zf_fg_struct_ok(const Z8FaceGalleryV2 *gal);

/* Structural check + model binding: header model_fingerprint == a1a_fp and
 * the 'ZFB2' bundle stamp carries the same A1A fingerprint and land5_fp. */
int zf_fg_compatible(const Z8FaceGalleryV2 *gal, uint32_t a1a_fp, uint32_t land5_fp);

/* Initialize an empty 64-D gallery bound to a1a_fp/land5_fp with selected slot. */
void zf_fg_init_empty(Z8FaceGalleryV2 *gal, uint32_t a1a_fp, uint32_t land5_fp, uint32_t slot);

/* Bits for enabled primary slots persons[0..7] with at least one template. */
uint32_t zf_fg_slot_mask(const Z8FaceGalleryV2 *gal);
uint32_t zf_fg_count(const Z8FaceGalleryV2 *gal);

/* Selected-slot persistence in header reserved[8] (not covered by CRC). */
uint32_t zf_fg_slot_get(const Z8FaceGalleryV2 *gal);
void     zf_fg_slot_set(Z8FaceGalleryV2 *gal, uint32_t slot);

/* Enroll one 64-D Q7 embedding into slot 0..7. First enrollment writes the
 * template; re-enrolling the same slot applies per-component EMA
 * new = clamp(round((3*old + 1*fresh)/4), -127..127). Fails unless gal is
 * compatible with a1a_fp/land5_fp and the embedding is non-zero. */
int zf_fg_enroll(Z8FaceGalleryV2 *gal, uint32_t slot, const int8_t embed[64],
                 uint32_t a1a_fp, uint32_t land5_fp);

int zf_fg_clear_slot(Z8FaceGalleryV2 *gal, uint32_t slot,
                     uint32_t a1a_fp, uint32_t land5_fp);
int zf_fg_clear_all(Z8FaceGalleryV2 *gal, uint32_t a1a_fp, uint32_t land5_fp, uint32_t slot);

/* Pure-integer Q7->Q15 cosine similarity (0 FP), same formula as z8-extended. */
int32_t zf_fg_cosine_q15(const int8_t a[64], const int8_t b[64]);

/* Match a 64-D A1A embedding against primary slots 0..7 only. Applies the
 * global threshold (or per-person custom threshold) and top1-top2 margin.
 * Returns 1 and fills out->person when accepted, 0 otherwise (out->person=-1). */
int zf_fg_match(const Z8FaceGalleryV2 *gal, const int8_t embed[64],
                int32_t thresh_q15, int32_t margin_q15, zf_fg_match_t *out);

#ifdef __cplusplus
}
#endif

#endif /* ZF_FACE_GALLERY_H */
