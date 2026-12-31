/* Exercise the actual async SDK loader without executing the AArch64 blob. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "native_sdk.c"
static FxServiceExchange exchange;
static FxServiceModule api={.service_abi=FX_SERVICE_ABI,.generation=1,.exchange=&exchange};
static FxSdkClient client;
static uint32_t allocate_count,hook_count,poll_count,attach_count,program_bytes,private_test,bad_alias;
static uint32_t native_calls;
static uint32_t applied_enabled,apply_count;
static uint64_t last_poll=UINT64_MAX;
static uint32_t expected_poll_gap=30000u;
static uint32_t stored_refresh,save_calls,save_fail,load_fail;
static uint8_t uploaded_program[sizeof(FxHookProgramV1)];
static void answer(void) {
    FxServiceRequest *q=&exchange.request;FxServiceReply *r=&exchange.reply;
    *r=(FxServiceReply){.sequence=q->sequence,.result=FX_OK};
    assert(q->operation==FX_S_PLATFORM);
    switch(stage) {
    case ID:memcpy(r->value,target,32);break;
    case MEMORY:case MACHINE:case MAPPINGS:case TRANSLATOR:case OPEN_CONTROL:case OPEN_DISPATCH:case OPEN_SLOTS:case HOOK_OPEN:
        r->value[0]=100u+stage;break;
    case MAP_INFO: {
        FxMappingInfo info={0};info.private_roots=private_test;
        info.operations=1u<<FX_MAPPING_MAP_ROOT;r->bytes=sizeof(info);memcpy(r->data,&info,sizeof(info));break;
    }
    case ALLOC_CODE:case ALLOC_STATE:
        ++allocate_count;r->value[0]=500u+allocate_count;
        r->value[1]=UINT64_C(0xa09000010)+0x20000u*allocate_count;break;
    case COPY_CODE:case PATCH_STATE:case COPY_STATE:case CLEAN:case ICACHE:case MAP:break;
    case PHYSICAL:r->value[0]=UINT64_C(0x89000000)+4096u*page;r->value[1]=0x400u;break;
    case ALIAS:
        if(bad_alias){r->value[0]=physical+4096u;r->value[1]=attributes|3u;}
        else r->result=FX_IO;
        break;
    case PROBE:break;
    case DECLARE_CONTROL:case DECLARE_DISPATCH:case DECLARE_SLOTS: {
        FxBindingInfo *info=(void *)q->data;assert(info->name[0]=='b' && info->name[1]=='z');break;
    }
    case PREPARE:++native_calls;break;
    case LOAD_SETTINGS:r->value[0]=load_fail?UINT64_C(2)<<32:stored_refresh;break;
    case SAVE_SETTINGS: {
        uint64_t op;memcpy(&op,q->data,sizeof(op));assert(op==8u+saving_index);
        ++save_calls;
        if(save_fail)r->value[0]=UINT64_C(5)<<32;
        else {stored_refresh=saving_index+1u;r->value[0]=stored_refresh;}
        break;
    }
    case APPLY: {
        uint64_t op;memcpy(&op,q->data,sizeof(op));assert(op==1u || op==2u);
        applied_enabled=op==1u;++apply_count;++native_calls;break;
    }
    case VERIFY:++native_calls;r->value[0]=(applied_enabled?0x100u:0u)|0x3fu;break;
    case DIAGNOSTICS:++native_calls;r->value[0]=UINT64_C(0x1000000d000001);break;
    case READ_SLOTS:
        r->bytes=sizeof(expected);
        for(uint32_t i=0;i<FM_GATES;++i)((uint64_t *)r->data)[i]=code_base+16u+32u*i;
        break;
    case HOOK_BEGIN:assert(q->arg[2]==FX_INTERCEPT_BEGIN && q->arg[3]==sizeof(FxHookProgramV1));program_bytes=0;break;
    case HOOK_APPEND:
        assert(q->arg[2]==FX_INTERCEPT_APPEND && q->arg[3]==program_bytes);
        memcpy(uploaded_program+program_bytes,q->data,q->bytes);program_bytes+=q->bytes;break;
    case HOOK_COMMIT: {
        assert(program_bytes==sizeof(FxHookProgramV1));FxHookProgramV1 p;memcpy(&p,uploaded_program,sizeof(p));
        assert(p.abi==1u && p.bytes==sizeof(FxHookProgramV1));
        assert(p.offset==8u*hook_count && p.before_count==3 && p.after_count==0);
        assert(p.before[0].op==FX_VM_CONSTANT && p.before[0].value==hook_count && p.before[0].dst==7);
        assert(p.before[1].op==FX_VM_CALL && p.before[1].value==dispatch && p.before[1].dst==8);
        assert(p.before[2].op==FX_VM_RETURN);++hook_count;break;
    }
    case POLL:
        assert(last_poll==UINT64_MAX || api.time_ms-last_poll>=expected_poll_gap);
        last_poll=api.time_ms;++poll_count;break;
    case ATTACH:++attach_count;break;
    default:assert(0);
    }
}
static void advance(void) {
    uint32_t guard=0;
    while(fm_native_step(&client,&api)) {assert(++guard<300u);assert(client.pending);answer();}
}
static void reset(void) {
    stage=ID;ready=error=failed_stage=0;root=page=hook_index=0;next_poll=next_attach=0;
    allocate_count=hook_count=poll_count=attach_count=0;last_poll=UINT64_MAX;
    mode=1u;requested_mode=desired_mode=0u;applied_enabled=apply_count=0u;
    refresh_index=FM_REFRESH_DEFAULT;expected_poll_gap=30000u;
    settings_dirty=settings_error=saving_index=stored_refresh=save_calls=save_fail=load_fail=0u;
    client=(FxSdkClient){0};exchange=(FxServiceExchange){0};api.time_ms=0;
}
int main(void) {
    for(private_test=0;private_test<2u;++private_test) {
        reset();advance();assert(ready && !error && hook_count==6 && allocate_count==2);
        for(uint32_t t=0;t<=180000u;t+=100u) {api.time_ms=t;advance();}
        assert(poll_count==7 && attach_count>=180u && !error);
        assert(fm_native_diagnostic()==UINT64_C(0x1000000d000001));
        assert(applied_enabled && fm_native_enabled() && apply_count==1u);
        fm_native_set_enabled(0);advance();
        assert(!applied_enabled && !fm_native_enabled() && !(fm_native_observation()&0x100u));
        /* The minute poll/reattach cycle must not enable a hidden overlay. */
        api.time_ms+=60000u;advance();advance();advance();
        assert(!applied_enabled && apply_count==2u && !error);
        for(uint32_t i=0;i<20u;++i) {
            fm_native_set_enabled(1);advance();assert(applied_enabled);
            fm_native_set_enabled(0);advance();assert(!applied_enabled);
        }
        assert(allocate_count==2u && hook_count==6u && !error);
        /* A change while APPLY is outstanding must survive its old reply. */
        fm_native_set_enabled(1);assert(fm_native_step(&client,&api));
        assert(stage==APPLY);answer();fm_native_set_enabled(0);advance();advance();
        assert(!applied_enabled && mode==1u && !error);
    }
    /* Exact boundary checks for all five intervals in both mapping modes.
     * A choice restarts the timer at the time of the selection. */
    const uint32_t intervals[5]={10000u,30000u,60000u,300000u,600000u};
    for(private_test=0;private_test<2u;++private_test)for(uint32_t i=0;i<5u;++i) {
        reset();assert(fm_native_refresh()==1u);advance();advance();
        assert(poll_count==1u && last_poll==0u);
        api.time_ms=1250u;fm_native_set_refresh(i,api.time_ms);
        assert(fm_native_refresh()==i);
        uint64_t due=1250u+intervals[i];
        assert(next_poll==due);
        fm_native_set_refresh(5u,api.time_ms);fm_native_set_refresh(UINT32_MAX,api.time_ms);
        assert(fm_native_refresh()==i && next_poll==due);
        expected_poll_gap=intervals[i];
        advance();assert(save_calls==1u && stored_refresh==i+1u);
        if(intervals[i]>30000u) {api.time_ms=30000u;advance();assert(poll_count==1u);}
        api.time_ms=due-1u;advance();assert(poll_count==1u);
        api.time_ms=due;advance();assert(poll_count==2u && last_poll==due);
        api.time_ms=due+intervals[i]-1u;advance();assert(poll_count==2u);
        api.time_ms=due+intervals[i];advance();assert(poll_count==3u && !error);
        assert(allocate_count==2u && hook_count==6u);
    }
    /* Change shorter, then longer, without waiting out the previous choice. */
    reset();advance();advance();api.time_ms=5000u;
    fm_native_set_refresh(0u,api.time_ms);assert(next_poll==15000u);
    api.time_ms=6000u;fm_native_set_refresh(4u,api.time_ms);assert(next_poll==606000u);
    api.time_ms=15000u;advance();assert(poll_count==1u);
    advance();api.time_ms=606000u;expected_poll_gap=600000u;advance();assert(poll_count==2u && !error);
    for(uint32_t i=0;i<5u;++i) {
        reset();stored_refresh=i+1u;advance();
        assert(ready && !error && fm_native_refresh()==i && !settings_dirty);
        expected_poll_gap=intervals[i];advance();assert(poll_count==1u && next_poll==intervals[i]);
    }
    reset();load_fail=1u;advance();assert(ready && !error && fm_native_settings_error()==2u);
    load_fail=0u;fm_native_set_refresh(4u,0u);advance();assert(!fm_native_settings_error() && stored_refresh==5u);
    reset();advance();save_fail=1u;fm_native_set_refresh(0u,0u);advance();
    assert(ready && !error && fm_native_refresh()==0u && fm_native_settings_error()==5u && !stored_refresh);
    save_fail=0u;fm_native_set_refresh(2u,0u);advance();assert(!fm_native_settings_error() && stored_refresh==3u);
    reset();fm_native_set_enabled(0);advance();
    assert(ready && !error && !applied_enabled && mode==1u);
    fm_native_set_enabled(1);advance();assert(applied_enabled && !error);
    reset();assert(fm_native_step(&client,&api));answer();exchange.reply.value[0]^=1;advance();
    assert(error==FX_INTEGRITY && allocate_count==0 && !ready);
    reset();bad_alias=1;advance();assert(error==FX_INTEGRITY && !hook_count && !ready);
    puts("PASS: 30s first-use default; restore five saved choices; save failures keep live refresh; five exact timing boundaries in both roots; six gates and visibility/identity guards");
    return 0;
}
