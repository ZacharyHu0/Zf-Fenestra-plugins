/* SPDX-License-Identifier: GPL-3.0-only
 * zf_frame_io.h - device-side DISP-UNIT1 reader via Fenestra core.machine/v1.
 *
 * Only compiled into the native module (not the host tests). Uses the
 * documented FX_S_PLATFORM / FX_BIND_OPEN/FX_BIND_CALL path to:
 *   - open core.machine once;
 *   - read the 9 proven 4-byte DISP-UNIT1 offsets (FX_MACHINE_READ);
 *   - require two identical snapshots (zf_disp_combine);
 *   - invalidate the Y and UV ranges with FX_MACHINE_INVALIDATE before the
 *     caller/worker reads pixels (addresses must be data-cache-line aligned).
 */
#ifndef ZF_FRAME_IO_H
#define ZF_FRAME_IO_H

#include "fenestra_machine.h"
#include "fenestra_native_sdk.h"
#include "zf_frame.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Returns 1 when core.machine is open and reports scalar READ + cache
 * INVALIDATE support; 0 otherwise (last error available via _last_error). */
int zf_frame_io_open(const FxNativeBootstrap *api);

/* Two register reads + stability/geometry/address validation + cache
 * invalidate. Returns ZF_DISP_OK or a negative ZF_DISP_* code. */
int zf_frame_io_sample(zf_disp_frame_view_t *out);

/* Last FxResult / internal error code (0 none). */
int zf_frame_io_last_error(void);

#ifdef __cplusplus
}
#endif

#endif /* ZF_FRAME_IO_H */
