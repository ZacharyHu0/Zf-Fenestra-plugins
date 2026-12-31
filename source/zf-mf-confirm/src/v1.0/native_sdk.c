/* Existing link81 native companion transport; no new core contract. */
#include "native_sdk.h"
#include "native_policy.h"
#include "fenestra_machine.h"
#include "fenestra_mapping.h"
#include "fenestra_tasks.h"
#include "native_blob.h"
enum {ID,MEMORY,MACHINE,MAPPINGS,TRANSLATOR,TASKS,MAP_INFO,ALLOC_CODE,ALLOC_STATE,
 COPY_CODE,PATCH_STATE,COPY_STATE,CLEAN,PHYSICAL,ALIAS,MAP,ICACHE,PROBE,
 DECLARE,OPEN,SCHEDULE,PREPARE,RETRY_TICKET,RETRY_SLEEP,APPLY,VERIFY,READY};
static uint32_t phase,error,failed_phase,root,page,offset,private_roots,requested=1u,ready;
static uint64_t memory,machine,mappings,translator,tasks,code_buffer,state_buffer,native,base,state_native;
static uint64_t physical,attributes,control,observation,schedule,retry_ticket;
static uint32_t retry_attempts;
static FmState initial={.magic=FM_MAGIC};
static const char target[]="6891edd22d9a40042e4718480d29082682bbd12aea172c51f4f164b97f74fe08";
#define CODE_PAGES ((FM_CODE_BYTES+4095u)/4096u)
static void copy(void *to,const void *from,uint32_t n){uint8_t *d=to;const uint8_t *s=from;for(uint32_t i=0;i<n;++i)d[i]=s[i];}
static void fail(uint32_t e){failed_phase=phase;error=e;phase=READY;}
uint32_t fm_native_error(void){return error;}
uint32_t fm_native_phase(void){return error?failed_phase:phase;}
uint64_t fm_native_observation(void){return observation;}
void fm_native_request(uint32_t enable){if(phase==READY && ready){error=0;requested=enable?1u:2u;phase=APPLY;}}
static FxResult call(FxSdkClient *c,const FxServiceModule *a,uint64_t handle,uint64_t op){
 uint64_t args[8]={op,0,0,0,0,0,0,0};return fx_sdk_platform(c,a,FX_BIND_CALL,handle,0,0,args,sizeof(args));}
FxResult fm_native_menu_refresh(FxSdkClient *c,const FxServiceModule *a){return call(c,a,control,4u);}
FxResult fm_native_snapshot(FxSdkClient *c,const FxServiceModule *a,FmState *to){
 if(phase!=READY || error || !ready)return FX_STATE;
 return fx_sdk_memory_module(c,a,memory,state_buffer,0,to,sizeof(*to),1u);
}
static FxResult mapping(FxSdkClient *c,const FxServiceModule *a,uint32_t op,uint64_t address){
 FxMappingRootRequest r={.mapping={.address=address},.root=root};
 if(op==FX_MAPPING_MAP){r.mapping.physical=physical;r.mapping.bytes=4096u;r.mapping.attributes=(uint32_t)attributes|3u;}
 return fx_sdk_platform(c,a,FX_BIND_CALL,mappings,private_roots?(op==FX_MAPPING_MAP?FX_MAPPING_MAP_ROOT:FX_MAPPING_TRANSLATE_ROOT):op,
  0,&r,private_roots?sizeof(r):sizeof(r.mapping));}
