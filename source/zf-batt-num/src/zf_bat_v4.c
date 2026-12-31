/* zf-batt-num — native v4 Fenestra 1.0 battery percentage overlay for Nikon Zf C3.01.
 *
 * Single EL1 resident module (no EL0 loader, no embedded companion blob):
 *   - fenestra_native_entry resolves rtos.task.* / rtos.memory.*, allocates one
 *     stack and starts one owned RTOS task; it then returns to Core.
 *   - The task polls the stock battery snapshot and Fenestra UI events, owns
 *     the two card preference files, and installs direct pointer hooks on the
 *     six stock OSD render callbacks once preview() is ready.
 *   - The render hooks restore the saved pixels before the stock traversal and
 *     add the native-font percentage digits after it (same drawing code proven
 *     in the r10/v1/v2 EL0+companion implementation).
 *
 * Zf C3.01 stock firmware addresses only. No firmware writes, no property
 * setters, no full-surface clears.
 */
#include <stdint.h>
#include <stddef.h>
#include "fenestra_native_sdk.h"
#include "fenestra_native_rtos.h"

#define PTR(a) ((void *)(uintptr_t)(a))
#define FN(a,t) ((t)(uintptr_t)(a))
#define U64(a) (*(volatile uint64_t *)PTR(a))
#define U32(a) (*(volatile uint32_t *)PTR(a))
#define U8(a) (*(volatile uint8_t *)PTR(a))
typedef uint64_t (*Native)(uint64_t,uint64_t,uint64_t,uint64_t,uint64_t,uint64_t,uint64_t,uint64_t);

typedef struct { int16_t x0,y0,x1,y1; } BzRect;
typedef struct {
    uint32_t image,saved,dimensions,reserved;
    BzRect rect;
} BzBacking;

typedef struct {
    uint32_t enabled,valid,polls,installed;
    uint32_t percentage[3];
    uint64_t frames[3];
    BzBacking backing[3][3];
    uint32_t callbacks[3],reason[3],capture_error,error,busy[3];
    uint32_t fatal_error,fatal_stage,ui_error;
    uint32_t preference_poison;
} BatState;
static BatState g_state;

#include "native_preferences.h"
#include "status_text.h"

enum { REFRESH_COUNT=5u,REFRESH_DEFAULT=1u };
enum { UI_ROOT=1u<<0,UI_DISPLAY=1u<<1,UI_REFRESH=1u<<2,UI_STATUS=1u<<3,UI_DIAG=1u<<4 };
#define TASK_PERIOD_TICKS 10u
#define TASK_STACK_BYTES 16384u

static const FxNativeBootstrap *g_api;
static int32_t (*g_task_create)(const FxRtosNativeTask *);
static int32_t (*g_task_resume)(int32_t);
static int32_t (*g_task_delay)(uint32_t);
static void *(*g_alloc)(uint32_t,uint32_t);
static void (*g_free)(void *);
static volatile uint32_t g_stop;
static uint32_t g_ui_pending;
static uint32_t g_refresh_index=REFRESH_DEFAULT;
static uint32_t g_refresh_countdown,g_retry_countdown;
static uint32_t g_settings_dirty,g_settings_error;
static const uint32_t refresh_ms[REFRESH_COUNT]={10000u,30000u,60000u,300000u,600000u};
static const char *const refresh_labels[REFRESH_COUNT]={"10s","30s","1min","5min","10min"};
static FxUiControl g_ctrl;

