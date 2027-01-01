/* SPDX-License-Identifier: GPL-3.0-only
 * zf_face_gallery.c - A1A 8-slot gallery helpers (see zf_face_gallery.h).
 */
#include "zf_face_gallery.h"

#include <string.h>

#include "z8_faceprio_abi.h"

static void fg_zero(void *dst, size_t n)
{
    uint8_t *p = (uint8_t *)dst;
    size_t i;
    for (i = 0u; i < n; ++i) {
        p[i] = 0u;
    }
}

static uint32_t fg_isqrt64(uint64_t n)
{
    uint64_t x;
    uint64_t y;
    if (n == 0ULL) {
        return 0u;
    }
    x = 1ULL << ((64u - (uint32_t)__builtin_clzll((unsigned long long)n) + 1u) >> 1);
    y = (x + n / x) >> 1;
    while (y < x) {
        x = y;
        y = (x + n / x) >> 1;
    }
    return (uint32_t)x;
}

static int fg_embed_nonzero(const int8_t embed[64])
{
    int32_t i;
    for (i = 0; i < 64; ++i) {
        if (embed[i] != 0) {
            return 1;
        }
    }
    return 0;
}

static int8_t fg_clamp_i8(int32_t v)
{
    if (v < -127) {
        return -127;
    }
    if (v > 127) {
        return 127;
    }
    return (int8_t)v;
}

static int8_t fg_ema_component(int8_t old_v, int8_t new_v)
{
    int32_t sum = (int32_t)old_v * 3 + (int32_t)new_v;
    int32_t q;
    if (sum >= 0) {
        q = (sum + 2) >> 2;
    } else {
        q = -(((-sum) + 2) >> 2);
    }
    return fg_clamp_i8(q);
}

int zf_fg_container_ok(const Z8FaceGalleryV2 *gal)
{
    if (!gal) {
        return 0;
    }
    return z8_face_gallery_v2_verify_crc(gal) == 1 ? 1 : 0;
}

int zf_fg_struct_ok(const Z8FaceGalleryV2 *gal)
{
    if (!gal || gal->embed_dim != 64u) {
        return 0;
    }
    return zf_fg_container_ok(gal);
}

int zf_fg_compatible(const Z8FaceGalleryV2 *gal, uint32_t a1a_fp, uint32_t land5_fp)
{
    if (!zf_fg_struct_ok(gal) || a1a_fp == 0u) {
        return 0;
    }
    if (gal->model_fingerprint != a1a_fp) {
        return 0;
    }
    if (gal->reserved[Z8_FACE_V2_RSV_BUNDLE_MAGIC] != Z8_FACE_V2_BUNDLE_MAGIC) {
        return 0;
    }
    if (gal->reserved[Z8_FACE_V2_RSV_A1A_FP] != a1a_fp) {
        return 0;
    }
    if (land5_fp != 0u && gal->reserved[Z8_FACE_V2_RSV_LAND5_FP] != land5_fp) {
        return 0;
    }
    if ((gal->reserved[Z8_FACE_V2_RSV_BUNDLE_FLAGS] & Z8_FACE_BFLAG_A1A_BOUND) == 0u) {
        return 0;
    }
    if (land5_fp != 0u &&
        (gal->reserved[Z8_FACE_V2_RSV_BUNDLE_FLAGS] & Z8_FACE_BFLAG_LAND5_BOUND) == 0u) {
        return 0;
    }
    return 1;
}

void zf_fg_init_empty(Z8FaceGalleryV2 *gal, uint32_t a1a_fp, uint32_t land5_fp, uint32_t slot)
{
    uint32_t i;
    if (!gal) {
        return;
    }
    z8_face_gallery_v2_init(gal, 64u, a1a_fp);
    /* Keep primary slots only; shadow adaptive slots 8..15 are unused. */
    for (i = 0u; i < Z8_FACE_V2_MAX_PERSONS; ++i) {
        fg_zero(&gal->persons[i], sizeof(gal->persons[i]));
        gal->persons[i].priority_rank = (uint8_t)i;
    }
    gal->person_count = 0u;
    gal->model_fingerprint = a1a_fp;
    if (a1a_fp != 0u) {
        z8_face_gallery_v2_stamp_bundle(gal, 0u, 0u, a1a_fp, land5_fp);
    }
    gal->reserved[ZF_FG_SLOT_RESERVED_INDEX] = slot & 7u;
    z8_face_gallery_v2_seal_crc(gal);
}

uint32_t zf_fg_slot_mask(const Z8FaceGalleryV2 *gal)
{
    uint32_t i;
    uint32_t mask = 0u;
    if (!gal || gal->magic != Z8_FACE_GALLERY_V2_MAGIC || gal->embed_dim != 64u) {
        return 0u;
    }
    for (i = 0u; i < ZF_FG_SLOTS; ++i) {
        const z8_face_person_v2_t *p = &gal->persons[i];
        if (p->enabled && p->template_count > 0u && p->embed_dim == 64u) {
            mask |= (1u << i);
        }
    }
    return mask;
}

