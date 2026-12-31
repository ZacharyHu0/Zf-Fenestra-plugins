#ifndef BATTERY_ZF_NATIVE_POLICY_H
#define BATTERY_ZF_NATIVE_POLICY_H
#include <stdint.h>
#include <stddef.h>
#define FM_GATES 6u
#define FM_MAGIC UINT64_C(0x5a46424154303032)
#define FM_SHADOW_PAGES 0u
typedef struct { int16_t x0,y0,x1,y1; } BzRect;
typedef struct {
    uint32_t image,saved,dimensions,reserved;
    BzRect rect;
} BzBacking;
typedef struct {
    uint64_t magic,code_base,shadow_base;
    uint64_t slots[FM_GATES],gates[FM_GATES];
    uint32_t prepared,enabled,installed,error;
    uint32_t percentage[3],valid,polls,busy[3];
    uint64_t frames[3];
    BzBacking backing[3][3];
    uint32_t callbacks[3],reason[3],capture_error;
    uint32_t preference_poison;
} FmState;
#endif
