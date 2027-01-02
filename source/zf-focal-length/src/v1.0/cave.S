/* zf-focal-length cave code (AArch64, position-fixed at CAVE_VA).
 *
 * Derived from the upstream QHXWL/zf-mods 29-focal-length cave
 * (docs/01-port-analysis.md, evidence/upstream_decode.json).
 * Differences from upstream:
 *   - the per-call "setting cell 0xa03e4e120" check is replaced by the
 *     plugin State field "enabled" (0 = behave exactly like stock);
 *   - the cached focal length lives in State "last" instead of the zf-mods
 *     global 0xa04d83810; State sits at CAVE_VA + 0x800 in the same mapped
 *     page (no pointer indirection);
 *   - diagnostic counters / helper stage are written into State;
 *   - lens class (prime vs zoom) is read directly from the stock parsed
 *     0x2870 lens buffer (the same bytes the stock lens field getter
 *     0x41067d10 returns for fields 0x1fb shortest / 0x1fc longest focal
 *     code: [0xa04706b44]==1, buffer 4 = 0xa047004b4 + ([0xa046f8500]&1)
 *     * 0x104, min = buf[0x14], max = buf[0x15]); when State.hide_prime is
 *     set and min == max != 0 the live display is suppressed (helper
 *     returns 0, stage 7).
 *
 * Register contract (stock ABI around the patch sites):
 *   A (site 0x40428af4): must preserve x8 (G = 0xa0341c9b0). May clobber
 *      x9..x15, w10..w14. Jumps to stock 0x40428af8 with w9=[x8+0x31a].
 *   B (site 0x4044335c): flags enter from "cmp w26,w10" at 0x4044334c.
 *      Must preserve x8, x9, x19..x27, w19..w27; may clobber w10..w14,x10..x15.
 *   C (site 0x4044342c): must preserve x8, x27, w19..w27; may clobber w8..w15.
 *   helper: returns w10; preserves x8, x9, w14, x15; clobbers x10..x13, w10..w13.
 *
 * Absolute stock-target branches are emitted as .inst sentinels
 * (0xB0000000 + id) and replaced with real B encodings by tools/gen_cave.py.
 */
#ifndef CAVE_VA
#define CAVE_VA 0x48300000
#endif
#define STATE_VA      (CAVE_VA + 0x800)
#define ST_SLOT_LO    (STATE_VA & 0xffff)
#define ST_SLOT_HI    ((STATE_VA >> 16) & 0xffff)

#define ST_ENABLED   0x04
#define ST_LAST      0x08
#define ST_A_CALLS   0x0c
#define ST_B_CALLS   0x10
#define ST_C_CALLS   0x14
#define ST_B_CHANGES 0x18
#define ST_STAGE     0x1c
#define ST_H_CALLS   0x20
#define ST_HIDE      0x3c
#define ST_CLASS     0x40
#define ST_MIN       0x44
#define ST_MAX       0x48

#define BR_AF8   1
#define BR_B00   2
#define BR_RET   3
#define BR_3360  4
#define BR_33DC  5
#define BR_3430  6
#define BR_3450  7

.macro B_ABS id
    .inst (0xb0000000 + \id)
.endm
.macro LOAD_STATE reg
    movz    \reg, #ST_SLOT_LO
    movk    \reg, #ST_SLOT_HI, lsl #16
.endm

    .section .text
    .balign 4

