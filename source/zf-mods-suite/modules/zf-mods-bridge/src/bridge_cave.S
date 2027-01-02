/* SPDX-License-Identifier: GPL-3.0-only */
/* Fixed-VA (0x48140000) bridge trampoline page for zfbridge.wlm (Fenestra v1.0).
 * Connects 28-localization + 30-menus dynamically in front of Fenestra Core hooks at:
 *   - 0x40338ee8 (fx_zf_menu_text)  -> bridge chains 0x40338ee8 -> 0x40918800 -> *(u64*)0x48140100
 *   - 0x403e42b4 (fx_zf_menu_page)  -> bridge chains 0x403e42b4 -> 0x40942e00 -> *(u64*)0x48140108
 * And cleanly chains into 17-burst ONLY when zfm_sht is loaded (exact sentinel check).
 * Integer-only, zero relocations, <= 256 bytes (pointer slots live at +0x100/+0x108).
 */
    .section .text,"ax",@progbits
    .balign 4

/* +0x00 (0x48140000): fallback for 28-localization -> saved Fenestra fx_zf_menu_text */
    .global zf_br_str_fallback
zf_br_str_fallback:
    .inst 0x58000810        /* ldr x16, 0x48140100 (PC + 0x100) */
    br   x16

/* +0x08 (0x48140008): fallback for 30-menus -> saved Fenestra fx_zf_menu_page */
    .balign 4
    .global zf_br_menu_fallback
zf_br_menu_fallback:
    .inst 0x58000810        /* ldr x16, 0x48140108 (PC + 0x100) */
    br   x16

/* +0x34 (0x48140034): conditional chain 28-loc 0x40918828 -> 17-burst 0x409d8200
 * Exact first-instruction sentinel check (safe against real-HW 0xFFFFFFFF cave). */
    .balign 4
    .global zf_br_str_burst_chain
zf_br_str_burst_chain:
    movz x16, #0x8200
    movk x16, #0x409d, lsl #16
    ldr  w17, [x16]
    movz w15, #0x183f
    movk w15, #0x7140, lsl #16
    cmp  w17, w15
    b.ne zf_br_str_fallback
    br   x16

/* +0x48 (0x48140048): conditional chain 30-menus 0x408e7438 -> 17-burst 0x408d8dec
 * (caller 0x408e7434 already executed `movz x9,#0x2678`) */
    .balign 4
    .global zf_br_icon1_chain
zf_br_icon1_chain:
    movz x16, #0x8dec
    movk x16, #0x408d, lsl #16
    ldr  w17, [x16]
    movz w15, #0x0008
    movk w15, #0xb940, lsl #16
    cmp  w17, w15
    b.ne 1f
    br   x16
1:
    movz x16, #0x8a20
    movk x16, #0x4033, lsl #16
    br   x16

/* +0x68 (0x48140068): conditional chain 30-menus 0x408e7530 -> 17-burst 0x408d8eb0
 * (caller 0x408e752c already executed `movz x8,#0x2678`) */
    .balign 4
    .global zf_br_icon2_chain
zf_br_icon2_chain:
    movz x16, #0x8eb0
    movk x16, #0x408d, lsl #16
    ldr  w17, [x16]
    movz w15, #0x641f
    movk w15, #0x7129, lsl #16
    cmp  w17, w15
    b.ne 1f
    br   x16
1:
    movz x16, #0x8af0
    movk x16, #0x4033, lsl #16
    br   x16

/* Guard 28-loc 0x40918840 dynamic callback `br x9` against 0x00/0xFF unwritten cave */
    .balign 4
    .global zf_br_str_dyn_guard
zf_br_str_dyn_guard:
    lsr  x16, x9, #22
    cmp  x16, #0x102
    b.ne zf_br_str_fallback
    ldr  w17, [x9]
    lsr  w15, w17, #28
    and  w15, w15, #0xfffffffb
    cmp  w15, #1
    b.ne zf_br_str_fallback
    br   x9

/* Guard 30-menus icon1 (0x408e743c) & icon2 (0x408e7534) table lookup against 0x00/0xFF */
    .balign 4
    .global zf_br_icon1_tbl_guard
zf_br_icon1_tbl_guard:
    movz x16, #0x7440
    adr  x15, zf_br_icon1_miss
    b    zf_br_icon_tbl_check

    .balign 4
    .global zf_br_icon2_tbl_guard
zf_br_icon2_tbl_guard:
    movz x16, #0x7538
    adr  x15, zf_br_icon2_miss
zf_br_icon_tbl_check:
    add  x9, x9, w8, uxtw #4
    ldr  x17, [x9, #8]
    lsr  x17, x17, #22
    cmp  x17, #0x102
    b.ne 2f
    ldr  w17, [x9, #4]
    lsr  w17, w17, #16
    cbnz w17, 2f
    movk x16, #0x408e, lsl #16
    br   x16
2:
    br   x15

zf_br_icon1_miss:
    movz x9, #0x2678
    b    zf_br_icon1_chain

zf_br_icon2_miss:
    movz x8, #0x2678
    b    zf_br_icon2_chain
