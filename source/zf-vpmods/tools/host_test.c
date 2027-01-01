/* Host unit test for zfvpmods pure policy + generated shadow_pages.h.
 * Build: clang -std=c11 -O1 -I src tools/host_test.c src/zfvp_policy.c */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "shadow_pages.h"
#include "zfvp_policy.h"
#include "zfvp_sha256.h"

static int failures = 0;
static int tests = 0;

#define CHECK(cond) do { \
    ++tests; \
    if (!(cond)) { \
        ++failures; \
        printf("FAIL line %d: %s\n", __LINE__, #cond); \
    } \
} while (0)

int main(void) {
    /* Branch classification and encoding. */
    CHECK(zfvp_branch_is_b(0x14000000u) == 1);
    CHECK(zfvp_branch_is_b(0x14157ad3u) == 1);
    CHECK(zfvp_branch_is_b(0x14177e46u) == 1);
    CHECK(zfvp_branch_is_b(0x94000000u) == 0); /* bl */
    CHECK(zfvp_branch_is_b(0x54000000u) == 0); /* b.eq */
    CHECK(zfvp_branch_is_b(0xd503201fu) == 0); /* nop */
    CHECK(zfvp_encode_b(0x403e42b4u, 0x40942e00u) == 0x14157ad3u);
    CHECK(zfvp_encode_b(0x40338ee8u, 0x40918800u) == 0x14177e46u);
    CHECK(zfvp_branch_target(0x14157ad3u, 0x403e42b4u) == 0x40942e00u);
    CHECK(zfvp_branch_target(0x14177e46u, 0x40338ee8u) == 0x40918800u);
    CHECK(zfvp_branch_target(0x14000000u, 0x403e42b4u) == 0x403e42b4u); /* b . */
    /* Forward + backward encodings round-trip. */
    CHECK(zfvp_branch_target(zfvp_encode_b(0x403e42b4u, 0x401a0288u), 0x403e42b4u) == 0x401a0288u);
    CHECK(zfvp_branch_target(zfvp_encode_b(0x40338ee8u, 0x401a0240u), 0x40338ee8u) == 0x401a0240u);
    CHECK(zfvp_branch_target(zfvp_encode_b(0x1000u, 0x0u), 0x1000u) == 0x0u);
    CHECK(zfvp_encode_b(0x1000u, 0x1002u) == 0u);            /* misaligned */
    CHECK(zfvp_encode_b(0x0u, 0x8000000u) == 0u);           /* +128 MiB out of range */
    CHECK(zfvp_encode_b(0x8000000u, 0x0u) != 0u);           /* -128 MiB is encodable */
    CHECK(zfvp_branch_target(zfvp_encode_b(0x8000000u, 0x0u), 0x8000000u) == 0x0u);
    CHECK(zfvp_encode_b(0x8000004u, 0x0u) == 0u);           /* < -128 MiB */
    CHECK(zfvp_encode_b(0x0u, 0x7fffffcu) != 0u);           /* max forward in range */
    CHECK(zfvp_branch_target(0x94000000u, 0x1000u) == 0u);  /* not b */

    /* Port-route veneer pre-check. */
    CHECK(zfvp_hook_route_present(zfvp_encode_b(0x403e42b4u, 0x401a0288u), 0x403e42b4u, 0x401a0288u) == 1);
    CHECK(zfvp_hook_route_present(zfvp_encode_b(0x403e42b4u, 0x40942e00u), 0x403e42b4u, 0x401a0288u) == 0);
    CHECK(zfvp_hook_route_present(zfvp_encode_b(0x403e42b4u, 0x401a0240u), 0x403e42b4u, 0x401a0288u) == 0);
    CHECK(zfvp_hook_route_present(0x94000000u, 0x403e42b4u, 0x401a0288u) == 0);
    CHECK(zfvp_hook_route_present(zfvp_encode_b(0x40338ee8u, 0x401a0240u), 0x40338ee8u, 0x401a0240u) == 1);
    CHECK(zfvp_hook_route_present(zfvp_encode_b(0x40338ee8u, 0x401a0288u), 0x40338ee8u, 0x401a0240u) == 0);

    /* Zero-page pre-check. */
    static uint8_t page[ZFVP_PAGE_BYTES];
    memset(page, 0, sizeof(page));
    CHECK(zfvp_page_all_zero(page, ZFVP_PAGE_BYTES) == 1);
    page[0] = 1u;
    CHECK(zfvp_page_all_zero(page, ZFVP_PAGE_BYTES) == 0);
    page[0] = 0u; page[ZFVP_PAGE_BYTES - 1u] = 0x80u;
    CHECK(zfvp_page_all_zero(page, ZFVP_PAGE_BYTES) == 0);
    page[ZFVP_PAGE_BYTES - 1u] = 0u;
    CHECK(zfvp_page_all_zero(page, ZFVP_PAGE_BYTES) == 1);
    CHECK(zfvp_page_all_zero(NULL, ZFVP_PAGE_BYTES) == 0);

    /* Route retry state machine. */
    CHECK(zfvp_route_poll_step(0u, 600u, 1) == ZFVP_ROUTE_READY);
    CHECK(zfvp_route_poll_step(0u, 600u, 0) == ZFVP_ROUTE_WAIT);
    CHECK(zfvp_route_poll_step(598u, 600u, 0) == ZFVP_ROUTE_WAIT);
    CHECK(zfvp_route_poll_step(599u, 600u, 0) == ZFVP_ROUTE_TIMEOUT);
    CHECK(zfvp_route_poll_step(0u, 1u, 0) == ZFVP_ROUTE_TIMEOUT);
    CHECK(zfvp_route_poll_step(0u, 0u, 0) == ZFVP_ROUTE_TIMEOUT);

    /* Generated tables: 11 blank pages + 2 hook pages + 5 page patches. */
    CHECK(ZFVP_SHADOW_PAGE_COUNT == 11u);
    CHECK(ZFVP_HOOK_PAGE_COUNT == 2u);
    CHECK(ZFVP_PAGE_PATCH_COUNT == 5u);
    static const uint64_t blank_va[11] = {
        0x4018e000u, 0x4018f000u, 0x40190000u, 0x40198000u, 0x40199000u, 0x4019a000u,
        0x4019b000u, 0x401e8000u, 0x401e9000u, 0x401ee000u, 0x401ef000u
    };
    for (uint32_t i = 0u; i < 11u; ++i) CHECK(zfvp_shadow_pages[i].va == blank_va[i]);
    CHECK(zfvp_hook_pages[0].page_va == 0x403e4000u);
    CHECK(zfvp_hook_pages[0].site_va == 0x403e42b4u);
    CHECK(zfvp_hook_pages[0].target_va == 0x40942e00u);
    CHECK(zfvp_hook_pages[0].opcode == 0x14157ad3u);
    CHECK((zfvp_hook_pages[0].site_va & 0xfffu) == 0x2b4u);
    CHECK(zfvp_hook_pages[1].page_va == 0x40338000u);
    CHECK(zfvp_hook_pages[1].site_va == 0x40338ee8u);
    CHECK(zfvp_hook_pages[1].target_va == 0x40918800u);
    CHECK(zfvp_hook_pages[1].opcode == 0x14177e46u);
    CHECK((zfvp_hook_pages[1].site_va & 0xfffu) == 0xee8u);
    CHECK(zfvp_encode_b(zfvp_hook_pages[0].site_va, zfvp_hook_pages[0].target_va) == zfvp_hook_pages[0].opcode);
    CHECK(zfvp_encode_b(zfvp_hook_pages[1].site_va, zfvp_hook_pages[1].target_va) == zfvp_hook_pages[1].opcode);
    CHECK(zfvp_page_patches[0].page_va == 0x40338000u && zfvp_page_patches[0].offset == 0xa1cu &&
          zfvp_page_patches[0].word == 0x1416ba79u);
    CHECK(zfvp_page_patches[1].page_va == 0x40338000u && zfvp_page_patches[1].offset == 0xaecu &&
          zfvp_page_patches[1].word == 0x1416ba85u);
    CHECK(zfvp_page_patches[2].page_va == 0x40338000u && zfvp_page_patches[2].offset == 0xf6cu &&
          zfvp_page_patches[2].word == 0x528176cbu);
    CHECK(zfvp_page_patches[3].page_va == 0x40d6f000u && zfvp_page_patches[3].offset == 0x1cu &&
          zfvp_page_patches[3].word == 0x17eef04eu);
    CHECK(zfvp_page_patches[4].page_va == 0x40d6f000u && zfvp_page_patches[4].offset == 0x1ecu &&
          zfvp_page_patches[4].word == 0x52800020u);
    CHECK(zfvp_branch_is_b(zfvp_page_patches[0].word) == 1);
    CHECK(zfvp_branch_target(zfvp_page_patches[0].word, 0x40338a1cu) == 0x408e7400u);
    CHECK(zfvp_branch_is_b(zfvp_page_patches[1].word) == 1);
    CHECK(zfvp_branch_target(zfvp_page_patches[1].word, 0x40338aecu) == 0x408e7500u);
    /* Existing pages: 0x403e4000 (hook), 0x40338000 (hook + 3 patches), 0x40d6f000 (2 patches). */
    CHECK((zfvp_page_patches[0].page_va != zfvp_hook_pages[0].page_va) &&
          (zfvp_page_patches[1].page_va != zfvp_hook_pages[0].page_va) &&
          (zfvp_page_patches[2].page_va != zfvp_hook_pages[0].page_va) &&
          (zfvp_page_patches[3].page_va != zfvp_hook_pages[0].page_va) &&
          (zfvp_page_patches[4].page_va != zfvp_hook_pages[0].page_va));
    CHECK(zfvp_page_patches[0].page_va == zfvp_hook_pages[1].page_va);
    CHECK(zfvp_page_patches[1].page_va == zfvp_hook_pages[1].page_va);
    CHECK(zfvp_page_patches[2].page_va == zfvp_hook_pages[1].page_va);
    CHECK(zfvp_page_patches[3].page_va == 0x40d6f000u && zfvp_page_patches[4].page_va == 0x40d6f000u);
    CHECK(zfvp_page_patches[0].offset != (zfvp_hook_pages[1].site_va & 0xfffu));
    CHECK(zfvp_page_patches[1].offset != (zfvp_hook_pages[1].site_va & 0xfffu));
    CHECK(zfvp_page_patches[2].offset != (zfvp_hook_pages[1].site_va & 0xfffu));
    /* Pool budget (real-HW single-root walk 2027-01-01): 11 blank + 3 existing + 54 XIP + 9 L3 tables = 77 <= 96. */
    CHECK(ZFVP_POOL_PAGES >= 77u);

    /* SHA-256 vectors (self-apply original_sha / payload_sha verification). */
    {
        static const uint8_t abc_digest[32] = {
            0xba,0x78,0x16,0xbf,0x8f,0x01,0xcf,0xea,0x41,0x41,0x40,0xde,0x5d,0xae,0x22,0x23,
            0xb0,0x03,0x61,0xa3,0x96,0x17,0x7a,0x9c,0xb4,0x10,0xff,0x61,0xf2,0x00,0x15,0xad
        };
        static const uint8_t empty_digest[32] = {
            0xe3,0xb0,0xc4,0x42,0x98,0xfc,0x1c,0x14,0x9a,0xfb,0xf4,0xc8,0x99,0x6f,0xb9,0x24,
            0x27,0xae,0x41,0xe4,0x64,0x9b,0x93,0x4c,0xa4,0x95,0x99,0x1b,0x78,0x52,0xb8,0x55
        };
        uint8_t out[32];
        zfvp_sha256 s;
        zfvp_sha256_init(&s);
        zfvp_sha256_update(&s, "abc", 3u);
        zfvp_sha256_final(&s, out);
        CHECK(memcmp(out, abc_digest, 32u) == 0);
        zfvp_sha256_init(&s);
        zfvp_sha256_final(&s, out);
        CHECK(memcmp(out, empty_digest, 32u) == 0);
        uint8_t data[200];
        for (uint32_t i = 0u; i < 200u; ++i) data[i] = (uint8_t)(i * 7u + 3u);
        uint8_t one[32], inc[32];
        zfvp_sha256_init(&s);
        zfvp_sha256_update(&s, data, 200u);
        zfvp_sha256_final(&s, one);
        zfvp_sha256_init(&s);
        zfvp_sha256_update(&s, data, 1u);
        zfvp_sha256_update(&s, data + 1u, 62u);
        zfvp_sha256_update(&s, data + 63u, 1u);
        zfvp_sha256_update(&s, data + 64u, 64u);
        zfvp_sha256_update(&s, data + 128u, 72u);
        zfvp_sha256_final(&s, inc);
        CHECK(memcmp(one, inc, 32u) == 0);
    }

    /* FNOR header / manifest entry parsing. */
    {
        uint8_t hdr[ZFVP_FNOR_HEADER_BYTES];
        zfvp_fnor_header h;
        memset(hdr, 0, sizeof(hdr));
        hdr[0] = 'F'; hdr[1] = 'N'; hdr[2] = 'O'; hdr[3] = 'R';
        hdr[4] = 2u; hdr[8] = 96u;
        hdr[16] = 0xaa;
        hdr[80] = (uint8_t)(96u + 64u + 4u); /* file_bytes */
        hdr[88] = 1u; /* entry_count */
        CHECK(zfvp_fnor_parse_header(hdr, &h) == 1);
        CHECK(h.version == 2u && h.header_bytes == 96u && h.flags == 0u);
        CHECK(h.target_sha256[0] == 0xaau && h.file_bytes == 164u && h.entry_count == 1u);
        hdr[0] = 'X';
        CHECK(zfvp_fnor_parse_header(hdr, &h) == 0);
        hdr[0] = 'F';
        hdr[4] = 3u;
        CHECK(zfvp_fnor_parse_header(hdr, &h) == 0);
        hdr[4] = 2u;
        hdr[12] = 1u; /* multi-target flag not accepted here */
        CHECK(zfvp_fnor_parse_header(hdr, &h) == 0);
        hdr[12] = 0u;
        hdr[88] = 0u;
        CHECK(zfvp_fnor_parse_header(hdr, &h) == 0);

        uint8_t eraw[ZFVP_FNOR_ENTRY_BYTES];
        zfvp_fnor_entry e;
        memset(eraw, 0, sizeof(eraw));
        eraw[0] = 0x00; eraw[1] = 0x00; eraw[2] = 0x30; /* nor_offset 0x300000 */
        eraw[8] = 0xa0; eraw[9] = 0x00;                 /* payload_offset 0xa0 */
        eraw[16] = 4u;                                  /* bytes */
        eraw[20] = ZFVP_FNOR_FLAG_HAS_ORIG_SHA;
        eraw[24] = 0x55;
        CHECK(zfvp_fnor_parse_entry(eraw, &e) == 1);
        CHECK(e.nor_offset == 0x300000u && e.payload_offset == 0xa0u && e.bytes == 4u);
        CHECK(e.flags == ZFVP_FNOR_FLAG_HAS_ORIG_SHA && e.original_sha256[0] == 0x55u);
        CHECK(zfvp_fnor_target_va(&e) == 0x40300000u);
        e.flags = ZFVP_FNOR_FLAG_HAS_ORIG_SHA | ZFVP_FNOR_FLAG_LIVE_DATA;
        e.nor_offset = 0xa028290a0u;
        CHECK(zfvp_fnor_target_va(&e) == 0xa028290a0u);
        eraw[24] = 0u;
        eraw[20] = ZFVP_FNOR_FLAG_LIVE_DATA; /* missing HAS_ORIG_SHA */
        CHECK(zfvp_fnor_parse_entry(eraw, &e) == 0);
        eraw[20] = ZFVP_FNOR_FLAG_HAS_ORIG_SHA | 4u; /* unknown flag bit */
        CHECK(zfvp_fnor_parse_entry(eraw, &e) == 0);
        eraw[20] = ZFVP_FNOR_FLAG_HAS_ORIG_SHA;
        eraw[16] = 0u;
        CHECK(zfvp_fnor_parse_entry(eraw, &e) == 0);
        eraw[16] = 1u; eraw[17] = 1u; /* 257 > 256 */
        CHECK(zfvp_fnor_parse_entry(eraw, &e) == 0);
        eraw[16] = 0u; eraw[17] = 1u; /* 256 */
        CHECK(zfvp_fnor_parse_entry(eraw, &e) == 1);
        eraw[56] = 1u; /* reserved != 0 */
        CHECK(zfvp_fnor_parse_entry(eraw, &e) == 0);
    }

    /* Cave window helper: only SOLID entries fully inside [0x408d3ef0, 0x40c00000) skip orig check. */
    CHECK(zfvp_va_in_cave(ZFVP_CAVE_LO, 1u) == 1);
    CHECK(zfvp_va_in_cave(ZFVP_CAVE_LO - 1u, 1u) == 0);
    CHECK(zfvp_va_in_cave(ZFVP_CAVE_LO - 1u, 2u) == 0);
    CHECK(zfvp_va_in_cave(ZFVP_CAVE_HI - 4u, 4u) == 1);
    CHECK(zfvp_va_in_cave(ZFVP_CAVE_HI - 4u, 5u) == 0);
    CHECK(zfvp_va_in_cave(ZFVP_CAVE_HI, 1u) == 0);
    CHECK(zfvp_va_in_cave(0x402d9ec0u, 4u) == 0);
    CHECK(zfvp_va_in_cave(0x40900100u, 256u) == 1);

    if (failures != 0) {
        printf("FAILED %d/%d\n", failures, tests);
        return 1;
    }
    printf("PASS %d tests\n", tests);
    return 0;
}
