/* SPDX-License-Identifier: GPL-3.0-only
 * Fenestra v1.0 Zf port configuration for the vendored z8-extended
 * modules/ai-af translation units.
 *
 * z8-extended compiles these units for Nikon Z8 bare-metal EL1 and uses
 * #if !defined(...HOST_TEST) guards around fixed Z8 DRAM addresses, Z8 ROM
 * helper calls and Z8 ROM hook trampolines. Defining the upstream host-test
 * macros here selects the portable branches, so no Nikon Z8 address or Z8
 * trampoline is emitted into the Zf C3.01 Fenestra module.
 *
 * Z8_CONC_HOST_TEST is intentionally NOT defined (its injection hooks need
 * external host globals; the non-injected fallback is used instead).
 * Z8_BHC_HOST_TEST is set only by the scalar hd_crop wrapper: the NEON unit
 * is compiled without it, with Z8_BHC_STANDALONE_NEON, so the real NEON
 * kernels and z8_memcpy64_nc_neon are present in the module.
 */
#ifndef AIAF_PORT_CONFIG_H
#define AIAF_PORT_CONFIG_H

#define Z8_SUBJ_POLICY_HOST_TEST 1
#define Z8_SUBJ_POL_HOST_TEST 1
#define Z8_AF_B1_HOST_TEST 1
#define Z8_CV_THRESH_HOST_TEST 1
#define V71R7_HOST_TEST 1
#define Z8_ENROLL_HOST_TEST 1
#define Z8_FACEPRIO_HOST_TEST 1
#define Z8_FACENP_HOST_TEST 1
#define Z8_M1_ARM64_HOST_TEST 1
#define Z8_BHAF_HOST_TEST 1
#define Z8_AI_HUB_HOST_TEST 1

#endif /* AIAF_PORT_CONFIG_H */
