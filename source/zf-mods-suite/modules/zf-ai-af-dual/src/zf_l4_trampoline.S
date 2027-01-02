/* SPDX-License-Identifier: GPL-3.0-only
 * zf_l4_trampoline.S - optional B1 -> L4 post-copy gate installed at
 * Zf FUN_40e00cc0 offset 0xD2C (0x40E00D2C) via a shadowed page 0x40E00000.
 *
 * The four displaced stock instructions are:
 *   mov w2, #0x54 ; mov x0, x22 ; mov x1, x20 ; bl 0x4123d580
 * We replay them first (so the 0x54-byte memcpy still runs exactly as stock),
 * then call the C wrapper zf_bridge_l4_post_copy() (no-op unless the session
 * L4 writeback switch is active), then resume at 0x40E00D3C.
 */
.text
.p2align 2
.global zf_l4_gate
.type zf_l4_gate, %function
zf_l4_gate:
    movz w2, #0x54
    mov x0, x22
    mov x1, x20
    movz x16, #0xd580
    movk x16, #0x4123, lsl #16
    blr x16
    bl zf_bridge_l4_post_copy
    movz x16, #0x0d3c
    movk x16, #0x40e0, lsl #16
    br x16
.size zf_l4_gate, .-zf_l4_gate
