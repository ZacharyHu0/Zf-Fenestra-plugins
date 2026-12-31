#ifndef FM_NATIVE_SDK_H
#define FM_NATIVE_SDK_H
#include "fenestra_sdk.h"
int fm_native_step(FxSdkClient *,const FxServiceModule *);
uint32_t fm_native_error(void);
uint32_t fm_native_failed_stage(void);
uint64_t fm_native_observation(void);
uint64_t fm_native_diagnostic(void);
void fm_native_set_enabled(uint32_t enabled);
uint32_t fm_native_enabled(void);
enum { FM_REFRESH_COUNT=5u,FM_REFRESH_DEFAULT=1u };
void fm_native_set_refresh(uint32_t index,uint64_t now_ms);
uint32_t fm_native_refresh(void);
uint32_t fm_native_settings_error(void);
#endif
