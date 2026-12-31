#include "native_sdk.h"
#include "fenestra_hooks.h"
#include "fenestra_machine.h"
#include "fenestra_mapping.h"
#include "native_policy.h"
#include "native_blob.h"
enum { ID,MEMORY,MACHINE,MAPPINGS,TRANSLATOR,MAP_INFO,ALLOC_CODE,ALLOC_STATE,
 COPY_CODE,PATCH_STATE,COPY_STATE,CLEAN,PHYSICAL,ALIAS,MAP,ICACHE,PROBE,
 DECLARE_CONTROL,OPEN_CONTROL,PREPARE,DECLARE_DISPATCH,OPEN_DISPATCH,
 DECLARE_SLOTS,OPEN_SLOTS,READ_SLOTS,HOOK_OPEN,HOOK_BEGIN,HOOK_APPEND,HOOK_COMMIT,
 APPLY,VERIFY,POLL,ATTACH,READY,DIAGNOSTICS,LOAD_SETTINGS,SAVE_SETTINGS };
static uint32_t stage,failed_stage,error,mode=1u,requested_mode,private_roots,ready;
/* mode 0 enables the overlay; mode 1 hides it. Keep the desired mode
 * separate from the in-flight request and the last acknowledged mode. */
static uint32_t desired_mode;
static uint32_t root,page,code_offset,hook_index,uploaded;
static uint64_t memory,machine,mappings,translator,code_buffer,state_buffer,code_native,state_native;
static uint64_t code_base,physical,attributes,control,dispatch,slots,hook,expected[FM_GATES];
static uint64_t observation,diagnostic,next_poll,next_attach;
static uint32_t refresh_index=FM_REFRESH_DEFAULT;
static uint32_t settings_dirty,settings_error,saving_index;
static const uint32_t refresh_ms[FM_REFRESH_COUNT]={10000u,30000u,60000u,300000u,600000u};
static FmState initial={.magic=FM_MAGIC};
/* Fenestra v1.0 keeps the 32-step ABI-1 upload (FxHookProgramV1) and
 * up-converts it to the 128-step internal layout in core.hooks. */
static FxHookProgramV1 program;
static const uint8_t target[32]={0x68,0x91,0xed,0xd2,0x2d,0x9a,0x40,0x04,0x2e,0x47,0x18,0x48,0x0d,0x29,0x08,0x26,
 0x82,0xbb,0xd1,0x2a,0xea,0x17,0x2c,0x51,0xf4,0xf1,0x64,0xb9,0x7f,0x74,0xfe,0x08};
