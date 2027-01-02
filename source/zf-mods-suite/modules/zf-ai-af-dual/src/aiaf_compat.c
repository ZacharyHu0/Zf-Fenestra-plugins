/* SPDX-License-Identifier: GPL-3.0-only
 * Symbols referenced by the retained vendored ai-af host branches whose
 * upstream owner is NOT part of this plugin:
 *
 *   - modules/bird-af owns z8_bird_af_packet/on/set/turn. Its own stub
 *     (modules/bird-af/stub/bird_af_stub.c) and core/include/z8_bird_af.h
 *     define them as "birds are left to the stock firmware" (return 0).
 *     This port carries the same semantics.
 *   - v12 removed the AI hot-loader unit that owned z8_ai_crc32_buf; the
 *     retained face-geometry and IPU-snapshot units only need the same
 *     IEEE CRC32, provided here through aiaf_crc32().
 */
#include <stdint.h>

#include "aiaf_core.h"

struct z8_af_subject_packet;

int z8_bird_af_packet(struct z8_af_subject_packet *pkt)
{
    (void)pkt;
    return 0;
}

int z8_bird_af_on(void)
{
    return 0;
}

void z8_bird_af_set(int on)
{
    (void)on;
}

uint32_t z8_bird_af_turn(void)
{
    return 0u;
}

uint32_t z8_ai_crc32_buf(const uint8_t *buf, uint32_t len)
{
    return aiaf_crc32(buf, len);
}