static void next_page(void){if(++page==CODE_PAGES){page=0;++root;}phase=root<(private_roots?3u:1u)?PHYSICAL:ICACHE;}
static uint8_t digit(char c){return (uint8_t)(c<='9'?c-'0':c-'a'+10);}
static void consume(const FxServiceReply *r){
 if(phase==ALIAS && r->result==FX_IO){phase=MAP;return;}
 if(r->result!=FX_OK){fail(r->result);return;}
 switch(phase){
 case ID:for(uint32_t i=0;i<32u;++i)if(((const uint8_t *)r->value)[i]!=(uint8_t)((digit(target[2u*i])<<4)|digit(target[2u*i+1u]))){fail(FX_INTEGRITY);return;}phase=MEMORY;break;
 case MEMORY:memory=r->value[0];phase=MACHINE;break;
 case MACHINE:machine=r->value[0];phase=MAPPINGS;break;
 case MAPPINGS:mappings=r->value[0];phase=TRANSLATOR;break;
 case TRANSLATOR:translator=r->value[0];phase=TASKS;break;
 case TASKS:tasks=r->value[0];phase=MAP_INFO;break;
 case MAP_INFO:{FxMappingInfo info;if(r->bytes!=sizeof(info)){fail(FX_INTEGRITY);return;}
  copy(&info,r->data,sizeof(info));private_roots=info.private_roots?1u:0u;
  if(private_roots && !(info.operations&(1u<<FX_MAPPING_MAP_ROOT))){fail(FX_CAPABILITY);return;}phase=ALLOC_CODE;break;}
 case ALLOC_CODE:code_buffer=r->value[0];native=(r->value[1]+4095u)&~UINT64_C(4095);
  offset=(uint32_t)(native-r->value[1]);base=UINT64_C(0xc00000000);phase=ALLOC_STATE;break;
 case ALLOC_STATE:state_buffer=r->value[0];state_native=r->value[1];initial.code_base=base;phase=COPY_CODE;break;
 case COPY_CODE:phase=PATCH_STATE;break;
 case PATCH_STATE:phase=COPY_STATE;break;
 case COPY_STATE:phase=CLEAN;break;
 case CLEAN:root=page=0;phase=PHYSICAL;break;
 case PHYSICAL:physical=r->value[0];attributes=r->value[1];if(physical&4095u){fail(FX_INTEGRITY);return;}phase=ALIAS;break;
 case ALIAS:if(r->value[0]!=physical || r->value[1]!=(attributes|3u)){fail(FX_INTEGRITY);return;}next_page();break;
 case MAP:next_page();break;
 case ICACHE:phase=PROBE;break;
 case PROBE:if(r->value[0]&1u){fail(FX_STATE);return;}phase=DECLARE;break;
 case DECLARE:phase=OPEN;break;
 case OPEN:control=r->value[0];phase=SCHEDULE;break;
 case SCHEDULE:schedule=r->value[0];phase=PREPARE;break;
 /* Fenestra v1.0 loads FX_SDK_NATIVE modules in Phase A before the Nikon boot
  * barrier. The stock AF/display callback slots may not be registered yet: the
  * native install returns 11/12 until they hold their stock origins. Sleep and
  * retry for a bounded budget, then surface the original error through fail() so
  * the module page still appears with Status=Error. */
 case PREPARE:if((r->value[0]==11u || r->value[0]==12u) && retry_attempts++ < 60u){phase=RETRY_TICKET;break;}if(r->value[0]){fail((uint32_t)r->value[0]);return;}ready=1u;phase=APPLY;break;
 case RETRY_TICKET:retry_ticket=r->value[0];phase=RETRY_SLEEP;break;
 case RETRY_SLEEP:phase=PREPARE;break;
 case APPLY:if(r->value[0]){fail((uint32_t)r->value[0]);return;}phase=VERIFY;break;
 case VERIFY:observation=r->value[0];if(!(observation&(UINT64_C(4)<<32))){fail(FX_INTEGRITY);return;}phase=READY;break;
 default:fail(FX_STATE);break;
 }
}
int fm_native_step(FxSdkClient *c,const FxServiceModule *a){
 if(phase==READY)return 0;
 if(c->pending){FxServiceReply r;FxResult status=fx_sdk_take(c,a,&r);if(status==FX_BUSY)return 1;
  if(status!=FX_OK){fail(status);return 0;}if(r.result==FX_BUSY){c->pending=r.sequence;return 1;}
  consume(&r);if(phase==READY)return 0;}
 FxResult result=FX_STATE;
 switch(phase){
 case ID:result=fx_sdk_platform(c,a,FX_BIND_INFO,0,0,0,0,0);break;
 case MEMORY:result=fx_sdk_open(c,a,"core.memory",1u);break;
 case MACHINE:result=fx_sdk_open(c,a,"core.machine",1u);break;
 case MAPPINGS:result=fx_sdk_open(c,a,"rtos.mappings",1u);break;
 case TRANSLATOR:result=fx_sdk_open(c,a,"core.translation",1u);break;
 case TASKS:result=fx_sdk_open(c,a,"core.tasks",1u);break;
 case MAP_INFO:result=fx_sdk_platform(c,a,FX_BIND_CALL,mappings,FX_MAPPING_QUERY,0,0,0);break;
 case ALLOC_CODE:result=fx_sdk_memory_allocate(c,a,memory,CODE_PAGES*4096u+4095u,1u);break;
 case ALLOC_STATE:result=fx_sdk_memory_allocate(c,a,memory,sizeof(initial),1u);break;
 case COPY_CODE:result=fx_sdk_memory_module(c,a,memory,code_buffer,offset,(void *)fm_native_blob,FM_CODE_BYTES,0u);break;
 case PATCH_STATE:{struct {FxMemoryRequest r;uint64_t pointer;} patch={.r={.handle=code_buffer,.bytes=8u,.offset=offset+FM_STATE_POINTER_OFFSET},.pointer=state_native};
  result=fx_sdk_platform(c,a,FX_BIND_CALL,memory,FX_MEMORY_WRITE,0,&patch,sizeof(patch));break;}
 case COPY_STATE:result=fx_sdk_memory_module(c,a,memory,state_buffer,0,&initial,sizeof(initial),0u);break;
 case CLEAN:case ICACHE:{FxMachineRequest r={.address=phase==CLEAN?native:base,.bytes=CODE_PAGES*4096u};
  result=fx_sdk_platform(c,a,FX_BIND_CALL,machine,FX_MACHINE_INSTRUCTIONS,0,&r,sizeof(r));break;}
 case PHYSICAL:result=mapping(c,a,FX_MAPPING_TRANSLATE,native+page*4096u);break;
 case ALIAS:result=mapping(c,a,FX_MAPPING_TRANSLATE,base+page*4096u);break;
 case MAP:result=mapping(c,a,FX_MAPPING_MAP,base+page*4096u);break;
 case PROBE:result=call(c,a,translator,base);break;
 case DECLARE:{FxBindingInfo b={.kind=FX_BIND_FUNCTION,.abi=FX_CALL_U64_8,.version=1u,.flags=FX_BIND_ESCAPE,.capabilities=FX_SDK_NATIVE,.address=base+FM_CONTROL_OFFSET};
  const char name[]="mf.confirm.control";copy(b.name,name,sizeof(name));result=fx_sdk_declare(c,a,&b);break;}
 case OPEN:result=fx_sdk_open(c,a,"mf.confirm.control",1u);break;
 case SCHEDULE:result=fx_sdk_open(c,a,"core.schedule",1u);break;
 case PREPARE:result=call(c,a,control,0u);break;
 case RETRY_TICKET:result=fx_sdk_wait(c,a,schedule,0u,0u);break;
 case RETRY_SLEEP:result=fx_sdk_wait(c,a,schedule,retry_ticket,50u);break;
 case APPLY:result=call(c,a,control,requested);break;
 case VERIFY:result=call(c,a,control,3u);break;
 default:break;
 }
 if(result!=FX_OK)fail(result);
 return phase!=READY;
}
