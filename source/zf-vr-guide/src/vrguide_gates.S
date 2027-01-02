/* zf-vr-guide hook gates for Nikon Zf C3.01 (EG SHA-256 0b536313...89f8).
 * Each hooked function entry has its first 4 instructions (16 bytes) replaced by:
 *   ldr x16, #8 ; br x16 ; .quad gate_address
 * The gate saves x0-x18/x29/x30/NZCV, calls the C handler with a VrgFrame
 * pointer (x0), restores registers (including any handler modification), then
 * either replays the four displaced instructions and resumes at entry+16, or
 * short-circuits with x0 as the return value.
 * SPDX-License-Identifier: CC-BY-NC-SA-4.0.
 */
    .text
    .p2align 2

.macro SAVE_ALL
    stp     x29, x30, [sp, #-0x100]!
    stp     x0, x1, [sp, #0x10]
    stp     x2, x3, [sp, #0x20]
    stp     x4, x5, [sp, #0x30]
    stp     x6, x7, [sp, #0x40]
    stp     x8, x9, [sp, #0x50]
    stp     x10, x11, [sp, #0x60]
    stp     x12, x13, [sp, #0x70]
    stp     x14, x15, [sp, #0x80]
    stp     x16, x17, [sp, #0x90]
    mrs     x16, nzcv
    stp     x18, x16, [sp, #0xa0]
.endm

/* restore everything except x29,x30 (kept until after action is read) */
.macro RESTORE_REGS
    ldp     x18, x16, [sp, #0xa0]
    msr     nzcv, x16
    ldp     x16, x17, [sp, #0x90]
    ldp     x14, x15, [sp, #0x80]
    ldp     x12, x13, [sp, #0x70]
    ldp     x10, x11, [sp, #0x60]
    ldp     x8, x9, [sp, #0x50]
    ldp     x6, x7, [sp, #0x40]
    ldp     x4, x5, [sp, #0x30]
    ldp     x2, x3, [sp, #0x20]
    ldp     x0, x1, [sp, #0x10]
.endm

/* -------- 0x40e82d64: command enqueue (w0=cmd, w1=len, x2=data, x3=done) -------- */
    .globl  vrg_gate_enq
    .type   vrg_gate_enq, %function
vrg_gate_enq:
    SAVE_ALL
    add     x0, sp, #0x10
    bl      vrg_h_enq
    str     x0, [sp, #0xb0]
    RESTORE_REGS
    ldr     x16, [sp, #0xb0]
    ldp     x29, x30, [sp], #0x100
    cbnz    x16, .Lenq_skip
    /* displaced: 40e82d64 str x26,[sp,#-0x50]! ; 40e82d68 stp x25,x24 ; 40e82d6c stp x23,x22 ; 40e82d70 stp x21,x20 */
    str     x26, [sp, #-0x50]!
    stp     x25, x24, [sp, #0x10]
    stp     x23, x22, [sp, #0x20]
    stp     x21, x20, [sp, #0x30]
    movz    x16, #0x2d74
    movk    x16, #0x40e8, lsl #16
    br      x16
.Lenq_skip:
    mov     x0, x16
    ret

/* -------- 0x40e81c44: VR report history/intake (x0=152-byte reply packet) -------- */
    .globl  vrg_gate_smp
    .type   vrg_gate_smp, %function
vrg_gate_smp:
    SAVE_ALL
    add     x0, sp, #0x10
    bl      vrg_h_smp
    str     x0, [sp, #0xb0]
    RESTORE_REGS
    ldr     x16, [sp, #0xb0]
    ldp     x29, x30, [sp], #0x100
    cbnz    x16, .Lsmp_skip
    /* displaced: 40e81c44 mov x8,#0x1b8 ; 40e81c48 ldrsh w16,[x0,#0x1c] ; 40e81c4c movk x8,#0x3ca,lsl16 ; 40e81c50 ldrsh w11,[x0,#0x14] */
    movz    x8, #0x1b8
    ldrsh   w16, [x0, #0x1c]
    movk    x8, #0x3ca, lsl #16
    ldrsh   w11, [x0, #0x14]
    movz    x16, #0x1c54
    movk    x16, #0x40e8, lsl #16
    br      x16
.Lsmp_skip:
    mov     x0, x16
    ret

/* -------- 0x402dcfc0: long-exposure blank/show request handler (x0=request) -------- */
    .globl  vrg_gate_blank
    .type   vrg_gate_blank, %function
vrg_gate_blank:
    SAVE_ALL
    add     x0, sp, #0x10
    bl      vrg_h_blank
    str     x0, [sp, #0xb0]
    RESTORE_REGS
    ldr     x16, [sp, #0xb0]
    ldp     x29, x30, [sp], #0x100
    cbnz    x16, .Lblank_skip
    /* displaced: 402dcfc0 stp x21,x20,[sp,#-0x20]! ; 402dcfc4 stp x19,x30,[sp,#0x10] ;
     *            402dcfc8 mov x20,#0x4a88 ; 402dcfcc movk x20,#0x2f8,lsl16 */
    stp     x21, x20, [sp, #-0x20]!
    stp     x19, x30, [sp, #0x10]
    movz    x20, #0x4a88
    movk    x20, #0x2f8, lsl #16
    movz    x16, #0xcfd0
    movk    x16, #0x402d, lsl #16
    br      x16
.Lblank_skip:
    mov     x0, x16
    ret

/* -------- 0x402b2be0: display driver stops planes (x0=unit, w1=mask) -------- */
    .globl  vrg_gate_stop
    .type   vrg_gate_stop, %function
vrg_gate_stop:
    SAVE_ALL
    add     x0, sp, #0x10
    bl      vrg_h_stop
    str     x0, [sp, #0xb0]
    RESTORE_REGS
    ldr     x16, [sp, #0xb0]
    ldp     x29, x30, [sp], #0x100
    cbnz    x16, .Lstop_skip
    /* displaced ladder (w1 may have been masked by handler):
     * 402b2be0 tbnz w1,#0,402b2c38 ; 402b2be4 tbnz w1,#3,402b2c48 ;
     * 402b2be8 tbnz w1,#4,402b2c60 ; 402b2bec tbnz w1,#1,402b2c78 ; fallthrough 402b2bf0 */
    tbnz    w1, #0, .Lstop_t0
    tbnz    w1, #3, .Lstop_t3
    tbnz    w1, #4, .Lstop_t4
    tbnz    w1, #1, .Lstop_t1
    movz    x16, #0x2bf0
    movk    x16, #0x402b, lsl #16
    br      x16
.Lstop_t0:
    movz    x16, #0x2c38
    movk    x16, #0x402b, lsl #16
    br      x16
.Lstop_t3:
    movz    x16, #0x2c48
    movk    x16, #0x402b, lsl #16
    br      x16
.Lstop_t4:
    movz    x16, #0x2c60
    movk    x16, #0x402b, lsl #16
    br      x16
.Lstop_t1:
    movz    x16, #0x2c78
    movk    x16, #0x402b, lsl #16
    br      x16
.Lstop_skip:
    mov     x0, x16
    ret

/* -------- 0x402b2ab0: display driver starts planes (x0=unit, w1=mask, w2,w3 args) -------- */
    .globl  vrg_gate_begin
    .type   vrg_gate_begin, %function
vrg_gate_begin:
    SAVE_ALL
    add     x0, sp, #0x10
    bl      vrg_h_begin
    str     x0, [sp, #0xb0]
    RESTORE_REGS
    ldr     x16, [sp, #0xb0]
    ldp     x29, x30, [sp], #0x100
    cbnz    x16, .Lbegin_skip
    /* displaced ladder:
     * 402b2ab0 tbnz w1,#0,402b2b0c ; 402b2ab4 tbnz w1,#3,402b2b1c ;
     * 402b2ab8 tbnz w1,#4,402b2b38 ; 402b2abc tbnz w1,#1,402b2b54 ; fallthrough 402b2ac0 */
    tbnz    w1, #0, .Lbegin_t0
    tbnz    w1, #3, .Lbegin_t3
    tbnz    w1, #4, .Lbegin_t4
    tbnz    w1, #1, .Lbegin_t1
    movz    x16, #0x2ac0
    movk    x16, #0x402b, lsl #16
    br      x16
.Lbegin_t0:
    movz    x16, #0x2b0c
    movk    x16, #0x402b, lsl #16
    br      x16
.Lbegin_t3:
    movz    x16, #0x2b1c
    movk    x16, #0x402b, lsl #16
    br      x16
.Lbegin_t4:
    movz    x16, #0x2b38
    movk    x16, #0x402b, lsl #16
    br      x16
.Lbegin_t1:
    movz    x16, #0x2b54
    movk    x16, #0x402b, lsl #16
    br      x16
.Lbegin_skip:
    mov     x0, x16
    ret

/* -------- bypass helper: call the original plane-stop body without the hook -------- */
    .globl  vrg_stock_stop
    .type   vrg_stock_stop, %function
vrg_stock_stop:
    tbnz    w1, #0, .Lst_t0
    tbnz    w1, #3, .Lst_t3
    tbnz    w1, #4, .Lst_t4
    tbnz    w1, #1, .Lst_t1
    movz    x16, #0x2bf0
    movk    x16, #0x402b, lsl #16
    br      x16
.Lst_t0:
    movz    x16, #0x2c38
    movk    x16, #0x402b, lsl #16
    br      x16
.Lst_t3:
    movz    x16, #0x2c48
    movk    x16, #0x402b, lsl #16
    br      x16
.Lst_t4:
    movz    x16, #0x2c60
    movk    x16, #0x402b, lsl #16
    br      x16
.Lst_t1:
    movz    x16, #0x2c78
    movk    x16, #0x402b, lsl #16
    br      x16
    .size   vrg_stock_stop, .-vrg_stock_stop
