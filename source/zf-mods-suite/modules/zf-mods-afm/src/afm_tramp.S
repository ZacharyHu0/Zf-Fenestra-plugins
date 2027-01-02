/* SPDX-License-Identifier: GPL-3.0-only */
/* Fixed-VA (0x48180000) trampoline page for zfm_afm.wlm (Phase 4: 33-afmodels).
 * Dispatches Stage-4 DSP & IPU model DMA loaders to PIE handlers stored at:
 *   - 0x48180100: afm_hook_dsp(dst, src, len)       [from 0x40c932f4]
 *   - 0x48180108: afm_hook_ipu(ch, dst, src, len)   [from 0x40c9be20 / 0x40c9c170]
 * Integer-only, zero relocations, <= 256 bytes.
 */
    .section .text,"ax",@progbits
    .balign 4
    .global afm_tramp_dsp
afm_tramp_dsp:
    movz x16, #0x0100
    movk x16, #0x4818, lsl #16
    ldr  x16, [x16]
    br   x16

    .balign 4
    .global afm_tramp_ipu
afm_tramp_ipu:
    movz x16, #0x0108
    movk x16, #0x4818, lsl #16
    ldr  x16, [x16]
    br   x16
