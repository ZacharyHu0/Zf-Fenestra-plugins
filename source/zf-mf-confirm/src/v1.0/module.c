#include "native_sdk.h"
static FxSdkClient client;
static uint32_t phase,enabled=1u,caps,fault;
/* The native yellow-switch refresh is a GUI service call.  Keep it out of
 * every five-tick wakeup: the native draw callback is cached after the first
 * patch, and a bounded refresh still catches page re-entry without consuming
 * the optical worker deadline on every frame. */
static uint32_t graphics_due=1u,graphics_age;
static FmState snapshot;
/* Commit copied text only after the native UI service acknowledges it. */
static char published_text[3][FX_UI_TEXT],pending_text[FX_UI_TEXT];
static uint32_t published_valid,pending_info;
static uint64_t schedule,ticket;
enum {QUERY=1,PAGE,SWITCH,STATUS,DEBUG,SNAPSHOT,EVENTS,INPUTS,GRAPHICS,OPEN_SCHEDULE,TICKET,WAIT};
static void text(char *d,const char *s){uint32_t i=0;for(;i+1u<FX_UI_TEXT&&s[i];++i)d[i]=s[i];d[i]=0;}
static uint32_t same_text(const char *a,const char *b){for(uint32_t i=0;i<FX_UI_TEXT;++i){if(a[i]!=b[i])return 0u;if(!a[i])return 1u;}return 1u;}
static void short_hex(char *d,uint64_t n){const char h[]="0123456789abcdef";for(uint32_t i=0;i<4;++i)d[i]=h[(n>>(12-4*i))&15u];}
static void byte_hex(char *d,uint64_t n){const char h[]="0123456789abcdef";d[0]=h[(n>>4)&15u];d[1]=h[n&15u];}
static FxResult ui(const FxServiceModule *api,uint32_t id,uint32_t kind,const char *label){
 FxUiControl c={.abi=1,.bytes=sizeof(c),.id=id,.parent=id==1?0:1,.kind=kind,.flags=FX_UI_VISIBLE|FX_UI_ENABLED};
 if(id==1&&(caps&FX_UI_CAP_ROOT))c.flags|=FX_UI_ROOT;
 text(c.label,label);if(id==2)c.value=enabled;
 if(id==3)text(c.text,fault?"Error":!enabled?"Off":!snapshot.installed?"Starting":snapshot.last_direction==0u?"Active":"Pass-through");
 if(id==4){text(c.text,"G:0000 T:0000 M:0000");short_hex(c.text+2,snapshot.gate_accept);short_hex(c.text+9,snapshot.threshold_accept);short_hex(c.text+16,snapshot.migrated);}
 if(id==5){text(c.text,"L:00 M:00 D:00 A:00");byte_hex(c.text+2,snapshot.last_direction);byte_hex(c.text+7,snapshot.last_direction>>32);byte_hex(c.text+12,snapshot.last_admission);byte_hex(c.text+17,snapshot.last_admission>>8);}
 if(id>=3u && id<=5u && (published_valid&(1u<<(id-3u))) && same_text(published_text[id-3u],c.text))return FX_EMPTY;
 FxResult result=fx_sdk_ui(&client,api,&c);
 if(result==FX_OK && id>=3u && id<=5u){pending_info=id-2u;text(pending_text,c.text);}
 return result;
}
int fenestra_module_entry(const FxModuleServices *base){
 if(!base||base->bytes!=sizeof(FxServiceModule))return 1;
 const FxServiceModule *api=(const FxServiceModule *)base;
 if(fm_native_step(&client,api))return 0;
 if(fm_native_error())fault=fm_native_error();
 if(!phase){fault=fm_native_error();phase=QUERY;}
 if(client.pending){FxServiceReply r;FxResult t=fx_sdk_take(&client,api,&r);if(t==FX_BUSY)return 0;if(t!=FX_OK)return 2;if(r.result==FX_BUSY){client.pending=r.sequence;return 0;}
  if(pending_info){if(r.result==FX_OK){text(published_text[pending_info-1u],pending_text);published_valid|=1u<<(pending_info-1u);}pending_info=0u;}
  if(r.result==FX_EMPTY&&phase==EVENTS){phase=WAIT;}
  else if(r.result!=FX_OK){fault=r.result;phase=STATUS;}else switch(phase){
   case QUERY:
    if(r.bytes==sizeof(FxUiInfo)){caps=((const FxUiInfo *)r.data)->capabilities;}
    phase=OPEN_SCHEDULE;break;
   case OPEN_SCHEDULE:schedule=r.value[0];phase=PAGE;break;
   case TICKET:ticket=r.value[0];phase=EVENTS;break;
   case WAIT:
    ticket=r.value[0];
    if (!fault && graphics_age<UINT32_MAX)++graphics_age;
    phase=fault?TICKET:(graphics_due || graphics_age>=8u)?GRAPHICS:SNAPSHOT;
    break;
   case PAGE:phase=SWITCH;break;case SWITCH:phase=STATUS;break;case STATUS:phase=DEBUG;break;case DEBUG:phase=INPUTS;break;case INPUTS:phase=TICKET;break;
   case SNAPSHOT:phase=STATUS;break;
   case GRAPHICS:graphics_due=0u;graphics_age=0u;phase=SNAPSHOT;break;
   case EVENTS:if(r.bytes==sizeof(FxUiEvent)){const FxUiEvent *e=(const FxUiEvent *)r.data;if(e->control==2u&&e->event==FX_INPUT_CHANGE&&e->value<2u){enabled=e->value;fm_native_request(enabled);graphics_due=1u;phase=SWITCH;return 0;}}
    phase=EVENTS;break;
  }
 }
 FxResult r=FX_OK;
 switch(phase){
  case QUERY:r=fx_sdk_ui_query(&client,api,0);break;
  case OPEN_SCHEDULE:r=fx_sdk_open(&client,api,"core.schedule",1u);break;
  /* Capture before draining events; a notification racing EMPTY->WAIT
   * changes the ticket and prevents sleeping over the queued event. */
  case TICKET:r=fx_sdk_wait(&client,api,schedule,0u,0u);break;
  case WAIT:r=fx_sdk_wait(&client,api,schedule,ticket,5u);break;
  case PAGE:r=ui(api,1,FX_UI_PAGE,"MF confirmation Zf (research)");break;
  /* FX_UI_SWITCH is the stock yellow inline toggle. */
  case SWITCH:r=ui(api,2,FX_UI_SWITCH,"non-CPU MF detect");break;
  case STATUS:r=ui(api,3,FX_UI_ACTION,"Status");break;
  case DEBUG:r=ui(api,4,FX_UI_ACTION,"Debug");break;
  case INPUTS:r=ui(api,5,FX_UI_ACTION,"Inputs");break;
  case SNAPSHOT:r=fm_native_snapshot(&client,api,&snapshot);break;
  case GRAPHICS:r=fm_native_menu_refresh(&client,api);break;
  case EVENTS:r=fx_sdk_events(&client,api);break;
 }
 if(r==FX_EMPTY){if(phase==STATUS)phase=DEBUG;else if(phase==DEBUG)phase=INPUTS;else if(phase==INPUTS)phase=TICKET;else return 3;return 0;}
 return r==FX_OK?0:3;
}
