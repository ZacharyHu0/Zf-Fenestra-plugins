/* Zf C3.01 only. Retained PIC companion; all entry points remain valid after
 * EL0 unload. Native core.hooks gates revoke into retained fallback functions.
 * Stock OSD is drawn between backing restoration and the additive digits.
 * There are no firmware writes, property setters, or full-surface clears. */
#include "native_policy.h"
#ifdef BZ_HOST_TEST
static void *bz_host_address(uint64_t);
static void *bz_host_function(uint64_t);
#define PTR(a) bz_host_address(a)
#define FN(a,t) ((t)bz_host_function(a))
#else
#define PTR(a) ((void *)(uintptr_t)(a))
#define FN(a,t) ((t)(uintptr_t)(a))
#endif
#define U64(a) (*(volatile uint64_t *)PTR(a))
#define U32(a) (*(volatile uint32_t *)PTR(a))
#define U8(a) (*(volatile uint8_t *)PTR(a))
typedef uint64_t (*Native)(uint64_t,uint64_t,uint64_t,uint64_t,uint64_t,uint64_t,uint64_t,uint64_t);
#include "native_preferences.h"
volatile uintptr_t fm_state_pointer=UINT64_C(0x464d535441544521);
static FmState *state(void) {return (FmState *)fm_state_pointer;}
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
/* Nikon's 40328d14 rounds the target height up to 8 before converting its
 * top-down rectangles to OpenVG bottom-up pixel coordinates. */
