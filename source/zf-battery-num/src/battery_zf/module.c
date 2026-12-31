#include "native_sdk.h"
#include "status_text.h"
/* Fenestra v1.0: 672-byte FxUiControl (ABI 2). Legacy 384-byte v1 controls
 * are rejected by the v1.0 core UI store. */
_Static_assert(FX_UI_CONTROL_ABI == 2u && sizeof(FxUiControl) == FX_UI_CONTROL_BYTES,
    "requires the Fenestra v1.0 672-byte FxUiControl ABI");
static FxSdkClient client;
static uint32_t ui_index,ui_pending,last_error,last_settings_error;
static uint64_t last_status=UINT64_MAX,last_diagnostic=UINT64_MAX;
static uint64_t next_event_poll;
static const uint32_t ui_ids[5]={1u,4u,5u,2u,3u};
static const char *const refresh_labels[FM_REFRESH_COUNT]={"10s","30s","1min","5min","10min"};
static void ui_text(char *d,const char *s) {BzText t={d,0};bz_text(&t,s);}
int fenestra_module_entry(const FxModuleServices *base) {
    if(!base || base->bytes!=sizeof(FxServiceModule))return 1;
    const FxServiceModule *api=(const FxServiceModule *)base;
    if(api->service_abi!=FX_SERVICE_ABI || !api->exchange)return 2;
    if(ui_pending) {
        FxServiceReply reply;FxResult r=fx_sdk_take(&client,api,&reply);
        if(r==FX_BUSY)return 0;
        if(r!=FX_OK)return 3;
        if(ui_pending==1u) {
            if(reply.result!=FX_OK)return 3;
            ++ui_index;
        } else {
            if(reply.result!=FX_OK && reply.result!=FX_EMPTY && reply.result!=FX_BUSY)return 3;
            next_event_poll=api->time_ms+100u;
            if(reply.result==FX_OK) {
                if(reply.bytes!=sizeof(FxUiEvent))return 3;
                FxUiEvent event;unsigned char *d=(unsigned char *)&event;
                for(uint32_t i=0;i<sizeof(event);++i)d[i]=reply.data[i];
                /* Drain focus/close notifications too. Leaving this queue
                 * unconsumed can block subsequent native dialog actions. */
                next_event_poll=api->time_ms;
                if(event.control==4u && event.event==FX_INPUT_ACTIVATE) {
                    fm_native_set_enabled(!fm_native_enabled());ui_index=1u;
                }
                if(event.control==5u && event.event==FX_INPUT_CHANGE && event.value<FM_REFRESH_COUNT) {
                    fm_native_set_refresh(event.value,api->time_ms);ui_index=1u;
                }
                if((event.control==2u || event.control==3u) &&
                   (event.event==FX_INPUT_ACCEPT || event.event==FX_INPUT_CANCEL))ui_index=1u;
            }
        }
        ui_pending=0;
    }
    if(fm_native_step(&client,api))return 0;
    uint64_t observation=fm_native_observation(),diagnostic=fm_native_diagnostic();
    if(ui_index==5u && (observation!=last_status || diagnostic!=last_diagnostic ||
        last_error!=fm_native_error() || last_settings_error!=fm_native_settings_error()))ui_index=1u;
    if(ui_index<5u) {
        FxUiControl c={.abi=FX_UI_CONTROL_ABI,.bytes=sizeof(c),.id=ui_ids[ui_index],
            .parent=ui_index?1u:0u,.kind=ui_index?FX_UI_DIALOG:FX_UI_PAGE,
            .flags=FX_UI_VISIBLE|FX_UI_ENABLED};
        if(!ui_index){c.flags|=FX_UI_ROOT;ui_text(c.label,"zf-battery-num");}
        else if(ui_index==1u) {
            /* A direct action avoids a modal picker for a simple toggle. */
            c.kind=FX_UI_ACTION;
            ui_text(c.label,"Display");
            ui_text(c.text,fm_native_enabled()?"ON":"OFF");
        }
        else if(ui_index==2u) {
            c.kind=FX_UI_CHOICE;c.option_count=FM_REFRESH_COUNT;c.value=fm_native_refresh();
            ui_text(c.label,"Refresh");
            for(uint32_t i=0;i<FM_REFRESH_COUNT;++i) {
                /* Fenestra v1.0 option strings are 48 bytes; these labels use at most 5. */
                const char *label=refresh_labels[i];uint32_t j=0;
                while(label[j]){c.options[i][j]=label[j];++j;}
                c.options[i][j]=0;
            }
        }
        else if(ui_index==3u) {
            ui_text(c.label,fm_native_error()?"Battery overlay: error":
                fm_native_settings_error()?"Settings: error":
                fm_native_enabled()?"Battery overlay":"Battery overlay: off");
            if(fm_native_error())bz_failure(c.text,fm_native_failed_stage(),fm_native_error(),observation);
            else if(fm_native_settings_error())ui_text(c.text,"Refresh live; settings I/O failed");
            else bz_summary(c.text,observation);
        }
        else {
            ui_text(c.label,"r10 Preview diagnostics");bz_diagnostic(c.text,diagnostic);
            last_status=observation;last_diagnostic=diagnostic;last_error=fm_native_error();
            last_settings_error=fm_native_settings_error();
        }
        if(fx_sdk_ui(&client,api,&c)!=FX_OK)return 4;
        ui_pending=1;
    } else if(api->time_ms>=next_event_poll) {
        if(fx_sdk_events(&client,api)!=FX_OK)return 4;
        ui_pending=2;
    }
    return 0;
}