static const uint64_t surfaces[3]={UINT64_C(0xa0341d808),UINT64_C(0xa0341d920),UINT64_C(0xa0341da38)};
static const uint64_t items[3]={UINT64_C(0xa028369a0),UINT64_C(0xa02836b30),UINT64_C(0xa02836cc0)};
static uint64_t original(uint32_t i) {return (i&1u)?0x40334634u:0x4033083cu;}
static uint64_t callback_slot(uint32_t i) {return surfaces[i/2u]+((i&1u)?0xb0u:0x48u);}
static void lock(void) {FN(0x40d31444,void (*)(void *))(PTR(UINT64_C(0xa03408b68)));}
static void unlock(void) {FN(0x40d313f0,void (*)(void *))(PTR(UINT64_C(0xa03408b68)));}
static int ram(uint64_t p) {return !(p&7u) && p>=UINT64_C(0xa00000000) && p<UINT64_C(0xa40000000)-0x200u;}
static uint64_t call_original(uint32_t i,uint64_t a,uint64_t b,uint64_t c,uint64_t d,uint64_t e,uint64_t f,uint64_t g) {
    return FN(original(i),Native)(a,b,c,d,e,f,g,0);
}
static uint32_t bind(uint64_t surface) {
    FN(0x40329164,void (*)(void *))(PTR(surface));
    return FN(0x40329194,uint32_t (*)(void *))(PTR(surface));
}
static void graphics_lock(void) {FN(0x40328c98,void (*)(void))();}
static void graphics_unlock(void) {FN(0x40328c9c,void (*)(void))();}
static int32_t vg_y(uint32_t size,BzRect r) {return (int32_t)(((size>>16)+7u)&~7u)-(int32_t)r.y1;}
static uint32_t scissor_off(void) {
    uint32_t v=FN(0x40251a84,uint32_t (*)(uint32_t))(0x1131u);
    FN(0x402518a8,void (*)(uint32_t,int32_t))(0x1131u,0);return v;
}
static void scissor_restore(uint32_t v) {FN(0x402518a8,void (*)(uint32_t,int32_t))(0x1131u,(int32_t)v);}
static void restore(BatState *s,uint32_t surface,uint32_t size,int destroy) {
    uint32_t work=0;
    for(uint32_t i=0;i<3u;++i)work|=s->backing[surface][i].saved |
        (destroy && s->backing[surface][i].image);
    if(!work)return;
    graphics_lock();uint32_t clip=scissor_off();
    (void)FN(0x402517fc,uint32_t (*)(void))();
    uint32_t restored=0u;
    for(uint32_t i=0;i<3u;++i) {
        BzBacking *b=&s->backing[surface][i];
        if(b->saved && b->dimensions==size) {
            BzRect r=b->rect;
            FN(0x40254534,void (*)(int32_t,int32_t,uint32_t,int32_t,int32_t,int32_t,int32_t))
                (r.x0,vg_y(size,r),b->image,0,0,r.x1-r.x0,r.y1-r.y0);
            restored=1u;
        }
        b->saved=0;
        if(destroy && b->image) {FN(0x40253e40,void (*)(uint32_t))(b->image);b->image=0;}
    }
    uint32_t error=FN(0x402517fc,uint32_t (*)(void))();
    if(error && restored)s->error=error;
    scissor_restore(clip);graphics_unlock();
}
static int capture(BatState *s,uint32_t surface,uint32_t item,uint32_t size,BzRect rect) {
    BzBacking *b=&s->backing[surface][item];
    graphics_lock();
    (void)FN(0x402517fc,uint32_t (*)(void))();
    if(!b->image)b->image=FN(0x40253d10,uint32_t (*)(uint32_t,int32_t,int32_t,uint32_t))(193u,160,64,1u);
    uint32_t error=FN(0x402517fc,uint32_t (*)(void))();
    if(!error && b->image) {
        FN(0x40254730,void (*)(uint32_t,int32_t,int32_t,int32_t,int32_t,int32_t,int32_t))
            (b->image,0,0,rect.x0,vg_y(size,rect),rect.x1-rect.x0,rect.y1-rect.y0);
        error=FN(0x402517fc,uint32_t (*)(void))();
        if(!error){b->rect=rect;b->dimensions=size;b->saved=1u;}
    }
    if(!b->saved) {
        s->capture_error=error?error:0xffffu;
        if(!b->saved && b->image) {
            FN(0x40253e40,void (*)(uint32_t))(b->image);b->image=0;
        }
        b->saved=0;
    }
    graphics_unlock();
    return b->saved!=0;
}
static int preview(void) {
    uint64_t view=U64(UINT64_C(0xa033749d0));if(!ram(view))return 0;
    return FN(0x4039ae04,uint32_t (*)(void *))(PTR(view))==3u &&
        FN(0x4039adc0,uint32_t (*)(void *))(PTR(view))==1u;
}
static int member(uint64_t list,uint64_t object,int compound) {
    uint32_t n=FN(0x40c7b110,uint32_t (*)(void *))(PTR(list));
    if(n>512u)return 0;
    uint64_t cursor=FN(0x40c7b4c0,uint64_t (*)(void *))(PTR(list));
    for(uint32_t i=0;i<n;++i) {
        uint64_t entry=FN(0x40c7b27c,uint64_t (*)(void *,uint64_t *))(PTR(list),&cursor);
        if(!compound) {if(entry==object)return 1;}
        else if(ram(entry) && U64(entry)==object)return U8(entry+0x12u)?0:1;
    }
    return 0;
}
typedef union {uint64_t align;uint8_t b[0x130];} BzTextRequest;
static void text_put(BzTextRequest *q,uint32_t offset,uint64_t value,uint32_t bytes) {
    for(uint32_t i=0;i<bytes;++i)q->b[offset+i]=(uint8_t)(value>>(i*8u));
}
static uint64_t text_get(const BzTextRequest *q,uint32_t offset,uint32_t bytes) {
    uint64_t v=0;for(uint32_t i=0;i<bytes;++i)v|=(uint64_t)q->b[offset+i]<<(i*8u);return v;
}
static void text_metrics_reset(BzTextRequest *q) {
    for(uint32_t i=0xdcu;i<0xf2u;++i)q->b[i]=0;
    for(uint32_t i=0x108u;i<0x10cu;++i)q->b[i]=0;
}
static int draw_number(BatState *s,uint64_t object,uint32_t value,BzRect r,uint32_t size,uint32_t height) {
    uint32_t paint[4]={0};
    FN(0x40338bd0,void (*)(uint32_t,void *,uint32_t))(U32(object+0x2cu),paint,U32(object+0x30u));
    if(paint[0]!=2u || !paint[2])return 0;
    if(!U64(UINT64_C(0xa0304f678)) || !U64(UINT64_C(0xa0304f680)) ||
       !U64(UINT64_C(0xa02fb0920)))return 0;
    uint64_t font=FN(0x40338d74,uint64_t (*)(uint32_t))(0);
    uint32_t bytes=FN(0x40338dac,uint32_t (*)(uint32_t))(0);
    if(!font || !bytes || bytes>0x1000000u)return 0;
    uint32_t count=value>=100u?3u:value>=10u?2u:1u,divisor=count==3u?100u:count==2u?10u:1u;
    uint16_t text[4]={0};
    for(uint32_t i=0;i<count;++i){text[i]=(uint16_t)('0'+(value/divisor)%10u);divisor/=10u;}
    BzTextRequest q={0};
    text_put(&q,0,font,8);text_put(&q,8,bytes,4);
    text_put(&q,0xc,height,2);text_put(&q,0xe,height,2);
    q.b[0x12]=100;q.b[0x13]=100;
    q.b[0x17]=100;q.b[0x18]=100;
    text_put(&q,0x20,(uintptr_t)text,8);
    text_put(&q,0x28,count*2u,4);text_put(&q,0x2c,count*2u,4);
    text_put(&q,0x3c,1,4);
    text_put(&q,0x54,1,4);
    text_put(&q,0x58,2,4);text_put(&q,0x5c,1,4);
    text_put(&q,0x62,8,2);text_put(&q,0xf4,0x28,2);
    BzRect inner={(int16_t)(r.x0+1),(int16_t)(r.y0+1),(int16_t)(r.x1-1),(int16_t)(r.y1-1)};
    uint32_t bottom=(uint32_t)vg_y(size,inner);
    text_put(&q,0x66,(uint16_t)inner.x0,2);text_put(&q,0x68,bottom,2);
    text_put(&q,0x6a,(uint16_t)inner.x1,2);text_put(&q,0x6c,bottom+(uint32_t)(inner.y1-inner.y0),2);
    text_put(&q,0x6e,size&65535u,2);text_put(&q,0x70,((size>>16)+7u)&~7u,2);
    graphics_lock();
    (void)FN(0x402517fc,uint32_t (*)(void))();
    FN(0x402f74dc,uint64_t (*)(void *))(&q);
    int ok=text_get(&q,0xb8,8)!=0 && text_get(&q,0xc0,8)!=0;
    if(ok) {
        text_put(&q,0x30,0x000000ffu,4);text_put(&q,0x44,2,4);
        FN(0x402f7940,uint64_t (*)(void *,uint64_t,uint64_t))(&q,0,0);
        text_metrics_reset(&q);text_put(&q,0x44,0,4);text_put(&q,0x30,paint[2],4);
        FN(0x402f7940,uint64_t (*)(void *,uint64_t,uint64_t))(&q,0,0);
        ok=text_get(&q,0xdc,2)>0 && text_get(&q,0xde,2)>0;
    }
    FN(0x402f7828,uint64_t (*)(void *))(&q);
    uint32_t error=FN(0x402517fc,uint32_t (*)(void))();
    if(error){s->capture_error=error;ok=0;}
    graphics_unlock();return ok;
}
static void overlay(BatState *s,uint32_t k,uint32_t size) {
    if(!preview())return;
    if(!s->enabled){s->reason[k]=1;return;}
    if(!s->valid){s->reason[k]=2;return;}
    if(s->error){s->reason[k]=17;return;}
    uint32_t source=U8(UINT64_C(0xa0341cb4a));
    uint32_t index=source==1u?0u:source==3u?1u:source==4u?2u:3u;
    if(index>=3u || s->percentage[index]>100u){s->reason[k]=4;return;}
    uint32_t reason=5;
    for(uint32_t i=0;i<3u;++i) {
        uint64_t obj=U64(items[i]+2u*0x50u+0x40u);
        if(!ram(obj))continue;
        if(reason<6)reason=6;
        if(!U8(obj+0x28u))continue;
        uint64_t group=U64(items[i]+0x40u);
        if(reason<7)reason=7;
        if(!ram(group))continue;
        if(reason<8)reason=8;
        if(!member(surfaces[k]+200u,group,0))continue;
        if(reason<9)reason=9;
        if(!member(group+0xd0u,obj,1))continue;
        if(reason<10)reason=10;
        if(U8(obj+0x111u) && !(FN(0x40329544,uint64_t (*)(void))()&1u))continue;
        if(reason<11)reason=11;
        BzRect icon=*(const BzRect *)PTR(obj+0x10u);
        int32_t h=icon.y1-icon.y0;
        if(h<7 || h>60 || icon.x1<=icon.x0 || icon.y0<0 || icon.y1>(int32_t)(size>>16))continue;
        int32_t height=(h*78+50)/100;
        height=(height*110+50)/100;
        int32_t top=icon.y0+(h-height)/2;
        BzRect rect={(int16_t)(icon.x0-3-(height*3+4)),(int16_t)(top-1),
            (int16_t)(icon.x0-3),(int16_t)(top+height+1)};
        if(rect.x0<0 || rect.y0<0 || rect.y1>(int32_t)(size>>16) || rect.x1>(int32_t)(size&65535u) || rect.x1-rect.x0>160)continue;
        if(reason<12)reason=12;
        if(!capture(s,k,i,size,rect))continue;
        if(!draw_number(s,obj,s->percentage[index],rect,size,(uint32_t)height)){reason=18;continue;}
        ++s->frames[k];
        reason=13;
    }
    s->reason[k]=reason;
}
static uint64_t render(uint32_t i,uint64_t a,uint64_t b,uint64_t c,uint64_t d,uint64_t e,uint64_t f,uint64_t g) {
    BatState *s=&g_state;uint32_t k=i/2u;
    if(s->callbacks[k]<255u)++s->callbacks[k];
    if(a!=surfaces[k]){s->reason[k]=15;return call_original(i,a,b,c,d,e,f,g);}
    if(s->busy[k])return call_original(i,a,b,c,d,e,f,g);
    s->busy[k]=1u;
    uint32_t size=bind(a);restore(s,k,size,0);
    uint64_t result=call_original(i,a,b,c,d,e,f,g);
    if(result&1u) {size=bind(a);overlay(s,k,size);}
    else if(preview())s->reason[k]=14;
    s->busy[k]=0;return result;
}
#define GATE(i) static uint64_t gate_##i(uint64_t a,uint64_t b,uint64_t c,uint64_t d,uint64_t e,uint64_t f,uint64_t g,uint64_t h) {(void)h;return render(i,a,b,c,d,e,f,g);}
GATE(0) GATE(1) GATE(2) GATE(3) GATE(4) GATE(5)
static uintptr_t gate_address(uint32_t i) {
    switch(i){case 0:return (uintptr_t)&gate_0;case 1:return (uintptr_t)&gate_1;case 2:return (uintptr_t)&gate_2;
        case 3:return (uintptr_t)&gate_3;case 4:return (uintptr_t)&gate_4;default:return (uintptr_t)&gate_5;}
}
static void attach_hooks(void) {
    BatState *s=&g_state;
    lock();
    if(s->enabled && preview())for(uint32_t i=0;i<6u;++i) {
        uint64_t old=U64(callback_slot(i));
        uintptr_t gate=gate_address(i);
        if(old==original(i)) {
            for(uint32_t j=0;j<3u;++j)s->backing[i/2u][j].saved=0;
            U64(callback_slot(i))=(uint64_t)gate;s->installed|=1u<<i;U8(surfaces[i/2u]+0x3cu)=1;
        } else if(old!=(uint64_t)gate) {
            s->installed&=~(1u<<i);
        }
    }
    unlock();
}
static void set_enabled(uint32_t v) {
    BatState *s=&g_state;
    lock();
    s->enabled=v;
    if(!v)for(uint32_t k=0;k<3u;++k)if(s->installed&(3u<<(2u*k)))U8(surfaces[k]+0x3cu)=1;
    unlock();
    if(v)attach_hooks();
}
static void poll_battery(void) {
    BatState *s=&g_state;
    uint32_t snapshot[35]={0};
    FN(0x40e7ed74,void (*)(void *))(snapshot);
    lock();
    s->valid=(snapshot[0]&255u)!=0;
    s->percentage[0]=snapshot[0x34u/4u];s->percentage[1]=snapshot[0x5cu/4u];s->percentage[2]=snapshot[0x84u/4u];
    ++s->polls;
    for(uint32_t k=0;k<3u;++k)if(s->installed&(3u<<(2u*k)))U8(surfaces[k]+0x3cu)=1;
    unlock();
}
static uint64_t status_word(void) {
    BatState *s=&g_state;lock();
    uint64_t status=((uint64_t)s->error<<32)|((uint64_t)s->valid<<16)|((uint64_t)s->enabled<<8)|(uint64_t)(s->installed&63u)|
        ((uint64_t)(s->percentage[0]<=100u?s->percentage[0]:127u)<<17)|
        ((uint64_t)((s->frames[0]|s->frames[1]|s->frames[2])!=0u)<<24);
    unlock();return status;
}
static uint64_t diag_word(void) {
    BatState *s=&g_state;lock();
    uint64_t v=(uint64_t)(s->capture_error&65535u)<<40;
    for(uint32_t k=0;k<3u;++k)v|=((uint64_t)s->callbacks[k]<<(k*8u)) |
        ((uint64_t)(s->reason[k]&31u)<<(24u+k*5u));
    unlock();return v;
}
static void load_preferences(void) {
    uint64_t result=preference_load();
    uint32_t err=(uint32_t)(result>>32);
    if(!err && result>REFRESH_COUNT)err=FX_INTEGRITY;
    g_settings_error=err;
    if(!err && result && !g_settings_dirty)g_refresh_index=(uint32_t)result-1u;
}
static void save_preferences(void) {
    uint32_t idx=g_refresh_index;
    uint64_t result=preference_save(idx);
    uint32_t err=(uint32_t)(result>>32);
    if(!err && result!=(uint64_t)idx+1u)err=FX_INTEGRITY;
    g_settings_error=err;
}
static void ctrl_zero(FxUiControl *c) {
    uint8_t *p=(uint8_t *)c;for(uint32_t i=0;i<sizeof(*c);++i)p[i]=0;
}
static void ctrl_text(char *d,const char *s) {
    uint32_t i=0;while(i<127u && s[i]){d[i]=s[i];++i;}d[i]=0;
}
static FxResult put_control(uint32_t bit) {
    FxUiControl *c=&g_ctrl;
    ctrl_zero(c);
    c->abi=FX_UI_CONTROL_ABI;c->bytes=sizeof(*c);
    c->flags=FX_UI_VISIBLE|FX_UI_ENABLED;
    if(bit==UI_ROOT) {
        c->id=1u;c->kind=FX_UI_PAGE;c->flags|=FX_UI_ROOT;
        ctrl_text(c->label,"zf battery percent num");
        return fx_native_ui_put(g_api,c);
    }
    c->parent=1u;
    if(bit==UI_DISPLAY) {
        c->id=4u;c->kind=FX_UI_ACTION;
        ctrl_text(c->label,"Display");ctrl_text(c->text,g_state.enabled?"ON":"OFF");
    } else if(bit==UI_REFRESH) {
        c->id=5u;c->kind=FX_UI_CHOICE;c->option_count=REFRESH_COUNT;c->value=g_refresh_index;
        ctrl_text(c->label,"Refresh");
        for(uint32_t i=0;i<REFRESH_COUNT;++i)ctrl_text(c->options[i],refresh_labels[i]);
    } else if(bit==UI_STATUS) {
        c->id=2u;c->kind=FX_UI_DIALOG;
        if(g_state.fatal_error)ctrl_text(c->label,"Battery overlay: error");
        else if(g_settings_error)ctrl_text(c->label,"Settings: error");
        else ctrl_text(c->label,g_state.enabled?"Battery overlay":"Battery overlay: off");
        uint64_t status=status_word();
        if(g_state.fatal_error)bz_failure(c->text,g_state.fatal_stage,g_state.fatal_error,status);
        else if(g_settings_error)ctrl_text(c->text,"Refresh live; settings I/O failed");
        else bz_summary(c->text,status);
    } else {
        c->id=3u;c->kind=FX_UI_DIALOG;
        ctrl_text(c->label,"v4 native diagnostics");
        bz_diagnostic(c->text,diag_word());
    }
    return fx_native_ui_put(g_api,c);
}
static void publish_pending_ui(void) {
    for(uint32_t n=0;n<6u && g_ui_pending;++n) {
        uint32_t bit;
        if(g_ui_pending&UI_ROOT)bit=UI_ROOT;
        else if(g_ui_pending&UI_DISPLAY)bit=UI_DISPLAY;
        else if(g_ui_pending&UI_REFRESH)bit=UI_REFRESH;
        else if(g_ui_pending&UI_STATUS)bit=UI_STATUS;
        else bit=UI_DIAG;
        FxResult r=put_control(bit);
        if(r==FX_BUSY || r==FX_STATE)return;
        if(r==FX_OK){g_ui_pending&=~bit;continue;}
        if(!g_state.ui_error)g_state.ui_error=(uint32_t)r;
        g_ui_pending&=~bit;
    }
}
static void handle_event(const FxUiEvent *ev) {
    if(ev->control==4u && ev->event==FX_INPUT_ACTIVATE) {
        set_enabled(g_state.enabled?0u:1u);
        g_ui_pending|=UI_DISPLAY|UI_STATUS|UI_DIAG;
    } else if(ev->control==5u && ev->event==FX_INPUT_CHANGE && ev->value<REFRESH_COUNT) {
        g_refresh_index=(uint32_t)ev->value;
        g_refresh_countdown=refresh_ms[g_refresh_index]/TASK_PERIOD_TICKS;
        g_retry_countdown=0u;
        g_settings_dirty=1u;
        g_ui_pending|=UI_REFRESH|UI_STATUS|UI_DIAG;
    } else if((ev->control==2u || ev->control==3u) &&
              (ev->event==FX_INPUT_ACCEPT || ev->event==FX_INPUT_CANCEL)) {
        g_ui_pending|=UI_STATUS|UI_DIAG;
    }
}
static void poll_ui_events(void) {
    for(uint32_t n=0;n<8u;++n) {
        FxServiceReply reply;
        const uint64_t args[4]={FX_UI_POLL,0u,0u,0u};
        FxResult r=fx_native_request(g_api,FX_S_UI,args,0,0u,&reply);
        if(r==FX_EMPTY)return;
        if(r!=FX_OK)return;
        if(reply.bytes!=sizeof(FxUiEvent))continue;
        FxUiEvent ev;uint8_t *dst=(uint8_t *)&ev;const uint8_t *src=(const uint8_t *)reply.data;
        for(uint32_t i=0;i<sizeof(ev);++i)dst[i]=src[i];
        handle_event(&ev);
    }
}
static void battery_task(void *arg) {
    (void)arg;
    BatState *s=&g_state;
    s->enabled=1u;
    load_preferences();
    poll_battery();
    g_ui_pending=UI_ROOT|UI_DISPLAY|UI_REFRESH|UI_STATUS|UI_DIAG;
    g_refresh_countdown=refresh_ms[g_refresh_index]/TASK_PERIOD_TICKS;
    const uint32_t one_second=1000u/TASK_PERIOD_TICKS;
    g_retry_countdown=one_second;
    uint32_t attach_countdown=0u;
    uint64_t last_status=0u,last_diag=0u;
    for(;;) {
        if(g_stop){(void)g_task_delay(100u);continue;}
        publish_pending_ui();
        poll_ui_events();
        if(g_settings_dirty){g_settings_dirty=0u;save_preferences();g_ui_pending|=UI_STATUS;}
        if(g_refresh_countdown==0u || (!s->valid && g_retry_countdown==0u)){
            poll_battery();
            if(s->valid)g_refresh_countdown=refresh_ms[g_refresh_index]/TASK_PERIOD_TICKS;
            g_retry_countdown=one_second;
            g_ui_pending|=UI_STATUS|UI_DIAG;
        } else {
            if(g_refresh_countdown)--g_refresh_countdown;
            if(g_retry_countdown)--g_retry_countdown;
        }
        if(attach_countdown==0u){
            attach_hooks();
            attach_countdown=one_second;
            uint64_t st=status_word();if(st!=last_status){last_status=st;g_ui_pending|=UI_STATUS;}
            uint64_t dg=diag_word();if(dg!=last_diag){last_diag=dg;g_ui_pending|=UI_DIAG;}
        } else --attach_countdown;
        (void)g_task_delay(TASK_PERIOD_TICKS);
    }
}
static FxResult notify_shutdown(void *context,uint32_t event) {
    (void)context;(void)event;g_stop=1u;return FX_OK;
}
static int resolve_addr(const char *name,uintptr_t *out) {
    FxBindingInfo info;
    if(!g_api || !out)return 0;
    FxResult r=g_api->resolve(g_api->context,name,1u,&info);
    if(r!=FX_OK || info.kind!=FX_BIND_FUNCTION || !info.address)return 0;
    *out=(uintptr_t)info.address;return 1;
}
static int same_bytes(const uint8_t *a,const uint8_t *b,uint32_t n) {
    for(uint32_t i=0;i<n;++i)if(a[i]!=b[i])return 0;return 1;
}
static const uint8_t target_identity[32]={
    0x68,0x91,0xed,0xd2,0x2d,0x9a,0x40,0x04,0x2e,0x47,0x18,0x48,0x0d,0x29,0x08,0x26,
    0x82,0xbb,0xd1,0x2a,0xea,0x17,0x2c,0x51,0xf4,0xf1,0x64,0xb9,0x7f,0x74,0xfe,0x08};
