/* SPDX-License-Identifier: GPL-3.0-only */
/* Fixed-VA (0x48100000) AArch64 EL1 trampoline page for zf-photo-lut.wlm (Fenestra v1.0).
 * Reads ZfStubState directly at 0x48100A00 (inside module-owned 0x48100000 RWX page,
 * zero overlap with Fenestra Core or zf-mods 30-menus at 0xa02816460):
 *   +0x0c: plugin_ready   (u32)
 *   +0x70: hits_lv_calls  (u32)
 *   +0x74: hits_mcu_calls (u32)
 *   +0x7c: hits_jpeg_calls(u32)
 *   +0x80: hits_151_calls (u32)
 *   +0x84: hits_mipu_calls(u32)
 *   +0xc0: ops.on_151_start
 *   +0xc8: ops.on_jpeg_encode
 *   +0xd8: ops.on_raw_mcu
 *   +0xe0: ops.on_str_lookup
 *   +0xe8: ops.on_mipu_before
 *   +0xf0: ops.on_mipu_after
 *
 * Also mirrors the 6 active callbacks at 0x48100800 (ZfTrampTable) for diagnostics/fast read.
 * All branches are PC-relative or register-indirect (zero relocations, <= 0x800 bytes total).
 * Strictly integer-only: zero FP/SIMD instructions, zero LL/SC instructions.
 */
    .section .text,"ax",@progbits
    .balign 4

.macro LOAD_STUB reg
    movz \reg, #0x0a00
    movk \reg, #0x4810, lsl #16
.endm

/* 1) 0x40ca39bc: replaces BL 0x40c0de2c (engine151 still start) */
    .global zf_tramp_151
    .type zf_tramp_151,%function
