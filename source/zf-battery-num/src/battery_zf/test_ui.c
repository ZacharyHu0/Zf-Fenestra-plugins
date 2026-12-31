/* Exercise the actual module entry and SDK exchange. Native loading and
 * camera navigation are mocked; physical dialog reopening is a device test. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "module.c"
static FxServiceExchange exchange;
static FxServiceModule api={.base={.bytes=sizeof(FxServiceModule)},
    .service_abi=FX_SERVICE_ABI,.exchange=&exchange};
static FxUiControl controls[6];
static FxUiEvent queue[16];
static uint32_t queued,consumed,put_count,native_steps;
static uint32_t enabled=1u,toggle_calls;
static uint32_t refresh=FM_REFRESH_DEFAULT,refresh_calls;
static uint64_t refresh_time;
void fm_native_set_refresh(uint32_t index,uint64_t now) {
    assert(index<FM_REFRESH_COUNT);refresh=index;refresh_time=now;++refresh_calls;
}
uint32_t fm_native_refresh(void){return refresh;}
void fm_native_set_enabled(uint32_t value){enabled=!!value;++toggle_calls;}
uint32_t fm_native_enabled(void){return enabled;}
int fm_native_step(FxSdkClient *c,const FxServiceModule *a) {
    (void)a;assert(!c->pending);++native_steps;return 0;
}
uint32_t fm_native_error(void){return 0;}
uint32_t fm_native_settings_error(void){return 0;}
uint32_t fm_native_failed_stage(void){return 0;}
uint64_t fm_native_observation(void){return 63u|((uint64_t)enabled<<8)|(UINT64_C(1)<<16)|(UINT64_C(98)<<17)|(UINT64_C(1)<<24);}
uint64_t fm_native_diagnostic(void){return UINT64_C(10)|(UINT64_C(13)<<24);}
static void step(void) {
    api.time_ms+=20;
    assert(!fenestra_module_entry(&api.base));
    if(!client.pending)return;
    FxServiceRequest *q=&exchange.request;FxServiceReply *r=&exchange.reply;
    assert(q->operation==FX_S_UI);
    *r=(FxServiceReply){.sequence=q->sequence,.result=FX_OK};
    if(q->arg[0]==FX_UI_PUT) {
        FxUiControl c;assert(q->bytes==sizeof(c) && q->bytes==FX_UI_CONTROL_BYTES);memcpy(&c,q->data,sizeof(c));
        assert(c.abi==FX_UI_CONTROL_ABI);
        assert(c.id>=1 && c.id<=5 && (c.flags&(FX_UI_ENABLED|FX_UI_VISIBLE))==3);
        controls[c.id]=c;++put_count;
    } else {
        assert(q->arg[0]==FX_UI_POLL);
        if(!queued)r->result=FX_EMPTY;
        else {
            r->bytes=sizeof(FxUiEvent);memcpy(r->data,queue,sizeof(FxUiEvent));
            --queued;memmove(queue,queue+1,queued*sizeof(FxUiEvent));++consumed;
        }
    }
}
static void push(uint32_t control,uint32_t event) {
    assert(queued<16);queue[queued++]=(FxUiEvent){.control=control,.event=event};
}
int main(void) {
    for(uint32_t i=0;i<50;++i)step();
    assert(!strcmp(controls[1].label,"zf-battery-num"));
    assert(!strcmp(controls[2].text,"Hooks 6/6; battery 98; drawn yes"));
    assert(!strcmp(controls[3].text,"CB 10/0/0; R 13/0/0; VG 0000"));
    assert(controls[4].kind==FX_UI_ACTION && !strcmp(controls[4].label,"Display") && !strcmp(controls[4].text,"ON"));
    assert(controls[5].kind==FX_UI_CHOICE && controls[5].value==1u && controls[5].option_count==5u);
    assert(!strcmp(controls[5].label,"Refresh"));
    const char *labels[5]={"10s","30s","1min","5min","10min"};
    for(uint32_t i=0;i<5u;++i)assert(!strcmp(controls[5].options[i],labels[i]));
    for(uint32_t cycle=0;cycle<100;++cycle) {
        uint32_t control=2u+(cycle&1u),before=put_count;
        push(control,FX_INPUT_FOCUS);
        push(control,cycle%3u?FX_INPUT_CANCEL:FX_INPUT_ACCEPT);
        push(control,FX_INPUT_BLUR);
        for(uint32_t i=0;i<40;++i)step();
        assert(!queued && put_count>=before+2u && controls[control].kind==FX_UI_DIALOG);
    }
    assert(consumed==300 && native_steps>100);
    push(4,FX_INPUT_CANCEL);push(4,FX_INPUT_FOCUS);push(4,FX_INPUT_CHANGE);
    for(uint32_t i=0;i<40;++i)step();
    assert(enabled && !toggle_calls);
    for(uint32_t i=0;i<100;++i) {
        push(4,FX_INPUT_ACTIVATE);
        for(uint32_t j=0;j<40;++j)step();
        assert(enabled==(i&1u) && toggle_calls==i+1u && !queued);
        assert(!strcmp(controls[4].label,"Display") && !strcmp(controls[4].text,enabled?"ON":"OFF"));
        assert(!strcmp(controls[2].label,enabled?"Battery overlay":"Battery overlay: off"));
    }
    for(uint32_t i=0;i<50u;++i) {
        push(5,FX_INPUT_FOCUS);push(5,FX_INPUT_CHANGE);queue[queued-1u].value=i%5u;
        push(5,FX_INPUT_BLUR);uint64_t before=api.time_ms;
        for(uint32_t j=0;j<50u;++j)step();
        assert(refresh==i%5u && refresh_calls==i+1u && refresh_time>before && !queued);
        assert(controls[5].value==refresh && controls[5].kind==FX_UI_CHOICE && controls[5].option_count==5u);
    }
    uint32_t saved=refresh,calls=refresh_calls;
    push(5,FX_INPUT_CHANGE);queue[queued-1u].value=5u;
    push(5,FX_INPUT_CHANGE);queue[queued-1u].value=UINT32_MAX;
    push(5,FX_INPUT_CANCEL);push(5,FX_INPUT_ACCEPT);push(5,FX_INPUT_ACTIVATE);
    for(uint32_t i=0;i<60u;++i)step();
    assert(refresh==saved && refresh_calls==calls && !queued);
    puts("PASS: default 30s, five exact labels, 50 refresh changes, invalid/cancel events ignored, 100 dialog cycles and 100 visibility toggles");
}
