/* SPDX-License-Identifier: GPL-3.0-only
 * Minimal SHA-256 (FIPS 180-4) for zfvpmods self-apply verification.
 * Adapted from Fenestra Core src/sha256.c (no libc dependencies). */
#ifndef ZFVP_SHA256_H
#define ZFVP_SHA256_H
#include <stdint.h>

typedef struct {
    uint32_t state[8];
    uint64_t bytes;
    uint32_t used;
    uint8_t tail[64];
} zfvp_sha256;

void zfvp_sha256_init(zfvp_sha256 *s);
void zfvp_sha256_update(zfvp_sha256 *s, const void *data, uint32_t bytes);
void zfvp_sha256_final(const zfvp_sha256 *s, uint8_t out[32]);

#endif