zf_tramp_151:
    LOAD_STUB x16
    ldr  w17, [x16, #0x80]
    add  w17, w17, #1
    str  w17, [x16, #0x80]
    ldr  w17, [x16, #0x0c]
    cbz  w17, 1f
    ldr  x16, [x16, #0xc0]      /* ops.on_151_start */
    cbz  x16, 1f
    stp  x29, x30, [sp, #-80]!
    stp  x0,  x1,  [sp, #16]
    stp  x2,  x3,  [sp, #32]
    stp  x4,  x5,  [sp, #48]
    stp  x6,  x7,  [sp, #64]
    blr  x16
    ldp  x6,  x7,  [sp, #64]
    ldp  x4,  x5,  [sp, #48]
    ldp  x2,  x3,  [sp, #32]
    ldp  x0,  x1,  [sp, #16]
    ldp  x29, x30, [sp], #80
1:
    movz x16, #0xde2c
    movk x16, #0x40c0, lsl #16
    movz x30, #0x39c0
    movk x30, #0x40ca, lsl #16
    br   x16
    .size zf_tramp_151, .-zf_tramp_151

/* 2) 0x40c9cd64: replaces BL 0x40c0d300 (engine15e2 JPEG encode config) */
    .balign 4
    .global zf_tramp_jpeg
    .type zf_tramp_jpeg,%function
zf_tramp_jpeg:
    LOAD_STUB x16
    ldr  w17, [x16, #0x7c]
    add  w17, w17, #1
    str  w17, [x16, #0x7c]
    ldr  w17, [x16, #0x0c]
    cbz  w17, 1f
    ldr  x16, [x16, #0xc8]      /* ops.on_jpeg_encode */
    cbz  x16, 1f
    stp  x29, x30, [sp, #-80]!
    stp  x0,  x1,  [sp, #16]
    stp  x2,  x3,  [sp, #32]
    stp  x4,  x5,  [sp, #48]
    stp  x6,  x7,  [sp, #64]
    mov  x0,  x1
    blr  x16
    ldp  x6,  x7,  [sp, #64]
    ldp  x4,  x5,  [sp, #48]
    ldp  x2,  x3,  [sp, #32]
    ldp  x0,  x1,  [sp, #16]
    ldp  x29, x30, [sp], #80
1:
    movz x16, #0xd300
    movk x16, #0x40c0, lsl #16
    movz x30, #0xcd68
    movk x30, #0x40c9, lsl #16
    br   x16
    .size zf_tramp_jpeg, .-zf_tramp_jpeg

/* 3) 0x40d2a7dc: replaces `stp x19, x30, [sp, #-16]!` (52B raw MCU input submission) */
    .balign 4
    .global zf_tramp_mcu
    .type zf_tramp_mcu,%function
zf_tramp_mcu:
    LOAD_STUB x16
    ldr  w17, [x16, #0x74]
    add  w17, w17, #1
    str  w17, [x16, #0x74]
    ldr  w17, [x16, #0x0c]
    cbz  w17, 2f
    ldr  x16, [x16, #0xd8]      /* ops.on_raw_mcu */
    cbz  x16, 2f
    sub  sp,  sp,  #96
    stp  x29, x30, [sp, #0]
    add  x1,  sp,  #16
    blr  x16
    adr  x30, 1f
    stp  x19, x30, [sp, #-16]!
    movz x16, #0xa7e0
    movk x16, #0x40d2, lsl #16
    br   x16
1:
    ldp  x29, x30, [sp, #0]
    add  sp,  sp,  #96
    ret
2:
    stp  x19, x30, [sp, #-16]!
    movz x16, #0xa7e0
    movk x16, #0x40d2, lsl #16
    br   x16
    .size zf_tramp_mcu, .-zf_tramp_mcu

/* 4) Callers 0x40336394 and 0x403364e4 (replaces BL 0x40338ee8, NEVER touches 0x40338ee8!) */
    .balign 4
    .global zf_tramp_str
    .type zf_tramp_str,%function
zf_tramp_str:
    mov  w8, #0x6400
    sub  w8, w1, w8
    cmp  w8, #0x400
    b.hs 1f
    LOAD_STUB x16
    ldr  w8, [x16, #0x0c]
    cbz  w8, 1f
    ldr  x16, [x16, #0xe0]      /* ops.on_str_lookup */
    cbz  x16, 1f
    br   x16
1:
    movz x16, #0x8ee8
    movk x16, #0x4033, lsl #16
    br   x16
    .size zf_tramp_str, .-zf_tramp_str

/* 5) EXPEED 7 MIPU + Z52 PNG/JPEG/LiveView/HUD-Assist veneers (slots 0..17) */
.macro MIPU_VENEER idx, tlo, thi
    .balign 4
    .global zf_tramp_mipu_\idx
    .type zf_tramp_mipu_\idx,%function
zf_tramp_mipu_\idx:
    movz x10, #\tlo
    movk x10, #\thi, lsl #16
    mov  w9, #\idx
    b    zf_tramp_mipu_common
    .size zf_tramp_mipu_\idx, .-zf_tramp_mipu_\idx
.endm

MIPU_VENEER  0, 0xd2b0, 0x4101  /* pc_lv_stage0:       0x40e574ac -> bl 0x4101d2b0 */
MIPU_VENEER  1, 0xe000, 0x4101  /* pc_still_fe_stage0: 0x40e596a0 -> bl 0x4101e000 */
MIPU_VENEER  2, 0xe000, 0x4101  /* pc_still_be_stage0: 0x40e6c20c -> bl 0x4101e000 */
MIPU_VENEER  3, 0xd73c, 0x4101  /* mipu_lv_s1:         0x40e578d4 -> bl 0x4101d73c */
MIPU_VENEER  4, 0xd980, 0x4101  /* mipu_lv_s2:         0x40e57a14 -> bl 0x4101d980 */
MIPU_VENEER  5, 0xe670, 0x4101  /* mipu_still_fe_s1:   0x40e5981c -> bl 0x4101e670 */
MIPU_VENEER  6, 0xe924, 0x4101  /* mipu_still_fe_s2:   0x40e599bc -> bl 0x4101e924 */
MIPU_VENEER  7, 0xe670, 0x4101  /* mipu_still_be_s1:   0x40e6c474 -> bl 0x4101e670 */
MIPU_VENEER  8, 0xe924, 0x4101  /* mipu_still_be_s2:   0x40e6c62c -> bl 0x4101e924 */
MIPU_VENEER  9, 0x8a1c, 0x4033  /* png_asset_get_0:    0x40335c3c -> bl 0x40338a1c */
MIPU_VENEER 10, 0x8a1c, 0x4033  /* png_asset_get_1:    0x40335dc4 -> bl 0x40338a1c */
MIPU_VENEER 11, 0xd5c0, 0x40c0  /* jpeg_kick_0:        0x40c9cd7c -> bl 0x40c0d5c0 */
MIPU_VENEER 12, 0xd5c0, 0x40c0  /* jpeg_kick_1:        0x40c9cdc4 -> bl 0x40c0d5c0 */
MIPU_VENEER 13, 0x6394, 0x402d  /* lv_disp_task_sub:   0x402bf56c -> b  0x402d6394 */
MIPU_VENEER 14, 0x9930, 0x402d  /* lv_disp_submit:     0x402d6644 -> bl 0x402d9930 */
MIPU_VENEER 15, 0x7a24, 0x4041  /* hud_assist_vis_set: 6x sites   -> bl 0x40417a24 */
MIPU_VENEER 16, 0x674c, 0x4043  /* hud_assist_commit:  0x40444bd4 -> bl 0x4043674c */
MIPU_VENEER 17, 0xd870, 0x4101  /* mipu_lv_aux:        0x40e57c10 -> bl 0x4101d870 */

    .balign 4
    .global zf_tramp_mipu_common
    .type zf_tramp_mipu_common,%function
zf_tramp_mipu_common:
    LOAD_STUB x16
    cmp  w9, #4
    b.ne 1f
    ldr  w11, [x16, #0x70]      /* hits_lv_calls (LV_S2 boot-ready signal) */
    add  w11, w11, #1
    str  w11, [x16, #0x70]
1:
    ldr  w11, [x16, #0x0c]      /* plugin_ready */
    cbnz w11, .Lactive
    br   x10

.Lactive:
    cmp  w9, #9
    b.hs 2f
    ldr  w11, [x16, #0x84]      /* hits_mipu_calls */
    add  w11, w11, #1
    str  w11, [x16, #0x84]
2:
    stp  x29, x30, [sp, #-96]!
    stp  x19, x20, [sp, #16]
    stp  x0,  x1,  [sp, #32]
    stp  x2,  x3,  [sp, #48]
    stp  x4,  x5,  [sp, #64]
    stp  x6,  x7,  [sp, #80]
    mov  w19, w9
    mov  x20, x10
    ldr  x11, [x16, #0xe8]      /* ops.on_mipu_before */
    cbz  x11, 3f
    mov  w0,  w19
    add  x1,  sp, #32
    blr  x11
    ldp  x6,  x7,  [sp, #80]
    ldp  x4,  x5,  [sp, #64]
    ldp  x2,  x3,  [sp, #48]
    ldp  x0,  x1,  [sp, #32]
3:
    blr  x20
    stp  x0,  x1,  [sp, #32]
    LOAD_STUB x16
    ldr  x11, [x16, #0xf0]      /* ops.on_mipu_after */
    cbz  x11, 4f
    mov  w0,  w19
    add  x1,  sp, #32
    blr  x11
4:
    ldp  x0,  x1,  [sp, #32]
    ldp  x19, x20, [sp, #16]
    ldp  x29, x30, [sp], #96
    ret
    .size zf_tramp_mipu_common, .-zf_tramp_mipu_common
