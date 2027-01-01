/* SPDX-License-Identifier: GPL-3.0-only
 * zfvpmods - pure policy helpers shared by the Fenestra v1.0 native module and
 * the host unit test. No firmware addresses are executed here. */
#ifndef ZFVP_POLICY_H
#define ZFVP_POLICY_H
#include <stdint.h>

#define ZFVP_VERSION_STRING "2.3.0"
#define ZFVP_PAGE_BYTES 4096u
/* Real-HW page-table walk (2027-01-01, single MMU root): 11 blank + 3 existing + 54 XIP shadow
 * pages + 9 L3 split tables = 77 pages; 96 leaves 19 pages of headroom. */
#define ZFVP_POOL_PAGES 96u
#define ZFVP_HOOK_RETRY_MS 50u
#define ZFVP_HOOK_MAX_ATTEMPTS 600u
#define ZFVP_ROOT_MAX 4u

/* Fenestra v1.0 Port route veneer expected at each hook site before chaining:
 * veneer_base 0x401a0000 + route_index*24 (menu_text index 24, menu_page 27). */
typedef struct {
    uint64_t page_va;
    uint64_t site_va;
    uint64_t expected_veneer_va;
} zfvp_hook_expect;

/* Status/error codes shown on the module UI page. 0 = no error. */
enum {
    ZFVP_ERR_NONE = 0,
    ZFVP_ERR_HEADER = 1,         /* generated hook table inconsistent */
    ZFVP_ERR_POOL = 2,           /* owned shadow page pool exhausted */
    ZFVP_ERR_PA = 3,             /* AT S1E1R failed for an owned page */
    ZFVP_ERR_WALK = 4,           /* MMU walker refused or returned no leaf */
    ZFVP_ERR_SPAN = 5,           /* unsupported leaf span */
    ZFVP_ERR_PUBLISH = 6,        /* PTE CAS publish failed */
    ZFVP_ERR_ALIAS = 7,          /* split table PA alias mismatch */
    ZFVP_ERR_BLANK_NOT_ZERO = 8, /* blank page pre-check failed (detail=index) */
    ZFVP_ERR_HOOK_COPY = 9,      /* copied page lost the expected route branch */
    ZFVP_ERR_HOOK_TIMEOUT = 10,  /* Port route never appeared (detail=hook index) */
    ZFVP_ERR_PAGE_PRECHECK = 11, /* patch site != stock word (detail=patch index) */
    ZFVP_ERR_CARD_API = 12,      /* camera.card.open/read/close not resolvable */
    ZFVP_ERR_CARD_OPEN = 13,     /* open failed (detail=file index 1..3) */
    ZFVP_ERR_CARD_READ = 14,     /* read failed (detail=file index 1..3) */
    ZFVP_ERR_CARD_CLOSE = 15,    /* close returned nonzero (detail=file index) */
    ZFVP_ERR_NOR_HEADER = 16,    /* FNOR header magic/fields/target invalid */
    ZFVP_ERR_NOR_TARGET = 17,    /* FNOR target sha != Zf C3.01 identity */
    ZFVP_ERR_NOR_META = 18,      /* manifest ordering / payload offset invalid */
    ZFVP_ERR_NOR_ORIG = 19,      /* original_sha256 mismatch (detail=file<<24|index) */
    ZFVP_ERR_NOR_BODY = 20,      /* payload_sha256 mismatch (detail=file index) */
    ZFVP_ERR_WRITE = 21          /* no writable VA/PA-identity path for a patch target */
};

enum { ZFVP_STAGE_BOOT = 0, ZFVP_STAGE_BLANK, ZFVP_STAGE_HOOK_WAIT, ZFVP_STAGE_DONE,
       ZFVP_STAGE_NOR_VERIFY = 4, ZFVP_STAGE_NOR_APPLY = 5,
       ZFVP_STAGE_T1_LEAF = 6, ZFVP_STAGE_T2_SPLIT = 7,
       ZFVP_STAGE_APPLY_CAVE = 8, ZFVP_STAGE_APPLY_MAIN = 9 };

/* Runtime free-zero cave window [0x408d3ef0, 0x40c00000): stock EG bytes are all zero, but real
 * Zf RAM reads 0xFF fill + boot-varying sparse single-bit clears; fixed original_sha256 cannot be
 * stable there. SOLID entries fully inside this window skip original_sha verification. */
#define ZFVP_CAVE_LO UINT64_C(0x408d3ef0)
#define ZFVP_CAVE_HI UINT64_C(0x40c00000)

/* Fenestra FNOR v1/v2 single-target overlay file layout (see include/fenestra_nor_file.h). */
#define ZFVP_FNOR_HEADER_BYTES 96u
#define ZFVP_FNOR_ENTRY_BYTES 64u
#define ZFVP_FNOR_MAX_ENTRY_BYTES 256u
#define ZFVP_FNOR_MAX_ENTRIES 65536u
#define ZFVP_FNOR_MAX_FILE_BYTES 0x1000000u
#define ZFVP_FNOR_FLAG_HAS_ORIG_SHA 1u
#define ZFVP_FNOR_FLAG_LIVE_DATA 2u
#define ZFVP_FNOR_WINDOW_BASE UINT64_C(0x40000000)

typedef struct {
    uint32_t version, header_bytes, flags;
    uint8_t target_sha256[32];
    uint8_t payload_sha256[32];
    uint64_t file_bytes;
    uint32_t entry_count, reserved;
} zfvp_fnor_header;

typedef struct {
    uint64_t nor_offset, payload_offset;
    uint32_t bytes, flags;
    uint8_t original_sha256[32];
    uint64_t reserved;
} zfvp_fnor_entry;
enum { ZFVP_HOOK_STATE_PENDING = 0, ZFVP_HOOK_STATE_OK = 1,
       ZFVP_HOOK_STATE_TIMEOUT = 2, ZFVP_HOOK_STATE_ERROR = 3 };
enum { ZFVP_ROUTE_READY = 0, ZFVP_ROUTE_WAIT = 1, ZFVP_ROUTE_TIMEOUT = 2 };

/* A64 unconditional branch "b" (bits [31:26] == 000101), never b.cond or bl. */
int zfvp_branch_is_b(uint32_t insn);
/* Decoded target of a "b" instruction; returns 0 when insn is not "b". */
uint64_t zfvp_branch_target(uint32_t insn, uint64_t pc);
/* Encode "b target" at pc; returns 0 on misalignment or out-of-range. */
uint32_t zfvp_encode_b(uint64_t pc, uint64_t target);
/* 1 only when insn is a "b" whose decoded target equals expected_veneer_va. */
int zfvp_hook_route_present(uint32_t insn, uint64_t site_va, uint64_t expected_veneer_va);
int zfvp_page_all_zero(const uint8_t *page, uint32_t bytes);
/* Retry state machine: 0=ready, 1=wait (delay then retry), 2=timeout. */
int zfvp_route_poll_step(uint32_t attempt, uint32_t max_attempts, int present);
int zfvp_fnor_parse_header(const uint8_t *raw, zfvp_fnor_header *out);
int zfvp_fnor_parse_entry(const uint8_t *raw, zfvp_fnor_entry *out);
uint64_t zfvp_fnor_target_va(const zfvp_fnor_entry *e);
int zfvp_va_in_cave(uint64_t va, uint32_t bytes);

#endif