int fenestra_native_entry(const FxNativeBootstrap *api,FxNativeExports *exports) {
    if(!api || api->abi!=FX_RESIDENT_ABI || api->bytes<sizeof(*api) || !exports)return FX_CAPABILITY;
    if(!same_bytes(api->target,target_identity,32u))return FX_INTEGRITY;
    g_api=api;
    uintptr_t create=0,resume=0,delay=0,alloc=0,release=0;
    if(!resolve_addr("rtos.task.create",&create) ||
       !resolve_addr("rtos.task.resume",&resume) ||
       !resolve_addr("rtos.task.delay",&delay) ||
       !resolve_addr("rtos.memory.allocate",&alloc) ||
       !resolve_addr("rtos.memory.release",&release))return FX_CAPABILITY;
    g_task_create=(int32_t (*)(const FxRtosNativeTask *))create;
    g_task_resume=(int32_t (*)(int32_t))resume;
    g_task_delay=(int32_t (*)(uint32_t))delay;
    g_alloc=(void *(*)(uint32_t,uint32_t))alloc;
    g_free=(void (*)(void *))release;
    void *raw=g_alloc(TASK_STACK_BYTES+16u,0u);
    if(!raw)return FX_BUDGET;
    uintptr_t stack=((uintptr_t)raw+15u)&~(uintptr_t)15u;
    FxRtosNativeTask task={0u,0u,0u,(uintptr_t)&battery_task,28u,0u,TASK_STACK_BYTES,stack,1u,UINT32_MAX};
    int32_t id=g_task_create(&task);
    if(id<1){g_free(raw);return FX_BUDGET;}
    if(g_task_resume(id)!=0)return FX_STATE;
    exports->abi=FX_RESIDENT_ABI;
    exports->bytes=(uint32_t)sizeof(FxNativeExports);
    exports->purpose=FX_MODULE_SERVICE;
    exports->flags=0u;
    exports->context=0;
    exports->notify=notify_shutdown;
    return 0;
}
