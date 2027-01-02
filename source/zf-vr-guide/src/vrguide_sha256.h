#ifndef ZF_VRGUIDE_SHA256_H
#define ZF_VRGUIDE_SHA256_H
#include <stddef.h>
#include <stdint.h>
typedef struct { uint32_t h[8]; uint64_t bits; uint8_t buf[64]; uint32_t used; } VrgSha256;
void vrg_sha256_init(VrgSha256 *s);
void vrg_sha256_update(VrgSha256 *s, const void *data, size_t bytes);
void vrg_sha256_final(VrgSha256 *s, uint8_t out[32]);
void vrg_sha256(const void *data, size_t bytes, uint8_t out[32]);
#endif
