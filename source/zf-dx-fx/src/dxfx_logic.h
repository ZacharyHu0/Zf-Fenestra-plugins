/* SPDX-License-Identifier: GPL-3.0-only
 * zf-dx-fx — Fenestra v1.0 plugin for Nikon Zf C3.01.
 * Pure logic shared by the module and the host test (no Fenestra headers).
 */
#ifndef DXFX_LOGIC_H
#define DXFX_LOGIC_H
#include <stdint.h>

#define DXFX_CFG_MAGIC0 'D'
#define DXFX_CFG_MAGIC1 'X'
#define DXFX_CFG_MAGIC2 'F'
#define DXFX_CFG_MAGIC3 'X'
#define DXFX_CFG_VERSION 1u

typedef struct {
    char magic[4];
    uint16_t version;
    uint16_t bytes;
    uint32_t enabled;
    uint32_t seq;
    uint32_t crc32;
    uint32_t reserved;
    uint64_t reserved2;
} DxfxConfig;
/* 4+2+2+4+4+4+4+8 = 32 bytes, no implicit padding. */
_Static_assert(sizeof(DxfxConfig) == 32u, "DxfxConfig layout");

static inline uint32_t dxfx_crc32(const void *data, uint32_t bytes)
{
    const uint8_t *p = (const uint8_t *)data;
    uint32_t crc = 0xffffffffu;
    for (uint32_t i = 0u; i < bytes; ++i) {
        crc ^= (uint32_t)p[i];
        for (uint32_t b = 0u; b < 8u; ++b) {
            uint32_t mask = 0u - (crc & 1u);
            crc = (crc >> 1) ^ (0xedb88320u & mask);
        }
    }
    return ~crc;
}

static inline void dxfx_config_finalize(DxfxConfig *c, uint32_t enabled, uint32_t seq)
{
    c->magic[0] = DXFX_CFG_MAGIC0;
    c->magic[1] = DXFX_CFG_MAGIC1;
    c->magic[2] = DXFX_CFG_MAGIC2;
    c->magic[3] = DXFX_CFG_MAGIC3;
    c->version = DXFX_CFG_VERSION;
    c->bytes = (uint16_t)sizeof(*c);
    c->enabled = enabled ? 1u : 0u;
    c->seq = seq;
    c->reserved = 0u;
    c->reserved2 = 0u;
    c->crc32 = dxfx_crc32(c, 16u);
}

static inline int dxfx_config_valid(const DxfxConfig *c)
{
    if (!c || c->magic[0] != DXFX_CFG_MAGIC0 || c->magic[1] != DXFX_CFG_MAGIC1 ||
        c->magic[2] != DXFX_CFG_MAGIC2 || c->magic[3] != DXFX_CFG_MAGIC3)
        return 0;
    if (c->version != DXFX_CFG_VERSION || c->bytes != (uint16_t)sizeof(*c))
        return 0;
    if (c->enabled > 1u)
        return 0;
    return c->crc32 == dxfx_crc32(c, 16u);
}

/* Gate decisions.
 * Zf C3.01 stock property pair (verified in Zf EG, see tools/verify_eg_evidence.py):
 *   0x4002b0c = DX lens attribute (0 = not DX; 1/2/3 = DX)
 *   0x4002b13 = FX-area exemption flag (stock: 1 on an FX lens, 0 on a DX lens)
 * Stock guards read (attr != 0 && exempt == 0) as "DX lens restricts the area".
 * When enabled, we make the exemption cell read 1 while a DX lens is attached;
 * when disabled, we restore the stock 0 we replaced.
 */
enum { DXFX_STEP_NONE = 0u, DXFX_STEP_FORCE_EXEMPT = 1u, DXFX_STEP_RESTORE_EXEMPT = 2u };

static inline uint32_t dxfx_gate_decision(uint32_t enabled, uint32_t attr,
                                          uint32_t exempt, uint32_t overridden)
{
    if (enabled)
        return (attr != 0u && exempt == 0u) ? DXFX_STEP_FORCE_EXEMPT : DXFX_STEP_NONE;
    if (overridden && attr != 0u && exempt != 0u)
        return DXFX_STEP_RESTORE_EXEMPT;
    return DXFX_STEP_NONE;
}

static inline uint32_t dxfx_gate_next_overridden(uint32_t enabled, uint32_t step,
                                                 uint32_t overridden)
{
    if (step == DXFX_STEP_FORCE_EXEMPT)
        return 1u;
    if (!enabled)
        return 0u;
    return overridden;
}

#endif
