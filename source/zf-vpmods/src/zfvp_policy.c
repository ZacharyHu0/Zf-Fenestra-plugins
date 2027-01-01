/* SPDX-License-Identifier: GPL-3.0-only */
#include "zfvp_policy.h"

int zfvp_branch_is_b(uint32_t insn) {
    return (insn & UINT32_C(0xfc000000)) == UINT32_C(0x14000000);
}

uint64_t zfvp_branch_target(uint32_t insn, uint64_t pc) {
    if (!zfvp_branch_is_b(insn)) {
        return 0u;
    }
    uint32_t imm26 = insn & UINT32_C(0x03ffffff);
    int64_t offset = (int64_t)(int32_t)(imm26 << 6) >> 6; /* sign-extend imm26 */
    return pc + (uint64_t)(offset * 4);
}

uint32_t zfvp_encode_b(uint64_t pc, uint64_t target) {
    if (((pc | target) & 3u) != 0u) {
        return 0u;
    }
    int64_t delta = (int64_t)target - (int64_t)pc;
    if (delta < -(INT64_C(1) << 27) || delta >= (INT64_C(1) << 27)) {
        return 0u;
    }
    uint32_t imm26 = (uint32_t)(delta / 4) & UINT32_C(0x03ffffff);
    return UINT32_C(0x14000000) | imm26;
}

int zfvp_hook_route_present(uint32_t insn, uint64_t site_va, uint64_t expected_veneer_va) {
    return zfvp_branch_is_b(insn) && zfvp_branch_target(insn, site_va) == expected_veneer_va;
}

int zfvp_page_all_zero(const uint8_t *page, uint32_t bytes) {
    uint8_t acc = 0u;
    if (!page) {
        return 0;
    }
    for (uint32_t i = 0u; i < bytes; ++i) {
        acc = (uint8_t)(acc | page[i]);
    }
    return acc == 0u;
}

int zfvp_route_poll_step(uint32_t attempt, uint32_t max_attempts, int present) {
    if (present) {
        return ZFVP_ROUTE_READY;
    }
    if (max_attempts == 0u || attempt + 1u >= max_attempts) {
        return ZFVP_ROUTE_TIMEOUT;
    }
    return ZFVP_ROUTE_WAIT;
}

static uint32_t zfvp_rd32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint64_t zfvp_rd64(const uint8_t *p) {
    return (uint64_t)zfvp_rd32(p) | ((uint64_t)zfvp_rd32(p + 4) << 32);
}

int zfvp_fnor_parse_header(const uint8_t *raw, zfvp_fnor_header *out) {
    if (!raw || !out) {
        return 0;
    }
    if (raw[0] != 'F' || raw[1] != 'N' || raw[2] != 'O' || raw[3] != 'R') {
        return 0;
    }
    out->version = zfvp_rd32(raw + 4);
    out->header_bytes = zfvp_rd32(raw + 8);
    out->flags = zfvp_rd32(raw + 12);
    for (uint32_t i = 0u; i < 32u; ++i) {
        out->target_sha256[i] = raw[16u + i];
        out->payload_sha256[i] = raw[48u + i];
    }
    out->file_bytes = zfvp_rd64(raw + 80);
    out->entry_count = zfvp_rd32(raw + 88);
    out->reserved = zfvp_rd32(raw + 92);
    if (out->version != 1u && out->version != 2u) {
        return 0;
    }
    if (out->header_bytes != ZFVP_FNOR_HEADER_BYTES || out->flags != 0u || out->reserved != 0u) {
        return 0;
    }
    if (out->entry_count == 0u || out->entry_count > ZFVP_FNOR_MAX_ENTRIES) {
        return 0;
    }
    if (out->file_bytes < (uint64_t)ZFVP_FNOR_HEADER_BYTES +
                               (uint64_t)out->entry_count * (uint64_t)ZFVP_FNOR_ENTRY_BYTES ||
        out->file_bytes > (uint64_t)ZFVP_FNOR_MAX_FILE_BYTES) {
        return 0;
    }
    return 1;
}

int zfvp_fnor_parse_entry(const uint8_t *raw, zfvp_fnor_entry *out) {
    if (!raw || !out) {
        return 0;
    }
    out->nor_offset = zfvp_rd64(raw);
    out->payload_offset = zfvp_rd64(raw + 8);
    out->bytes = zfvp_rd32(raw + 16);
    out->flags = zfvp_rd32(raw + 20);
    for (uint32_t i = 0u; i < 32u; ++i) {
        out->original_sha256[i] = raw[24u + i];
    }
    out->reserved = zfvp_rd64(raw + 56);
    if (out->reserved != 0u) {
        return 0;
    }
    if ((out->flags & ~(ZFVP_FNOR_FLAG_HAS_ORIG_SHA | ZFVP_FNOR_FLAG_LIVE_DATA)) != 0u) {
        return 0;
    }
    if ((out->flags & ZFVP_FNOR_FLAG_HAS_ORIG_SHA) == 0u) {
        return 0;
    }
    if (out->bytes == 0u || out->bytes > ZFVP_FNOR_MAX_ENTRY_BYTES) {
        return 0;
    }
    return 1;
}

uint64_t zfvp_fnor_target_va(const zfvp_fnor_entry *e) {
    if (e->flags & ZFVP_FNOR_FLAG_LIVE_DATA) {
        return e->nor_offset;
    }
    return ZFVP_FNOR_WINDOW_BASE + e->nor_offset;
}

int zfvp_va_in_cave(uint64_t va, uint32_t bytes) {
    if (bytes == 0u || va < ZFVP_CAVE_LO || va > ZFVP_CAVE_HI) {
        return 0;
    }
    return (uint64_t)bytes <= ZFVP_CAVE_HI - va;
}
