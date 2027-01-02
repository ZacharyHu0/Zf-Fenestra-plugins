/* SPDX-License-Identifier: GPL-3.0-only
 * Shared fixed-buffer text helpers for zf-dx-fx.
 * Included by both the plugin source and the host-side unit tests so the
 * rendered Status/Diagnostics strings are tested against the real code.
 */
#ifndef DXFX_TEXT_H
#define DXFX_TEXT_H

#include <stdint.h>

static inline void dxfx_text_set(char *dst, uint32_t cap, const char *src)
{
    uint32_t i = 0u;
    if (!dst || cap == 0u)
        return;
    while (i + 1u < cap && src && src[i]) {
        dst[i] = src[i];
        ++i;
    }
    dst[i] = 0;
}

static inline void dxfx_text_append(char *dst, uint32_t cap, const char *src)
{
    uint32_t n = 0u;
    if (!dst || cap == 0u)
        return;
    while (n + 1u < cap && dst[n])
        ++n;
    if (n + 1u < cap)
        dxfx_text_set(dst + n, cap - n, src);
}

static inline void dxfx_text_u32(char *dst, uint32_t cap, uint32_t value)
{
    char tmp[12];
    uint32_t n = 0u;
    if (!dst || cap == 0u)
        return;
    if (value == 0u) {
        tmp[n++] = '0';
    } else {
        char rev[12];
        uint32_t r = 0u;
        while (value && r < 10u) {
            rev[r++] = (char)('0' + (value % 10u));
            value /= 10u;
        }
        while (r)
            tmp[n++] = rev[--r];
    }
    tmp[n] = 0;
    dxfx_text_append(dst, cap, tmp);
}

static inline void dxfx_text_hex4(char *dst, uint32_t cap, uint32_t value)
{
    static const char h[] = "0123456789abcdef";
    char tmp[5];
    tmp[0] = h[(value >> 12) & 15u];
    tmp[1] = h[(value >> 8) & 15u];
    tmp[2] = h[(value >> 4) & 15u];
    tmp[3] = h[value & 15u];
    tmp[4] = 0;
    dxfx_text_append(dst, cap, tmp);
}

static inline void dxfx_format_status(char *dst, uint32_t cap,
                                      uint32_t attr, uint32_t exempt,
                                      uint32_t mode, uint32_t area,
                                      uint32_t photo, uint32_t video)
{
    dxfx_text_set(dst, cap, "attr=");
    dxfx_text_u32(dst, cap, attr);
    dxfx_text_append(dst, cap, " ex=");
    dxfx_text_u32(dst, cap, exempt);
    dxfx_text_append(dst, cap, " m=");
    dxfx_text_u32(dst, cap, mode);
    dxfx_text_append(dst, cap, " a=");
    dxfx_text_u32(dst, cap, area);
    dxfx_text_append(dst, cap, " p=");
    dxfx_text_u32(dst, cap, photo);
    dxfx_text_append(dst, cap, " v=");
    dxfx_text_u32(dst, cap, video);
}

static inline void dxfx_format_diag(char *dst, uint32_t cap,
                                    uint32_t fixed, uint32_t area_fix,
                                    uint32_t restored, uint32_t err)
{
    dxfx_text_set(dst, cap, "fix=");
    dxfx_text_u32(dst, cap, fixed);
    dxfx_text_append(dst, cap, " afix=");
    dxfx_text_u32(dst, cap, area_fix);
    dxfx_text_append(dst, cap, " rs=");
    dxfx_text_u32(dst, cap, restored);
    dxfx_text_append(dst, cap, " err=0x");
    dxfx_text_hex4(dst, cap, err);
}

#endif