static int32_t vg_y(uint32_t size,BzRect r) {return (int32_t)(((size>>16)+7u)&~7u)-(int32_t)r.y1;}
static uint32_t scissor_off(void) {
    uint32_t v=FN(0x40251a84,uint32_t (*)(uint32_t))(0x1131u);
    FN(0x402518a8,void (*)(uint32_t,int32_t))(0x1131u,0);return v;
}
static void scissor_restore(uint32_t v) {FN(0x402518a8,void (*)(uint32_t,int32_t))(0x1131u,(int32_t)v);}
static void restore(FmState *s,uint32_t surface,uint32_t size,int destroy) {
    uint32_t work=0;
    for(uint32_t i=0;i<3u;++i)work|=s->backing[surface][i].saved |
        (destroy && s->backing[surface][i].image);
    if(!work)return;
    graphics_lock();uint32_t clip=scissor_off();
    /* Clear an error produced by the preceding stock traversal before
     * evaluating any VGSetPixels call of our own. */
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
    /* A stock callback may leave a stale VG error for the following hook
     * invocation.  Only a VG error produced while restoring one of our saved
     * regions is actionable; an empty restore must not poison VERIFY. */
    if(error && restored)s->error=error;
    scissor_restore(clip);graphics_unlock();
}
static int capture(FmState *s,uint32_t surface,uint32_t item,uint32_t size,BzRect rect) {
    BzBacking *b=&s->backing[surface][item];
    graphics_lock();
    /* Separate pre-existing VG errors from this transaction. This is error
     * attribution, not evidence that earlier device errors were stale. */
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
/* Only paint icons belonging to this surface. The shared item pointers alone
 * do not establish membership: several LCD/EVF surfaces share GUI objects. */
static int member(uint64_t list,uint64_t object,int compound) {
    uint32_t n=FN(0x40c7b110,uint32_t (*)(void *))(PTR(list));
    if(n>512u)return 0;
    uint64_t cursor=FN(0x40c7b4c0,uint64_t (*)(void *))(PTR(list));
    for(uint32_t i=0;i<n;++i) {
        uint64_t entry=FN(0x40c7b27c,uint64_t (*)(void *,uint64_t *))(PTR(list),&cursor);
        if(!compound) {if(entry==object)return 1;}
        /* 40331ae8: +d0 list contains 24-byte records, not objects.
         * Record +0 is the child; +12 != 0 excludes it from drawing. */
        else if(ram(entry) && U64(entry)==object)return U8(entry+0x12u)?0:1;
    }
    return 0;
}
/* Owned, aligned request storage. Field offsets follow 40336400 (request
 * starts at native text object +8), 402f7540 and 402f79a4. No factory object
 * or global font table is modified. Native wrappers finish before returning. */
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
static int draw_number(FmState *s,uint64_t object,uint32_t value,BzRect r,uint32_t size,uint32_t height) {
    uint32_t paint[4]={0};
    FN(0x40338bd0,void (*)(uint32_t,void *,uint32_t))(U32(object+0x2cu),paint,U32(object+0x30u));
    if(paint[0]!=2u || !paint[2])return 0;
    /* Native Zf menu default font class is 0 (4314d00d[866]); use the
     * installed font resource through its original getters, not a bitmap. */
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
    q.b[0x12]=100;q.b[0x13]=100; /* Native horizontal/vertical scale. */
    q.b[0x17]=100;q.b[0x18]=100;
    text_put(&q,0x20,(uintptr_t)text,8);
    text_put(&q,0x28,count*2u,4);text_put(&q,0x2c,count*2u,4);
    text_put(&q,0x3c,1,4); /* UTF-16 buffer, no conversion allocation. */
    text_put(&q,0x54,1,4); /* Original text constructor default. */
    text_put(&q,0x58,2,4);text_put(&q,0x5c,1,4); /* Right / center. */
    text_put(&q,0x62,8,2);text_put(&q,0xf4,0x28,2);
    /* Reserve one pixel around the native text box for the black stroke. */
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
        /* Native outline mode: stroke width 2 gives one pixel per side.
         * Draw the black stroke first, then the unexpanded native glyph. */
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
static void overlay(FmState *s,uint32_t k,uint32_t size) {
    /* Keep the last preview diagnosis when the user opens our menu. */
    if(!preview())return;
    if(!s->enabled){s->reason[k]=1;return;}
    if(!s->valid){s->reason[k]=2;return;}
    if(s->error){s->reason[k]=17;return;}
    uint32_t source=U8(UINT64_C(0xa0341cb4a));
    uint32_t index=source==1u?0u:source==3u?1u:source==4u?2u:3u;
    if(index>=3u || s->percentage[index]>100u){s->reason[k]=4;return;}
    uint32_t reason=5;
    for(uint32_t i=0;i<3u;++i) {
        /* group item 2 is the foreground battery icon. The descriptor base
         * is the group, so item 2 is +2*0x50 before its +0x40 object field. */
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
        /* Compound drawing has already placed the final absolute rect at
         * +10. +60 remains the local template: do not add the parent twice. */
        BzRect icon=*(const BzRect *)PTR(obj+0x10u);
        int32_t h=icon.y1-icon.y0;
        if(h<7 || h>60 || icon.x1<=icon.x0 || icon.y0<0 || icon.y1>(int32_t)(size>>16))continue;
        int32_t height=(h*78+50)/100;
        height=(height*110+50)/100; /* 10% larger than the r8 size, rounded to pixels. */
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
static uint64_t render(uint32_t i,int active,uint64_t a,uint64_t b,uint64_t c,uint64_t d,uint64_t e,uint64_t f,uint64_t g) {
    FmState *s=state();uint32_t k=i/2u;
    if(!s || s->magic!=FM_MAGIC)return call_original(i,a,b,c,d,e,f,g);
    if(s->callbacks[k]<255u)++s->callbacks[k];
    if(a!=surfaces[k]){s->reason[k]=15;return call_original(i,a,b,c,d,e,f,g);}
    if(s->busy[k])return call_original(i,a,b,c,d,e,f,g);
    s->busy[k]=1u;
    uint32_t size=bind(a);restore(s,k,size,!active);
    if(!active) {
        for(uint32_t j=k*2u;j<k*2u+2u;++j)if(U64(callback_slot(j))==s->gates[j])U64(callback_slot(j))=original(j);
        s->installed&=~(3u<<(k*2u));
    }
    uint64_t result=call_original(i,a,b,c,d,e,f,g);
    /* Interrupted stock traversal returns zero; leave it unadorned. */
    if(active && (result&1u)) {size=bind(a);overlay(s,k,size);}
    else if(active && preview())s->reason[k]=14;
    s->busy[k]=0;return result;
}
uint64_t fm_dispatch(uint64_t a,uint64_t b,uint64_t c,uint64_t d,uint64_t e,uint64_t f,uint64_t g,uint64_t i) {
    if(i>=FM_GATES)return 0;
    return render((uint32_t)i,1,a,b,c,d,e,f,g);
}
#define BACK(i) static uint64_t back_##i(uint64_t a,uint64_t b,uint64_t c,uint64_t d,uint64_t e,uint64_t f,uint64_t g,uint64_t h) { (void)h;return render(i,0,a,b,c,d,e,f,g); }
BACK(0) BACK(1) BACK(2) BACK(3) BACK(4) BACK(5)
static uintptr_t fallback(uint32_t i) {
    switch(i){case 0:return (uintptr_t)back_0;case 1:return (uintptr_t)back_1;case 2:return (uintptr_t)back_2;
        case 3:return (uintptr_t)back_3;case 4:return (uintptr_t)back_4;default:return (uintptr_t)back_5;}
}
/* op0 before gates; op1 enable/attach; op2 disable; op3 status;
 * op4 refresh battery (outside GUI exclusion); op5 attach after preview init;
 * op6 persistent per-surface preview diagnosis, separate from loader errors. */
uint64_t fm_control(uint64_t op) {
    FmState *s=state();if(!s || s->magic!=FM_MAGIC)return 2;
    if(op==0) {
        if(s->prepared)return 2;
        for(uint32_t i=0;i<FM_GATES;++i)s->slots[i]=fallback(i);
        s->prepared=1u;return 0;
    }
    if(!s->prepared)return 2;
    /* Card operations run on the normal module task, outside graphics/GUI locks. */
    if(op==7u || (op>=8u && op<13u)) {
        if(s->preference_poison)return (uint64_t)BZ_PREF_CLOSE<<32;
        uint64_t result=op==7u?preference_load():preference_save((uint32_t)op-8u);
        if((result>>32)==BZ_PREF_CLOSE)s->preference_poison=1u;
        return result;
    }
    if(op==6) {
        lock();uint64_t v=(uint64_t)(s->capture_error&65535u)<<40;
        for(uint32_t k=0;k<3u;++k)v|=((uint64_t)s->callbacks[k]<<(k*8u)) |
            ((uint64_t)(s->reason[k]&31u)<<(24u+k*5u));
        unlock();return v;
    }
    if(op==3) {
        lock();
        uint64_t status=((uint64_t)s->error<<32)|((uint64_t)s->valid<<16)|((uint64_t)s->enabled<<8)|s->installed|
            ((uint64_t)(s->percentage[0]<=100u?s->percentage[0]:127u)<<17)|
            ((uint64_t)((s->frames[0]|s->frames[1]|s->frames[2])!=0)<<24);
        unlock();return status;
    }
    if(op==4) {
        uint32_t snapshot[35]={0};
        FN(0x40e7ed74,void (*)(void *))(snapshot);
        lock();s->valid=(snapshot[0]&255u)!=0;
        s->percentage[0]=snapshot[0x34u/4u];s->percentage[1]=snapshot[0x5cu/4u];s->percentage[2]=snapshot[0x84u/4u];
        ++s->polls;
        for(uint32_t k=0;k<3u;++k)if(s->installed&(3u<<(2u*k)))U8(surfaces[k]+0x3cu)=1;
        unlock();return 0;
    }
    if(op!=1 && op!=2 && op!=5)return 2;
    lock();
    if(op==1) {
        for(uint32_t i=0;i<FM_GATES;++i) {
            if(s->slots[i]==fallback(i)){unlock();return 11;}
            s->gates[i]=s->slots[i];
        }
        s->enabled=1;
    }
    if(op==2)s->enabled=0;
    if(s->enabled && preview())for(uint32_t i=0;i<FM_GATES;++i) {
        uint64_t old=U64(callback_slot(i));
        if(old==original(i)) {
            /* Stock callback reappearing means a reinitialized surface. Do not
             * put its previous generation's pixels onto the new OSD. */
            for(uint32_t j=0;j<3u;++j)s->backing[i/2u][j].saved=0;
            U64(callback_slot(i))=s->gates[i];s->installed|=1u<<i;U8(surfaces[i/2u]+0x3cu)=1;
        }
        else if(old!=s->gates[i]) {
            /* A revoked previous instance may still be waiting for its first
             * factory redraw to restore itself. Never overwrite another hook;
             * retry from the normal module task on the next one-second tick. */
            s->installed&=~(1u<<i);
        }
    }
    if(op==2)for(uint32_t k=0;k<3u;++k)if(s->installed&(3u<<(2u*k)))U8(surfaces[k]+0x3cu)=1;
    unlock();return 0;
}