uint32_t zf_fg_count(const Z8FaceGalleryV2 *gal)
{
    uint32_t mask = zf_fg_slot_mask(gal);
    uint32_t n = 0u;
    while (mask != 0u) {
        n += mask & 1u;
        mask >>= 1;
    }
    return n;
}

uint32_t zf_fg_slot_get(const Z8FaceGalleryV2 *gal)
{
    uint32_t slot;
    if (!gal) {
        return 0u;
    }
    slot = gal->reserved[ZF_FG_SLOT_RESERVED_INDEX];
    return slot < ZF_FG_SLOTS ? slot : 0u;
}

void zf_fg_slot_set(Z8FaceGalleryV2 *gal, uint32_t slot)
{
    if (gal && slot < ZF_FG_SLOTS) {
        gal->reserved[ZF_FG_SLOT_RESERVED_INDEX] = (uint8_t)slot;
    }
}

static void fg_set_label(z8_face_person_v2_t *p, uint32_t slot)
{
    uint32_t num = slot + 1u;
    p->label[0] = 'V';
    p->label[1] = 'I';
    p->label[2] = 'P';
    p->label[3] = ' ';
    p->label[4] = (char)('0' + (num % 10u));
    p->label[5] = '\0';
}

static void fg_fix_count_and_zero_tail(Z8FaceGalleryV2 *gal)
{
    uint32_t i;
    uint32_t count = 0u;
    for (i = 0u; i < ZF_FG_SLOTS; ++i) {
        const z8_face_person_v2_t *p = &gal->persons[i];
        if (p->enabled && p->template_count > 0u) {
            count = i + 1u;
        }
        gal->persons[i].priority_rank = (uint8_t)i;
    }
    for (i = ZF_FG_SLOTS; i < Z8_FACE_V2_MAX_PERSONS; ++i) {
        fg_zero(&gal->persons[i], sizeof(gal->persons[i]));
        gal->persons[i].priority_rank = (uint8_t)i;
    }
    gal->person_count = count;
    gal->embed_dim = 64u;
    gal->max_templates = Z8_FACE_V2_MAX_TEMPLATES;
}

int zf_fg_enroll(Z8FaceGalleryV2 *gal, uint32_t slot, const int8_t embed[64],
                 uint32_t a1a_fp, uint32_t land5_fp)
{
    z8_face_person_v2_t *p;
    int32_t target = -1;
    uint32_t t;
    uint32_t d;

    if (!gal || !embed || slot >= ZF_FG_SLOTS) {
        return 0;
    }
    if (!zf_fg_compatible(gal, a1a_fp, land5_fp) || !fg_embed_nonzero(embed)) {
        return 0;
    }
    p = &gal->persons[slot];
    if (p->enabled && p->embed_dim == 64u) {
        uint32_t tcnt = p->template_count;
        if (tcnt > Z8_FACE_V2_MAX_TEMPLATES) {
            tcnt = Z8_FACE_V2_MAX_TEMPLATES;
        }
        for (t = 0u; t < tcnt; ++t) {
            if ((p->pose_tags[t] & Z8_FACE_TAG_BACKEND_MASK) == Z8_FACE_TAG_BACKEND_A1A) {
                target = (int32_t)t;
                break;
            }
        }
    }
    if (target >= 0) {
        uint32_t ti = (uint32_t)target;
        for (d = 0u; d < 64u; ++d) {
            p->templates[ti][d] = fg_ema_component(p->templates[ti][d], embed[d]);
        }
        for (d = 64u; d < Z8_FACE_V2_EMBED_MAX_DIM; ++d) {
            p->templates[ti][d] = 0;
        }
        p->pose_tags[ti] = ZF_FG_TAG_A1A_FRONTAL;
        p->enabled = 1u;
        p->embed_dim = 64u;
        p->custom_thresh_q15 = 0;
    } else {
        fg_zero(p, sizeof(*p));
        p->enabled = 1u;
        p->embed_dim = 64u;
        p->template_count = 1u;
        p->pose_tags[0] = ZF_FG_TAG_A1A_FRONTAL;
        for (d = 0u; d < 64u; ++d) {
            p->templates[0][d] = embed[d];
        }
        p->custom_thresh_q15 = 0;
        fg_set_label(p, slot);
    }
    p->priority_rank = (uint8_t)slot;
    fg_fix_count_and_zero_tail(gal);
    gal->model_fingerprint = a1a_fp;
    z8_face_gallery_v2_stamp_bundle(gal, slot, 0u, a1a_fp, land5_fp);
    gal->reserved[ZF_FG_SLOT_RESERVED_INDEX] = (uint8_t)slot;
    z8_face_gallery_v2_seal_crc(gal);
    return 1;
}

