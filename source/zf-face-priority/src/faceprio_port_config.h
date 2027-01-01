/* SPDX-License-Identifier: GPL-3.0-only
 * Fenestra v1.0 Zf port configuration for the vendored z8-extended
 * modules/face-priority translation units.
 *
 * z8-extended compiles these units for Nikon Z8 bare-metal EL1 and uses
 * #if !defined(...HOST_TEST) guards around fixed Z8 DRAM addresses and Z8 ROM
 * helper calls. Defining the host-test macros here selects the portable
 * branches, so the vendored sources never dereference a Nikon Z8 address when
 * linked into the Zf C3.01 Fenestra module.
 */
#ifndef FACEPRIO_PORT_CONFIG_H
#define FACEPRIO_PORT_CONFIG_H
#define Z8_FACEPRIO_HOST_TEST 1
#define V71R7_HOST_TEST 1
#define Z8_FACENP_HOST_TEST 1
#endif