#define CODE_PAGES ((FM_CODE_BYTES+4095u)/4096u)
static void copy(void *d,const void *s,uint32_t n) {uint8_t *x=d;const uint8_t *y=s;for(uint32_t i=0;i<n;++i)x[i]=y[i];}
static void text(char *d,const char *s,uint32_t n) {uint32_t i=0;for(;i+1u<n && s[i];++i)d[i]=s[i];d[i]=0;}
static int equal(const void *a,const void *b,uint32_t n) {const uint8_t *x=a,*y=b;uint32_t v=0;for(uint32_t i=0;i<n;++i)v|=(uint32_t)(x[i]^y[i]);return !v;}
static void fail(uint32_t value) {failed_stage=stage;error=value;stage=READY;}
uint32_t fm_native_error(void) {return error;}
uint32_t fm_native_failed_stage(void) {return failed_stage;}
uint64_t fm_native_observation(void) {return observation;}
uint64_t fm_native_diagnostic(void) {return diagnostic;}
void fm_native_set_enabled(uint32_t enabled) {desired_mode=enabled?0u:1u;}
uint32_t fm_native_enabled(void) {return !desired_mode;}
void fm_native_set_refresh(uint32_t index,uint64_t now_ms) {
    if(index>=FM_REFRESH_COUNT)return;
    refresh_index=index;next_poll=now_ms+refresh_ms[index];
    settings_dirty=1u;
}
uint32_t fm_native_refresh(void) {return refresh_index;}
uint32_t fm_native_settings_error(void) {return settings_error;}
static FxResult native_call(FxSdkClient *client,const FxServiceModule *api,uint64_t handle,uint64_t arg) {
    const uint64_t args[8]={arg,0,0,0,0,0,0,0};return fx_sdk_platform(client,api,FX_BIND_CALL,handle,0,0,args,sizeof(args));
}
static FxResult declare(FxSdkClient *client,const FxServiceModule *api,const char *name,uint64_t address,uint32_t bytes) {
    FxBindingInfo info={0};text(info.name,name,sizeof(info.name));info.kind=bytes?FX_BIND_TABLE:FX_BIND_FUNCTION;
    info.abi=bytes?FX_CALL_BYTES:FX_CALL_U64_8;info.version=1u;info.flags=bytes?FX_BIND_READ|FX_BIND_WRITE:FX_BIND_ESCAPE;
    info.capabilities=FX_SDK_NATIVE;info.address=address;info.bytes=bytes;return fx_sdk_declare(client,api,&info);
}
static FxResult map_request(FxSdkClient *client,const FxServiceModule *api,uint32_t op,uint64_t address) {
    FxMappingRootRequest r={.mapping={.address=address},.root=root};
    if(op==FX_MAPPING_MAP) {r.mapping.physical=physical;r.mapping.bytes=4096u;r.mapping.attributes=(uint32_t)attributes|3u;}
    if(private_roots)return fx_sdk_platform(client,api,FX_BIND_CALL,mappings,op==FX_MAPPING_MAP?FX_MAPPING_MAP_ROOT:FX_MAPPING_TRANSLATE_ROOT,0,&r,sizeof(r));
    return fx_sdk_platform(client,api,FX_BIND_CALL,mappings,op,0,&r.mapping,sizeof(r.mapping));
}
static void next_mapping(void) {
    ++page;if(page==CODE_PAGES){page=0u;++root;}
    stage=root<(private_roots?3u:1u)?PHYSICAL:ICACHE;
}
static void make_program(void) {
    FxHookProgramV1 empty={0};program=empty;program.abi=1u;program.bytes=sizeof(program);program.table=slots;
    program.offset=8u*hook_index;program.expected=expected[hook_index];program.before_count=3u;
    program.before[0]=(FxHookInstruction){FX_VM_CONSTANT,7u,0u,0u,hook_index};
    program.before[1]=(FxHookInstruction){FX_VM_CALL,8u,0u,0u,dispatch};
    program.before[2]=(FxHookInstruction){FX_VM_RETURN,0u,0u,0u,0u};uploaded=0u;
}
static void consume(const FxServiceReply *r) {
    if(stage==LOAD_SETTINGS || stage==SAVE_SETTINGS) {
        uint64_t value=r->value[0];
        settings_error=r->result!=FX_OK?(uint32_t)r->result:
            (uint32_t)(value>>32)?(uint32_t)(value>>32):value>FM_REFRESH_COUNT?FX_INTEGRITY:0u;
        if(stage==LOAD_SETTINGS) {
            if(!settings_error && value && !settings_dirty)refresh_index=(uint32_t)value-1u;
            stage=DECLARE_DISPATCH;
        } else {
            if(!settings_error && value!=saving_index+1u)settings_error=FX_INTEGRITY;
            stage=READY;
        }
        return;
    }
    if(stage==ALIAS) {
        if(r->result==FX_OK) {
            if(r->value[0]!=physical || r->value[1]!=(attributes|3u)){fail(FX_INTEGRITY);return;}
            next_mapping();return;
        }
        if(r->result==FX_IO){stage=MAP;return;}
    }
    if(r->result!=FX_OK){fail(r->result);return;}
    switch(stage) {
    case ID:if(!equal(r->value,target,32u)){fail(FX_INTEGRITY);return;}stage=MEMORY;break;
    case MEMORY:memory=r->value[0];stage=MACHINE;break;
    case MACHINE:machine=r->value[0];stage=MAPPINGS;break;
    case MAPPINGS:mappings=r->value[0];stage=TRANSLATOR;break;
    case TRANSLATOR:translator=r->value[0];stage=MAP_INFO;break;
    case MAP_INFO: {
        FxMappingInfo info;if(r->bytes!=sizeof(info)){fail(FX_INTEGRITY);return;}
        copy(&info,r->data,sizeof(info));private_roots=info.private_roots?1u:0u;
        if(private_roots && !(info.operations&(1u<<FX_MAPPING_MAP_ROOT))){fail(FX_CAPABILITY);return;}
        stage=ALLOC_CODE;break;
    }
    case ALLOC_CODE:
        code_buffer=r->value[0];code_native=(r->value[1]+4095u)&~UINT64_C(4095);
        code_offset=(uint32_t)(code_native-r->value[1]);code_base=UINT64_C(0xc00000000)+(code_native&UINT64_C(0x0ffff000));
        stage=ALLOC_STATE;break;
    case ALLOC_STATE:
        state_buffer=r->value[0];state_native=r->value[1];initial.code_base=code_base;
        initial.shadow_base=(state_native+sizeof(initial)+4095u)&~UINT64_C(4095);
        stage=COPY_CODE;break;
    case COPY_CODE:stage=PATCH_STATE;break;
    case PATCH_STATE:stage=COPY_STATE;break;
    case COPY_STATE:stage=CLEAN;break;
    case CLEAN:root=0u;page=0u;stage=PHYSICAL;break;
    case PHYSICAL:physical=r->value[0];attributes=r->value[1];if(physical&4095u){fail(FX_INTEGRITY);return;}stage=ALIAS;break;
    case MAP:next_mapping();break;
    case ICACHE:stage=PROBE;break;
    case PROBE:if(r->value[0]&1u){fail(FX_STATE);return;}stage=DECLARE_CONTROL;break;
    case DECLARE_CONTROL:stage=OPEN_CONTROL;break;
    case OPEN_CONTROL:control=r->value[0];stage=PREPARE;break;
    case PREPARE:if(r->value[0]){fail((uint32_t)r->value[0]);return;}stage=LOAD_SETTINGS;break;
    case DECLARE_DISPATCH:stage=OPEN_DISPATCH;break;
    case OPEN_DISPATCH:dispatch=r->value[0];stage=DECLARE_SLOTS;break;
    case DECLARE_SLOTS:stage=OPEN_SLOTS;break;
    case OPEN_SLOTS:slots=r->value[0];stage=READ_SLOTS;break;
    case READ_SLOTS:
        if(r->bytes!=sizeof(expected)){fail(FX_INTEGRITY);return;}copy(expected,r->data,sizeof(expected));hook_index=0u;stage=HOOK_OPEN;break;
    case HOOK_OPEN:hook=r->value[0];make_program();stage=HOOK_BEGIN;break;
    case HOOK_BEGIN:stage=HOOK_APPEND;break;
    case HOOK_APPEND: {
        uint32_t left=(uint32_t)sizeof(program)-uploaded;uploaded+=left>FX_SERVICE_BYTES?FX_SERVICE_BYTES:left;
        if(uploaded==sizeof(program))stage=HOOK_COMMIT;
        break;
    }
    case HOOK_COMMIT:++hook_index;if(hook_index<FM_GATES)stage=HOOK_OPEN;else {requested_mode=desired_mode;stage=APPLY;}break;
    case APPLY:if(r->value[0]){fail((uint32_t)r->value[0]);return;}stage=VERIFY;break;
    case VERIFY: {
        observation=r->value[0];
        if(observation>>32){fail((uint32_t)(observation>>32));return;}
        mode=requested_mode;ready=1u;error=0u;stage=DIAGNOSTICS;break;
    }
    case DIAGNOSTICS:diagnostic=r->value[0];stage=READY;break;
    case POLL:if(r->value[0]){fail((uint32_t)r->value[0]);return;}stage=ATTACH;break;
    case ATTACH:if(r->value[0]){fail((uint32_t)r->value[0]);return;}stage=VERIFY;break;
    default:fail(FX_STATE);break;
    }
}
int fm_native_step(FxSdkClient *client,const FxServiceModule *api) {
    if(stage==READY) {
        if(!ready || error)return 0;
        if(mode!=desired_mode) {requested_mode=desired_mode;stage=APPLY;}
        else if(settings_dirty) {saving_index=refresh_index;settings_dirty=0u;stage=SAVE_SETTINGS;}
        else if(api->time_ms>=next_poll) {next_poll=api->time_ms+refresh_ms[refresh_index];stage=POLL;}
        else if(api->time_ms>=next_attach) {next_attach=api->time_ms+1000u;stage=ATTACH;}
        else return 0;
    }
    if(client->pending) {
        FxServiceReply reply;FxResult result=fx_sdk_take(client,api,&reply);
        if(result==FX_BUSY)return 1;
        if(result!=FX_OK){fail(result);return 0;}
        if(reply.result==FX_BUSY)return 1;
        consume(&reply);if(stage==READY)return 0;
    }
    FxResult result=FX_STATE;
    switch(stage) {
    case ID:result=fx_sdk_platform(client,api,FX_BIND_INFO,0,0,0,0,0);break;
    case MEMORY:result=fx_sdk_open(client,api,"core.memory",1u);break;
    case MACHINE:result=fx_sdk_open(client,api,"core.machine",1u);break;
    case MAPPINGS:result=fx_sdk_open(client,api,"rtos.mappings",1u);break;
    case TRANSLATOR:result=fx_sdk_open(client,api,"core.translation",1u);break;
    case MAP_INFO:result=fx_sdk_platform(client,api,FX_BIND_CALL,mappings,FX_MAPPING_QUERY,0,0,0);break;
    case ALLOC_CODE:result=fx_sdk_memory_allocate(client,api,memory,CODE_PAGES*4096u+4095u,1u);break;
    case ALLOC_STATE:result=fx_sdk_memory_allocate(client,api,memory,sizeof(initial)+FM_SHADOW_PAGES*4096u+4095u,1u);break;
    case COPY_CODE:result=fx_sdk_memory_module(client,api,memory,code_buffer,code_offset,(void *)fm_native_blob,FM_CODE_BYTES,0u);break;
    case PATCH_STATE: {
        struct {FxMemoryRequest request;uint64_t pointer;} patch={.request={.handle=code_buffer,.bytes=8u,.offset=code_offset+FM_STATE_POINTER_OFFSET},.pointer=state_native};
        result=fx_sdk_platform(client,api,FX_BIND_CALL,memory,FX_MEMORY_WRITE,0,&patch,sizeof(patch));break;
    }
    case COPY_STATE:result=fx_sdk_memory_module(client,api,memory,state_buffer,0u,&initial,sizeof(initial),0u);break;
    case CLEAN:case ICACHE: {
        FxMachineRequest r={.address=stage==CLEAN?code_native:code_base,.bytes=CODE_PAGES*4096u};
        result=fx_sdk_platform(client,api,FX_BIND_CALL,machine,FX_MACHINE_INSTRUCTIONS,0,&r,sizeof(r));break;
    }
    case PHYSICAL:result=map_request(client,api,FX_MAPPING_TRANSLATE,code_native+page*4096u);break;
    case ALIAS:result=map_request(client,api,FX_MAPPING_TRANSLATE,code_base+page*4096u);break;
    case MAP:result=map_request(client,api,FX_MAPPING_MAP,code_base+page*4096u);break;
    case PROBE:result=native_call(client,api,translator,code_base);break;
    case DECLARE_CONTROL:result=declare(client,api,"bz.control",code_base+FM_CONTROL_OFFSET,0);break;
    case OPEN_CONTROL:result=fx_sdk_open(client,api,"bz.control",1u);break;
    case PREPARE:result=native_call(client,api,control,0u);break;
    case LOAD_SETTINGS:result=native_call(client,api,control,7u);break;
    case SAVE_SETTINGS:result=native_call(client,api,control,8u+saving_index);break;
    case DECLARE_DISPATCH:result=declare(client,api,"bz.dispatch",code_base+FM_DISPATCH_OFFSET,0);break;
    case OPEN_DISPATCH:result=fx_sdk_open(client,api,"bz.dispatch",1u);break;
    case DECLARE_SLOTS:result=declare(client,api,"bz.slots",state_native+offsetof(FmState,slots),sizeof(expected));break;
    case OPEN_SLOTS:result=fx_sdk_open(client,api,"bz.slots",1u);break;
    case READ_SLOTS:result=fx_sdk_platform(client,api,FX_BIND_COPY,slots,0,sizeof(expected),0,0);break;
    case HOOK_OPEN:result=fx_sdk_open_instance(client,api,"core.hooks",1u);break;
    case HOOK_BEGIN:result=fx_sdk_platform(client,api,FX_BIND_CALL,hook,FX_INTERCEPT_BEGIN,sizeof(program),0,0);break;
    case HOOK_APPEND: {
        uint32_t length=(uint32_t)sizeof(program)-uploaded;if(length>FX_SERVICE_BYTES)length=FX_SERVICE_BYTES;
        result=fx_sdk_platform(client,api,FX_BIND_CALL,hook,FX_INTERCEPT_APPEND,uploaded,(const uint8_t *)&program+uploaded,length);break;
    }
    case HOOK_COMMIT:result=fx_sdk_platform(client,api,FX_BIND_CALL,hook,FX_INTERCEPT_COMMIT,0,0,0);break;
    case APPLY:result=native_call(client,api,control,requested_mode?2u:1u);break;
    case VERIFY:result=native_call(client,api,control,3u);break;
    case DIAGNOSTICS:result=native_call(client,api,control,6u);break;
    case POLL:result=native_call(client,api,control,4u);break;
    case ATTACH:result=native_call(client,api,control,5u);break;
    default:break;
    }
    if(result!=FX_OK)fail(result);
    return stage==READY?0:1;
}
