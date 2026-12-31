#include "fenestra_sdk.h"
#include "native_policy.h"
int fm_native_step(FxSdkClient *,const FxServiceModule *);
uint32_t fm_native_error(void);
uint32_t fm_native_phase(void);
uint64_t fm_native_observation(void);
void fm_native_request(uint32_t);
FxResult fm_native_snapshot(FxSdkClient *,const FxServiceModule *,FmState *);
FxResult fm_native_menu_refresh(FxSdkClient *,const FxServiceModule *);