/* ---------------- A trampoline: stock 0x40428af4 ---------------------- */
A_trampoline:
    ldrb    w9, [x8, #0x31a]          /* original instruction */
    cbnz    w9, A_stock
    LOAD_STATE x11
    ldr     w12, [x11, #ST_ENABLED]
    cbz     w12, A_stock
    ldr     w14, [x11, #ST_LAST]      /* cached focal (0.1 mm) */
    cbz     w14, A_stock
    ldr     w12, [x11, #ST_A_CALLS]
    add     w12, w12, #1
    str     w12, [x11, #ST_A_CALLS]
    mov     x15, x30
    bl      fl_helper
    mov     x30, x15
    cmp     w10, w14
    b.ne    A_ret                     /* cache out of sync: draw nothing now */
    tbnz    w10, #31, A_stock         /* negative: stock path */
    mov     w8, w10
    movz    w9, #0x2710               /* 10000 = 1000.0 mm */
    cmp     w8, w9
    b.lo    A_fmt
    mov     w9, #10
    udiv    w8, w8, w9
    mul     w8, w8, w9                /* truncate to whole mm at >= 1000 mm */
A_fmt:
    B_ABS   BR_B00                    /* format with w8, draw */
A_stock:
    B_ABS   BR_AF8                    /* stock continues (w9 still 0 here) */
A_ret:
    B_ABS   BR_RET

/* ---------------- B trampoline: stock 0x4044335c ---------------------- */
B_trampoline:
    cset    w14, ne                   /* original b.ne condition */
    LOAD_STATE x11
    mov     w10, wzr
    ldr     w12, [x11, #ST_ENABLED]
    cbz     w12, B_compare
    cbnz    w22, B_compare            /* power zoom active -> 0 */
    tbz     w23, #0, B_compare        /* (w23 & 1) == 0 -> 0 */
    ldr     w12, [x11, #ST_B_CALLS]
    add     w12, w12, #1
    str     w12, [x11, #ST_B_CALLS]
    mov     x15, x30
    bl      fl_helper
    mov     x30, x15
    tbz     w10, #31, B_compare       /* w10 >= 0: keep (0 or positive) */
    cbz     w26, B_zero               /* w10 < 0: only w26!=0 && w25!=0 keeps it */
    cbnz    w25, B_compare
B_zero:
    mov     w10, wzr
B_compare:
    LOAD_STATE x11
    ldr     w12, [x11, #ST_LAST]
    cmp     w10, w12
    b.eq    B_same
    str     w10, [x11, #ST_LAST]
    ldr     w12, [x11, #ST_B_CHANGES]
    add     w12, w12, #1
    str     w12, [x11, #ST_B_CHANGES]
    B_ABS   BR_33DC                   /* changed -> redraw branch */
B_same:
    cbnz    w14, B_changed
    B_ABS   BR_3360                   /* original compare chain */
B_changed:
    B_ABS   BR_33DC

/* ---------------- C trampoline: stock 0x4044342c ---------------------- */
C_trampoline:
    LOAD_STATE x11
    ldr     w12, [x11, #ST_ENABLED]
    cbz     w12, C_stock
    ldr     w12, [x11, #ST_C_CALLS]
    add     w12, w12, #1
    str     w12, [x11, #ST_C_CALLS]
    cbnz    w22, C_stock
    ldr     w8, [x11, #ST_LAST]
    cbz     w8, C_stock
    tbnz    w8, #31, C_keep
    mov     w22, #1
C_stock:
    tbz     w23, #1, C_out
    B_ABS   BR_3430
C_keep:
    B_ABS   BR_3430
C_out:
    B_ABS   BR_3450

/* ---------------- focal length helper --------------------------------- */
/* returns w10: 0 = none, -1 = non-CPU lens protocol (stock display),
 *              >0 = focal length in 0.1 mm. Writes stage to State[ST_STAGE]. */
fl_helper:
    LOAD_STATE x11
    ldr     w12, [x11, #ST_H_CALLS]
    add     w12, w12, #1
    str     w12, [x11, #ST_H_CALLS]
    /* stage 1: view object P = [0xa033749d0] */
    movz    x11, #0x49d0
    movk    x11, #0x0337, lsl #16
    movk    x11, #0x000a, lsl #32
    ldr     x11, [x11]
    tst     x11, #7
    b.ne    HL_bad_view
    movz    x12, #0x0000
    movk    x12, #0x0200, lsl #16
    movk    x12, #0x000a, lsl #32      /* 0xa02000000 */
    cmp     x11, x12
    b.lo    HL_bad_view
    movz    x12, #0x0000
    movk    x12, #0x3fff, lsl #16
    movk    x12, #0x000a, lsl #32      /* 0xa3fff0000 */
    sub     x12, x12, #0xd8            /* 0xa3ffeff28 */
    cmp     x11, x12
    b.hi    HL_bad_view
    ldr     w12, [x11, #0x54]
    cmp     w12, #3
    b.ne    HL_bad_view
    ldr     w12, [x11, #0xd0]
    cmp     w12, #1
    b.ne    HL_bad_view
    /* stage 2: object Q = [0xa03401c20] */
    movz    x11, #0x1c20
    movk    x11, #0x0340, lsl #16
    movk    x11, #0x000a, lsl #32      /* 0xa03401c20 */
    ldr     x11, [x11]
    tst     x11, #7
    b.ne    HL_bad_q
    movz    x12, #0x0000
    movk    x12, #0x0200, lsl #16
    movk    x12, #0x000a, lsl #32
    cmp     x11, x12
    b.lo    HL_bad_q
    movz    x12, #0x0000
    movk    x12, #0x3fff, lsl #16
    movk    x12, #0x000a, lsl #32
    sub     x12, x12, #0x18            /* 0xa3ffefe8 */
    cmp     x11, x12
    b.hi    HL_bad_q
    ldr     w12, [x11]
    cmp     w12, #8
    b.ne    HL_bad_q
    ldr     w12, [x11, #8]
    sub     w12, w12, #1
    cmp     w12, #0x3f
    b.hi    HL_bad_q
    ldr     x11, [x11, #0x10]          /* R */
    tst     x11, #7
    b.ne    HL_bad_q
    movz    x13, #0x0000
    movk    x13, #0x0200, lsl #16
    movk    x13, #0x000a, lsl #32
    cmp     x11, x13
    b.lo    HL_bad_q
    movz    x13, #0x0000
    movk    x13, #0x3fff, lsl #16
    movk    x13, #0x000a, lsl #32
    sub     x13, x13, #0x200           /* 0xa3ffefe00 */
    cmp     x11, x13
    b.hi    HL_bad_q
    ldr     x11, [x11, x12, lsl #3]    /* S = R[idx] */
    tst     x11, #7
    b.ne    HL_bad_s
    movz    x13, #0x0000
    movk    x13, #0x0200, lsl #16
    movk    x13, #0x000a, lsl #32
    cmp     x11, x13
    b.lo    HL_bad_s
    movz    x13, #0x0000
    movk    x13, #0x3fff, lsl #16
    movk    x13, #0x000a, lsl #32
    sub     x13, x13, #0x60            /* 0xa3ffeffa0 */
    cmp     x11, x13
    b.hi    HL_bad_s
    ldr     w12, [x11]
    movz    w13, #0x0005
    movk    w13, #0x061d, lsl #16      /* 0x061d0005 */
    cmp     w12, w13
    b.ne    HL_bad_s
    ldr     x12, [x11, #8]
    cbnz    x12, HL_bad_s
    ldr     x12, [x11, #0x20]
    cbnz    x12, HL_bad_s
    /* lens protocol [0xa046e6d1c]: even and <= 4 -> -1 */
    movz    x11, #0x6d1c
    movk    x11, #0x046e, lsl #16
    movk    x11, #0x000a, lsl #32      /* 0xa046e6d1c */
    ldr     w11, [x11]
    cmp     w11, #4
    b.hi    HL_value
    tbnz    w11, #0, HL_value
    mov     w10, #-1
    mov     w11, #4
    b       HL_store_stage
HL_value:
    movz    x11, #0xba84
    movk    x11, #0x0297, lsl #16
    movk    x11, #0x000a, lsl #32      /* 0xa0297ba84 */
    ldr     w10, [x11]
    movz    w11, #0x8696
    movk    w11, #0x0001, lsl #16      /* 0x18696 = 99990 */
    cmp     w10, w11
    b.hi    HL_zero
    cbz     w10, HL_zero
    /* lens class: read the stock parsed 0x2870 lens buffer directly.
     * Stock lens field getter 0x41067d10(0x1fb/0x1fc) -> 0x410687e0:
     *   entry tag 2 requires mode [0xa04706b44] == 1 (Z-lens buffers);
     *   buffer 4 = [0xa046fc540 + 0x3f74] + ([0xa046f8500] & 1) * 0x104
     *   = 0xa047004b4 + flag * 0x104;
     *   field 0x1fb -> buf[0x14] (shortest), 0x1fc -> buf[0x15] (longest).
     * class 0 unknown (mode != 1 or either byte 0), 1 zoom, 2 prime. */
    movz    x11, #0x6b44
    movk    x11, #0x0470, lsl #16
    movk    x11, #0x000a, lsl #32      /* 0xa04706b44 */
    ldr     w13, [x11]
    cmp     w13, #1
    b.ne    LC_unknown
    movz    x12, #0x8500
    movk    x12, #0x046f, lsl #16
    movk    x12, #0x000a, lsl #32      /* 0xa046f8500 */
    ldr     w12, [x12]
    and     w12, w12, #1
    movz    x13, #0x04b4
    movk    x13, #0x0470, lsl #16
    movk    x13, #0x000a, lsl #32      /* 0xa047004b4 */
    add     x13, x13, x12, lsl #8      /* flag * 0x100 */
    add     x13, x13, x12, lsl #2      /* flag * 0x4 -> flag * 0x104 */
    ldrb    w11, [x13, #0x14]          /* shortest focal code (0x1fb) */
    ldrb    w12, [x13, #0x15]          /* longest focal code (0x1fc) */
    mov     w13, wzr                   /* class 0 unknown */
    cbz     w11, LC_store
    cbz     w12, LC_store
    mov     w13, #1                    /* zoom */
    cmp     w11, w12
    b.ne    LC_store
    mov     w13, #2                    /* prime */
    b       LC_store
LC_unknown:
    mov     w11, wzr
    mov     w12, wzr
    mov     w13, wzr
LC_store:
    LOAD_STATE x10
    str     w13, [x10, #ST_CLASS]
    str     w11, [x10, #ST_MIN]
    str     w12, [x10, #ST_MAX]
    ldr     w12, [x10, #ST_HIDE]
    movz    x11, #0xba84
    movk    x11, #0x0297, lsl #16
    movk    x11, #0x000a, lsl #32      /* reload focal (w10 was reused) */
    ldr     w10, [x11]
    cmp     w13, #2
    b.ne    LC_show
    cbz     w12, LC_show
    b       HL_hidden
LC_show:
    mov     w11, #6                    /* ok */
    b       HL_store_stage
HL_hidden:
    mov     w10, wzr
    mov     w11, #7                    /* prime lens hidden by request */
    b       HL_store_stage
HL_zero:
    mov     w10, wzr
    mov     w11, #5
    b       HL_store_stage
HL_bad_view:
    mov     w10, wzr
    mov     w11, #1
    b       HL_store_stage
HL_bad_q:
    mov     w10, wzr
    mov     w11, #2
    b       HL_store_stage
HL_bad_s:
    mov     w10, wzr
    mov     w11, #3
HL_store_stage:
    LOAD_STATE x12
    str     w11, [x12, #ST_STAGE]
    ret
