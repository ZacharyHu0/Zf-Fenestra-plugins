/* SPDX-License-Identifier: GPL-3.0-only
 * SHA-256 (FIPS 180-4), freestanding. */
#include "zfvp_sha256.h"

static uint32_t rot(uint32_t v, unsigned n) {
    return (v >> n) | (v << (32u - n));
}

#define R(a, b, c, d, e, f, g, h, k, wv) do { \
    uint32_t t1_ = (h) + (rot((e), 6u) ^ rot((e), 11u) ^ rot((e), 25u)) + \
                   (((e) & (f)) ^ ((~(e)) & (g))) + (k) + (wv); \
    uint32_t t2_ = (rot((a), 2u) ^ rot((a), 13u) ^ rot((a), 22u)) + \
                   (((a) & (b)) ^ ((a) & (c)) ^ ((b) & (c))); \
    (d) += t1_; \
    (h) = t1_ + t2_; \
} while (0)

#define SCHED(w, idx) \
    ((w)[(idx) & 15u] = (w)[(idx) & 15u] + \
        (rot((w)[((idx) + 1u) & 15u], 7u) ^ rot((w)[((idx) + 1u) & 15u], 18u) ^ ((w)[((idx) + 1u) & 15u] >> 3)) + \
        (w)[((idx) + 9u) & 15u] + \
        (rot((w)[((idx) + 14u) & 15u], 17u) ^ rot((w)[((idx) + 14u) & 15u], 19u) ^ ((w)[((idx) + 14u) & 15u] >> 10)))

static void zfvp_sha_block(uint32_t state[8], const uint8_t data[64]) {
    static const uint32_t constants[64] = {
        0x428a2f98u,0x71374491u,0xb5c0fbcfu,0xe9b5dba5u,0x3956c25bu,0x59f111f1u,0x923f82a4u,0xab1c5ed5u,
        0xd807aa98u,0x12835b01u,0x243185beu,0x550c7dc3u,0x72be5d74u,0x80deb1feu,0x9bdc06a7u,0xc19bf174u,
        0xe49b69c1u,0xefbe4786u,0x0fc19dc6u,0x240ca1ccu,0x2de92c6fu,0x4a7484aau,0x5cb0a9dcu,0x76f988dau,
        0x983e5152u,0xa831c66du,0xb00327c8u,0xbf597fc7u,0xc6e00bf3u,0xd5a79147u,0x06ca6351u,0x14292967u,
        0x27b70a85u,0x2e1b2138u,0x4d2c6dfcu,0x53380d13u,0x650a7354u,0x766a0abbu,0x81c2c92eu,0x92722c85u,
        0xa2bfe8a1u,0xa81a664bu,0xc24b8b70u,0xc76c51a3u,0xd192e819u,0xd6990624u,0xf40e3585u,0x106aa070u,
        0x19a4c116u,0x1e376c08u,0x2748774cu,0x34b0bcb5u,0x391c0cb3u,0x4ed8aa4au,0x5b9cca4fu,0x682e6ff3u,
        0x748f82eeu,0x78a5636fu,0x84c87814u,0x8cc70208u,0x90befffau,0xa4506cebu,0xbef9a3f7u,0xc67178f2u
    };
    uint32_t w[16], a, b, c, d, e, f, g, h;
    unsigned i;
    for (i = 0u; i < 16u; ++i) {
        const uint8_t *p = data + i * 4u;
        w[i] = ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
    }
    a = state[0]; b = state[1]; c = state[2]; d = state[3];
    e = state[4]; f = state[5]; g = state[6]; h = state[7];
    for (i = 0u; i < 16u; i += 8u) {
        R(a, b, c, d, e, f, g, h, constants[i + 0u], w[i + 0u]);
        R(h, a, b, c, d, e, f, g, constants[i + 1u], w[i + 1u]);
        R(g, h, a, b, c, d, e, f, constants[i + 2u], w[i + 2u]);
        R(f, g, h, a, b, c, d, e, constants[i + 3u], w[i + 3u]);
        R(e, f, g, h, a, b, c, d, constants[i + 4u], w[i + 4u]);
        R(d, e, f, g, h, a, b, c, constants[i + 5u], w[i + 5u]);
        R(c, d, e, f, g, h, a, b, constants[i + 6u], w[i + 6u]);
        R(b, c, d, e, f, g, h, a, constants[i + 7u], w[i + 7u]);
    }
    for (i = 16u; i < 64u; i += 8u) {
        R(a, b, c, d, e, f, g, h, constants[i + 0u], SCHED(w, i + 0u));
        R(h, a, b, c, d, e, f, g, constants[i + 1u], SCHED(w, i + 1u));
        R(g, h, a, b, c, d, e, f, constants[i + 2u], SCHED(w, i + 2u));
        R(f, g, h, a, b, c, d, e, constants[i + 3u], SCHED(w, i + 3u));
        R(e, f, g, h, a, b, c, d, constants[i + 4u], SCHED(w, i + 4u));
        R(d, e, f, g, h, a, b, c, constants[i + 5u], SCHED(w, i + 5u));
        R(c, d, e, f, g, h, a, b, constants[i + 6u], SCHED(w, i + 6u));
        R(b, c, d, e, f, g, h, a, constants[i + 7u], SCHED(w, i + 7u));
    }
    state[0] += a; state[1] += b; state[2] += c; state[3] += d;
    state[4] += e; state[5] += f; state[6] += g; state[7] += h;
}

