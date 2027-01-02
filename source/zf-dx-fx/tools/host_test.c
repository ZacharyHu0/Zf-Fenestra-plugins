/* SPDX-License-Identifier: GPL-3.0-only
 * Host-side unit tests for zf-dx-fx pure logic and config format.
 * Build: gcc -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined  *            -I../../src host_test.c -o host_test
 */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "dxfx_logic.h"
#include "dxfx_text.h"

static void test_config(void)
{
    DxfxConfig c;
    DxfxConfig bad;
    memset(&c, 0xa5, sizeof(c));
    dxfx_config_finalize(&c, 1u, 42u);
    assert(c.magic[0] == 'D' && c.magic[1] == 'X' && c.magic[2] == 'F' && c.magic[3] == 'X');
    assert(c.version == 1u && c.bytes == 32u && c.enabled == 1u && c.seq == 42u);
    assert(dxfx_config_valid(&c));

    bad = c; bad.enabled = 0u; bad.crc32 = dxfx_crc32(&bad, 16u);
    assert(dxfx_config_valid(&bad));
    bad.crc32 ^= 1u; assert(!dxfx_config_valid(&bad));
    bad = c; bad.magic[3] = 'Y'; bad.crc32 = dxfx_crc32(&bad, 16u); assert(!dxfx_config_valid(&bad));
    bad = c; bad.enabled = 2u; bad.crc32 = dxfx_crc32(&bad, 16u); assert(!dxfx_config_valid(&bad));
    bad = c; bad.bytes = 31u; bad.crc32 = dxfx_crc32(&bad, 16u); assert(!dxfx_config_valid(&bad));
    bad = c; bad.version = 2u; bad.crc32 = dxfx_crc32(&bad, 16u); assert(!dxfx_config_valid(&bad));
}

static void test_gate_sequence(void)
{
    uint32_t ov = 0u;
    /* Off, DX attached, stock exemption 0: no action stock path. */
    assert(dxfx_gate_decision(0u, 1u, 0u, ov) == DXFX_STEP_NONE);
    /* On, DX attached, exemption 0: force exemption to 1. */
    uint32_t step = dxfx_gate_decision(1u, 1u, 0u, ov);
    assert(step == DXFX_STEP_FORCE_EXEMPT);
    ov = dxfx_gate_next_overridden(1u, step, ov); assert(ov == 1u);
    /* After write, getter reads 1: stable, no repeated write. */
    assert(dxfx_gate_decision(1u, 1u, 1u, ov) == DXFX_STEP_NONE);
    assert(dxfx_gate_next_overridden(1u, DXFX_STEP_NONE, ov) == 1u);
    /* Camera overwrites exemption back to 0: force again. */
    step = dxfx_gate_decision(1u, 1u, 0u, ov);
    assert(step == DXFX_STEP_FORCE_EXEMPT);
    /* DX attribute values 2/3 also count as DX. */
    assert(dxfx_gate_decision(1u, 2u, 0u, ov) == DXFX_STEP_FORCE_EXEMPT);
    assert(dxfx_gate_decision(1u, 3u, 0u, ov) == DXFX_STEP_FORCE_EXEMPT);
    /* v2 pre-emptively forces exemption=1 while enabled (even attr==0). */
    assert(dxfx_gate_decision(1u, 0u, 1u, ov) == DXFX_STEP_NONE);
    assert(dxfx_gate_decision(1u, 0u, 0u, ov) == DXFX_STEP_FORCE_EXEMPT);
    /* Already exempt DX lens: nothing. */
    assert(dxfx_gate_decision(1u, 1u, 1u, ov) == DXFX_STEP_NONE);
    /* Disable while DX + exemption 1 + overridden: restore stock 0. */
    step = dxfx_gate_decision(0u, 1u, 1u, ov);
    assert(step == DXFX_STEP_RESTORE_EXEMPT);
    ov = dxfx_gate_next_overridden(0u, step, ov); assert(ov == 0u);
    /* Disable while FX lens or already 0: no write. */
    assert(dxfx_gate_decision(0u, 0u, 1u, 1u) == DXFX_STEP_NONE);
    assert(dxfx_gate_decision(0u, 1u, 0u, 1u) == DXFX_STEP_NONE);
    assert(dxfx_gate_next_overridden(0u, DXFX_STEP_NONE, ov) == 0u);
}

static void test_area_override(void)
{
    assert(dxfx_area_fx_value(0u) == 0u && dxfx_area_dx_value(0u) == 1u);
    assert(dxfx_area_fx_value(1u) == 4u && dxfx_area_dx_value(1u) == 5u);
    assert(dxfx_area_should_fix(1u, 1u, 0u, 1u) == 1u);
    assert(dxfx_area_should_fix(1u, 1u, 0u, 0u) == 0u);
    assert(dxfx_area_should_fix(1u, 1u, 1u, 5u) == 1u);
    assert(dxfx_area_should_fix(1u, 1u, 1u, 4u) == 0u);
    assert(dxfx_area_should_fix(0u, 1u, 0u, 1u) == 0u);
    assert(dxfx_area_should_fix(1u, 0u, 0u, 1u) == 0u);
    assert(dxfx_area_should_fix(1u, 1u, 2u, 1u) == 0u);
}

static void test_text_format(void)
{
    char status[128], diag[128];

    dxfx_format_status(status, (uint32_t)sizeof(status), 1u, 1u, 0u, 0u, 1u, 4u);
    assert(strcmp(status, "attr=1 ex=1 m=0 a=0 p=1 v=4") == 0);

    dxfx_format_status(status, (uint32_t)sizeof(status), 2u, 1u, 1u, 4u, 8u, 5u);
    assert(strcmp(status, "attr=2 ex=1 m=1 a=4 p=8 v=5") == 0);

    dxfx_format_diag(diag, (uint32_t)sizeof(diag), 0u, 0u, 0u, 0u);
    assert(strcmp(diag, "fix=0 afix=0 rs=0 err=0x0000") == 0);

    dxfx_format_diag(diag, (uint32_t)sizeof(diag), 3u, 12u, 4u, 0x31u);
    assert(strcmp(diag, "fix=3 afix=12 rs=4 err=0x0031") == 0);

    /* Truncation must stay within cap and remain NUL-terminated. */
    dxfx_format_status(status, 16u, 1u, 1u, 0u, 0u, 1u, 4u);
    assert(strlen(status) == 15u && strncmp(status, "attr=1 ex=1 m=0", 15u) == 0);
    dxfx_format_diag(diag, 8u, 1u, 2u, 3u, 0x21u);
    assert(strlen(diag) == 7u && strncmp(diag, "fix=1 a", 7u) == 0);
}

int main(void)
{
    test_config();
    test_gate_sequence();
    test_area_override();
    test_text_format();
    printf("host_test PASS: config, gate sequence, area override, text format\n");
    return 0;
}
