/* SPDX-License-Identifier: GPL-3.0-only
 * Freestanding <string.h> shim for the Fenestra v1.0 native-module build.
 * The Fenestra builder links src/memory.c which exports memcpy/memset/memmove/memcmp.
 */
#ifndef FACEPRIO_COMPAT_STRING_H
#define FACEPRIO_COMPAT_STRING_H
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
void *memcpy(void *destination, const void *source, size_t bytes);
void *memmove(void *destination, const void *source, size_t bytes);
void *memset(void *destination, int value, size_t bytes);
int memcmp(const void *left, const void *right, size_t bytes);
#ifdef __cplusplus
}
#endif
#endif