void zfvp_sha256_init(zfvp_sha256 *s) {
    static const uint32_t initial[8] = {0x6a09e667u,0xbb67ae85u,0x3c6ef372u,0xa54ff53au,
                                        0x510e527fu,0x9b05688cu,0x1f83d9abu,0x5be0cd19u};
    for (unsigned i = 0u; i < 8u; ++i) s->state[i] = initial[i];
    s->bytes = 0u; s->used = 0u;
    for (unsigned i = 0u; i < 64u; ++i) s->tail[i] = 0u;
}

void zfvp_sha256_update(zfvp_sha256 *s, const void *data, uint32_t bytes) {
    const uint8_t *p = (const uint8_t *)data;
    s->bytes += (uint64_t)bytes;
    while (bytes > 0u) {
        if (s->used == 0u && bytes >= 64u) {
            zfvp_sha_block(s->state, p);
            p += 64u; bytes -= 64u;
            continue;
        }
        uint32_t n = 64u - s->used;
        if (n > bytes) n = bytes;
        for (uint32_t i = 0u; i < n; ++i) s->tail[s->used + i] = p[i];
        s->used += n; p += n; bytes -= n;
        if (s->used == 64u) {
            zfvp_sha_block(s->state, s->tail);
            s->used = 0u;
        }
    }
}

void zfvp_sha256_final(const zfvp_sha256 *s, uint8_t out[32]) {
    uint32_t state[8];
    uint8_t tail[128];
    for (unsigned i = 0u; i < 8u; ++i) state[i] = s->state[i];
    for (unsigned i = 0u; i < 128u; ++i) tail[i] = 0u;
    for (unsigned i = 0u; i < s->used; ++i) tail[i] = s->tail[i];
    tail[s->used] = 0x80u;
    unsigned padded = (s->used < 56u) ? 64u : 128u;
    uint64_t bits = s->bytes * 8u;
    for (unsigned i = 0u; i < 8u; ++i) tail[padded - 1u - i] = (uint8_t)(bits >> (i * 8u));
    zfvp_sha_block(state, tail);
    if (padded == 128u) zfvp_sha_block(state, tail + 64u);
    for (unsigned i = 0u; i < 8u; ++i) {
        out[i * 4u] = (uint8_t)(state[i] >> 24);
        out[i * 4u + 1u] = (uint8_t)(state[i] >> 16);
        out[i * 4u + 2u] = (uint8_t)(state[i] >> 8);
        out[i * 4u + 3u] = (uint8_t)state[i];
    }
}
