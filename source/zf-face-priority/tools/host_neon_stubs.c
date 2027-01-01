/* SPDX-License-Identifier: GPL-3.0-only
 * Host stubs for the ARM64 NEON kernel entry points referenced by the scalar
 * z8-extended units. The host tests only exercise scalar paths (use_neon=0);
 * these definitions exist only to satisfy the x86-64 link.
 */
void z8_a1a_k_dwconv3x3_neon(void) { __builtin_trap(); }
void z8_a1a_k_fc128_to_64_l2norm_neon(void) { __builtin_trap(); }
void z8_a1a_k_gdc4x4_neon(void) { __builtin_trap(); }
void z8_a1a_k_pwconv1x1_neon(void) { __builtin_trap(); }
void z8_a1a_k_stem_neon(void) { __builtin_trap(); }
void z8_bodynp_k_dwconv3x3_neon(void) { __builtin_trap(); }
void z8_bodynp_k_hpool2_fc256_to_64_l2norm_neon(void) { __builtin_trap(); }
void z8_bodynp_k_pwconv1x1_neon(void) { __builtin_trap(); }
void z8_bodynp_k_stem_neon(void) { __builtin_trap(); }
void z8_k_conv3x3_s2_c4_to_c16_neon(void) { __builtin_trap(); }
void z8_k_cosine_q7_to_q15_neon(void) { __builtin_trap(); }
void z8_k_dwconv3x3_neon(void) { __builtin_trap(); }
void z8_k_fc96_to_64_l2norm_neon(void) { __builtin_trap(); }
void z8_k_gdc4x4_neon(void) { __builtin_trap(); }
void z8_k_pwconv1x1_neon(void) { __builtin_trap(); }
void z8_land5_k_dwconv3x3_neon(void) { __builtin_trap(); }
void z8_land5_k_fc_q12_neon(void) { __builtin_trap(); }
void z8_land5_k_fc_relu_neon(void) { __builtin_trap(); }
void z8_land5_k_pwconv1x1_neon(void) { __builtin_trap(); }
void z8_land5_k_stem_neon(void) { __builtin_trap(); }
