/* SPDX-License-Identifier: GPL-3.0-only
 * zfvpmods build configuration for staged diagnostic variants.
 * Defaults = full v2 self-apply. build_plugin.py --variant regenerates this file. */
#ifndef ZFVP_TESTCFG_H
#define ZFVP_TESTCFG_H
#define ZFVP_TEST_MODE 0u            /* 0=full, 1=T1 leaf no-op, 2=T2 split no-op */
#define ZFVP_UI_VERSION "2.0.0"
#define ZFVP_TASK_DELAY_MS 300u
#define ZFVP_TEST_XIP_PAGE_COUNT 0u
static const uint64_t k_test_xip_pages[1] = { 0u };
#endif
