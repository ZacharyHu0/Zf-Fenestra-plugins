/* SPDX-License-Identifier: GPL-3.0-only */
/* Shared low-heap streaming .zfp (ZFP1) patch loader for Fenestra v1.0 zf-mods modules.
 *  - Peak heap: 0 B (uses caller static rollback buffers + 4 KiB stack/static scratch)
 *  - Safe card I/O: caps every camera.card.read() call to <= 511 B (Zf C3.01 CARD_READ_MAX)
 *  - Real-HW cave support: accepts all-0x00 (QEMU/eg.bin) OR >=95% 0xFF with popcount>=6
 *    (real Zf C3.01 uninitialized DRAM cave) OR idempotent match to repl_sha256
 *  - Clean shutdown rollback: restores all DDR + LIVE writes in reverse order on shutdown
 */
#ifndef ZFM_STREAM_H
#define ZFM_STREAM_H

#include <stdint.h>
#include "fenestra_native_sdk.h"

#define ZFP_MAGIC_0 'Z'
#define ZFP_MAGIC_1 'F'
#define ZFP_MAGIC_2 'P'
#define ZFP_MAGIC_3 '1'
#define ZFP_VERSION 1u

#define ZFP_KIND_CAVE 1u
#define ZFP_KIND_XIP  2u
#define ZFP_KIND_DDR  3u
#define ZFP_KIND_LIVE 4u

#define ZFP_CAVE_LO UINT64_C(0x408d3ef0)
#define ZFP_CAVE_HI UINT64_C(0x40c00000)

typedef struct {
    uint8_t  magic[4];
    uint32_t version;
    uint32_t record_count;
    uint32_t cave_count;
    uint32_t xip_count;
    uint32_t ddr_count;
    uint32_t live_count;
    uint32_t rollback_bytes;
    uint8_t  target_sha256[32];
} ZfpHeader;

typedef struct {
    uint64_t va;
    uint32_t bytes;
    uint32_t kind;
    uint8_t  orig_sha256[32];
    uint8_t  repl_sha256[32];
} ZfpRecord;

typedef struct {
    uint64_t va;
    uint32_t bytes;
    uint32_t orig_off;
    uint32_t repl_head4;
    uint32_t kind;
} ZfpRollbackSlot;

typedef struct {
    const FxNativeBootstrap *api;
    const char *card_filename;       /* 8.3 name relative to A:\FENESTRA\, e.g. "zfbridge.zfp" */
    uint32_t expected_file_bytes;
    const uint8_t *expected_sha256;  /* 32-byte whole-file SHA-256 pin */
    const uint8_t *target_sha256;    /* 32-byte Zf C3.01 identity SHA-256 */
    ZfpRollbackSlot *rb_slots;
    uint32_t rb_slots_cap;
    uint8_t *rb_bytes;
    uint32_t rb_bytes_cap;
    uint32_t skip_live_already_chained; /* if 1, allow zflut-chained Photo Menu LIVE slots */
} ZfmStreamCfg;

typedef struct {
    uint32_t err_stage;
    uint32_t err_idx;
    uint32_t err_rc;
    uint32_t cave_ok;
    uint32_t xip_ok;
    uint32_t ddr_ok;
    uint32_t live_ok;
    uint32_t skipped;
    uint32_t rb_count;
    uint32_t rb_used;
    uint32_t restored;
} ZfmStreamState;

typedef struct {
    uint32_t h[8];
    uint64_t total_len;
    uint8_t  buf[64];
    uint32_t buf_len;
} ZfmSha256;

void     zfm_sha256_init(ZfmSha256 *c);
void     zfm_sha256_update(ZfmSha256 *c, const void *data, uint32_t len);
void     zfm_sha256_final(ZfmSha256 *c, uint8_t out[32]);
void     zfm_sha256_buf(const void *data, uint32_t len, uint8_t out[32]);

FxResult zfm_stream_apply(const ZfmStreamCfg *cfg, ZfmStreamState *st);
FxResult zfm_stream_patch_ddr_word(const ZfmStreamCfg *cfg, ZfmStreamState *st,
                                   uint64_t va, uint32_t repl_word,
                                   const uint8_t orig_sha256[32]);
FxResult zfm_stream_chain_branch(const ZfmStreamCfg *cfg, ZfmStreamState *st,
                                 uint64_t va, uint64_t new_target,
                                 uint64_t fallback_slot_va);
void     zfm_stream_restore(const ZfmStreamCfg *cfg, ZfmStreamState *st);
void     zfm_dcache_clean_range(uintptr_t addr, uint32_t bytes);
void     zfm_icache_sync(void);

#endif /* ZFM_STREAM_H */