int zf_fg_clear_slot(Z8FaceGalleryV2 *gal, uint32_t slot,
                     uint32_t a1a_fp, uint32_t land5_fp)
{
    if (!gal || slot >= ZF_FG_SLOTS) {
        return 0;
    }
    if (!zf_fg_compatible(gal, a1a_fp, land5_fp)) {
        return 0;
    }
    fg_zero(&gal->persons[slot], sizeof(gal->persons[slot]));
    if (slot + Z8_FACE_V2_ADAPT_OFFSET < Z8_FACE_V2_MAX_PERSONS) {
        fg_zero(&gal->persons[slot + Z8_FACE_V2_ADAPT_OFFSET],
                sizeof(gal->persons[slot + Z8_FACE_V2_ADAPT_OFFSET]));
    }
    fg_fix_count_and_zero_tail(gal);
    gal->model_fingerprint = a1a_fp;
    z8_face_gallery_v2_stamp_bundle(gal, slot, 0u, a1a_fp, land5_fp);
    z8_face_gallery_v2_seal_crc(gal);
    return 1;
}

int zf_fg_clear_all(Z8FaceGalleryV2 *gal, uint32_t a1a_fp, uint32_t land5_fp, uint32_t slot)
{
    if (!gal || a1a_fp == 0u) {
        return 0;
    }
    zf_fg_init_empty(gal, a1a_fp, land5_fp, slot);
    return 1;
}

int32_t zf_fg_cosine_q15(const int8_t a[64], const int8_t b[64])
{
    int64_t dot = 0;
    uint64_t na = 0ULL;
    uint64_t nb = 0ULL;
    int32_t i;

    if (!a || !b) {
        return 0;
    }
    for (i = 0; i < 64; ++i) {
        int32_t ai = (int32_t)a[i];
        int32_t bi = (int32_t)b[i];
        dot += (int64_t)ai * (int64_t)bi;
        na += (uint64_t)(int64_t)(ai * ai);
        nb += (uint64_t)(int64_t)(bi * bi);
    }
    if (na == 0ULL || nb == 0ULL) {
        return 0;
    }
    {
        uint64_t denom = (uint64_t)fg_isqrt64(na * nb);
        int64_t num;
        int64_t half;
        int64_t sim;
        if (denom == 0ULL) {
            return 0;
        }
        num = dot * 32767LL;
        half = (int64_t)(denom >> 1);
        sim = (num >= 0) ? ((num + half) / (int64_t)denom)
                         : ((num - half) / (int64_t)denom);
        if (sim > 32767LL) {
            sim = 32767LL;
        }
        if (sim < -32768LL) {
            sim = -32768LL;
        }
        return (int32_t)sim;
    }
}

int zf_fg_match(const Z8FaceGalleryV2 *gal, const int8_t embed[64],
                int32_t thresh_q15, int32_t margin_q15, zf_fg_match_t *out)
{
    int32_t top1 = -32768;
    int32_t top2 = -32768;
    int32_t top1_idx = -1;
    uint8_t top1_rank = 255u;
    int32_t top1_thr = thresh_q15;
    uint32_t p;

    if (!out) {
        return 0;
    }
    out->person = -1;
    out->best_q15 = -32768;
    out->second_q15 = -32768;
    out->priority_rank = 255u;
    out->_pad[0] = out->_pad[1] = out->_pad[2] = 0u;

    if (!gal || !embed ||
        gal->magic != Z8_FACE_GALLERY_V2_MAGIC ||
        gal->version != Z8_FACE_GALLERY_V2_VERSION ||
        gal->embed_dim != 64u ||
        gal->max_templates != Z8_FACE_V2_MAX_TEMPLATES ||
        gal->person_count > Z8_FACE_V2_MAX_PERSONS ||
        !fg_embed_nonzero(embed)) {
        return 0;
    }

    for (p = 0u; p < ZF_FG_SLOTS; ++p) {
        const z8_face_person_v2_t *per = &gal->persons[p];
        uint32_t tcnt;
        uint32_t t;
        int32_t pbest = -32768;
        int32_t pthr;

        if (!per->enabled || per->template_count == 0u || per->embed_dim != 64u) {
            continue;
        }
        tcnt = per->template_count;
        if (tcnt > Z8_FACE_V2_MAX_TEMPLATES) {
            tcnt = Z8_FACE_V2_MAX_TEMPLATES;
        }
        for (t = 0u; t < tcnt; ++t) {
            int32_t sim;
            if ((per->pose_tags[t] & Z8_FACE_TAG_BACKEND_MASK) != Z8_FACE_TAG_BACKEND_A1A) {
                continue;
            }
            sim = zf_fg_cosine_q15(embed, per->templates[t]);
            if (sim > pbest) {
                pbest = sim;
            }
        }
        if (pbest == -32768) {
            continue;
        }
        pthr = (per->custom_thresh_q15 > 0) ? per->custom_thresh_q15 : thresh_q15;
        if (pbest > top1) {
            top2 = top1;
            top1 = pbest;
            top1_idx = (int32_t)p;
            top1_rank = per->priority_rank;
            top1_thr = pthr;
        } else if (pbest > top2) {
            top2 = pbest;
        }
    }

    out->best_q15 = top1;
    out->second_q15 = top2;
    if (top1_idx >= 0 && top1 >= top1_thr) {
        if (top2 == -32768 || (top1 - top2) >= margin_q15) {
            out->person = top1_idx;
            out->priority_rank = top1_rank;
            return 1;
        }
    }
    return 0;
}
