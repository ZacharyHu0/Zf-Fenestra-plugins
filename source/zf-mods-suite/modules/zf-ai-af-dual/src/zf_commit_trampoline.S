/* SPDX-License-Identifier: GPL-3.0-only
 * zf_commit_trampoline.S - gate installed at Zf FUN_40fbe668 (commitSubjectSelection).
 *
 * Invoked from the shadowed ROM page via movz/movk x16 / br x16. Saves the
 * incoming context pointer (x0) and LR, calls zf_bridge_commit(x0), restores
 * x0/x29/x30, executes the 4 displaced stock prologue instructions and
 * resumes the original function at 0x40FBE678 (stp x22, x21, [sp, #0x40]).
 */
.text
.p2align 2
.global zf_commit_gate
.type zf_commit_gate, %function
zf_commit_gate:
    sub sp, sp, #0x20
    stp x29, x30, [sp, #0]
    str x0, [sp, #16]
    bl zf_bridge_commit
    ldr x0, [sp, #16]
    ldp x29, x30, [sp, #0]
    add sp, sp, #0x20
    /* Displaced stock prologue of FUN_40fbe668 */
    sub sp, sp, #0x70
    stp x28, x27, [sp, #0x10]
    stp x26, x25, [sp, #0x20]
    stp x24, x23, [sp, #0x30]
    /* Resume at 0x40FBE678 */
    movz x16, #0xe678
    movk x16, #0x40fb, lsl #16
    br x16
.size zf_commit_gate, .-zf_commit_gate
