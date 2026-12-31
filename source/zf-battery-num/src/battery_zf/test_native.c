/* Host-only tests. No Nikon instructions are executed. */
#define BZ_HOST_TEST 1
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native_payload.c"
static FmState fixture;
static uint8_t surface_data[3][0x200],item_data[3][0x190],object_data[3][0x200],view_data[0x200];
static uint8_t group_data[3][0x200],entry_data[3][0x200];
static uint64_t view_pointer=UINT64_C(0xa01000000);
static uint8_t supply=1;
static uint64_t font_root=1;
static uint32_t text_inits,text_releases,text_draws,font_fail;
static uint32_t snapshot_data[35],canvas[240][320],images[10][64][160];
static uint32_t image_count,read_count,draw_count,dirty_background,stock_calls,clip_value=1,post_stock_error;
static int mutex_depth,graphics_depth;
static uint32_t missing_group,missing_child,capture_fail,create_fail,view_id=3,stock_result=1;
static uint64_t fake_obj(uint32_t i) {return UINT64_C(0xa01200000)+0x1000u*i;}
static uint64_t fake_group(uint32_t i) {return UINT64_C(0xa01300000)+0x1000u*i;}
static uint64_t fake_entry(uint32_t i) {return UINT64_C(0xa01400000)+0x1000u*i;}
static void *bz_host_address(uint64_t a) {
    for(uint32_t i=0;i<3u;++i) {
        if(a>=surfaces[i] && a<surfaces[i]+0x118u)return surface_data[i]+(a-surfaces[i]);
        if(a>=items[i] && a<items[i]+0x190u)return item_data[i]+(a-items[i]);
        if(a>=fake_obj(i) && a<fake_obj(i)+0x200u)return object_data[i]+(a-fake_obj(i));
        if(a>=fake_group(i) && a<fake_group(i)+0x200u)return group_data[i]+(a-fake_group(i));
        if(a>=fake_entry(i) && a<fake_entry(i)+0x200u)return entry_data[i]+(a-fake_entry(i));
    }
    if(a==UINT64_C(0xa0304f678) || a==UINT64_C(0xa0304f680) || a==UINT64_C(0xa02fb0920))return &font_root;
    if(a==UINT64_C(0xa033749d0))return &view_pointer;
    if(a==view_pointer)return view_data;
    if(a==UINT64_C(0xa0341cb4a))return &supply;
    if(a==UINT64_C(0xa03408b68))return &mutex_depth;
    fprintf(stderr,"Unexpected data address %llx\n",(unsigned long long)a);abort();
}
static void mock_lock(void *p) {(void)p;assert(!mutex_depth);++mutex_depth;}
static void mock_unlock(void *p) {(void)p;assert(mutex_depth==1);--mutex_depth;}
static void mock_graphics_lock(void) {assert(!graphics_depth);++graphics_depth;}
static void mock_graphics_unlock(void) {assert(graphics_depth==1);--graphics_depth;}
static void mock_bind(void *p) {(void)p;}
static uint32_t mock_dimensions(void *p) {(void)p;return 320u|(240u<<16);}
static uint32_t mock_view_id(void *p) {(void)p;return view_id;}
static uint32_t mock_view_state(void *p) {(void)p;return 1;}
static uint64_t mock_blink(void) {return 1;}
static void mock_snapshot(void *p) {assert(!mutex_depth);++read_count;memcpy(p,snapshot_data,sizeof(snapshot_data));}
static uint32_t mock_count(void *p) {
    for(uint32_t i=0;i<3u;++i) {
        if(p==surface_data[i]+200u)return missing_group?0:1;
        if(p==group_data[i]+0xd0u)return missing_child?0:1;
    }
    assert(0);return 0;
}
static uint64_t mock_begin(void *p) {(void)p;return 1;}
static uint64_t mock_next(void *p,uint64_t *cursor) {
    (void)cursor;
    for(uint32_t i=0;i<3u;++i) {
        if(p==surface_data[i]+200u)return fake_group(0);
        if(p==group_data[i]+0xd0u)return fake_entry(i);
    }
    assert(0);return 0;
}
static uint32_t mock_geti(uint32_t p) {assert(p==0x1131u);return clip_value;}
static void mock_seti(uint32_t p,int32_t v) {assert(p==0x1131u);clip_value=(uint32_t)v;}
static uint32_t mock_error(void) {uint32_t e=post_stock_error;post_stock_error=0;return e;}
static uint32_t mock_create(uint32_t f,int32_t w,int32_t h,uint32_t q) {
    assert(f==193 && w==160 && h==64 && q==1);
    if(create_fail){post_stock_error=0x1002;return 0;}
    return ++image_count;
}
static void mock_destroy(uint32_t image) {assert(image && image<=image_count);}
static void mock_get_pixels(uint32_t im,int32_t ix,int32_t iy,int32_t x,int32_t y,int32_t w,int32_t h) {
    assert(!ix && !iy && im && im<=9 && w<=160 && h<=64);
    if(capture_fail){post_stock_error=0x1000;return;}
    for(int32_t row=0;row<h;++row)for(int32_t col=0;col<w;++col)images[im][row][col]=canvas[239-y-row][x+col];
}
static void mock_set_pixels(int32_t x,int32_t y,uint32_t im,int32_t ix,int32_t iy,int32_t w,int32_t h) {
    assert(!ix && !iy && !clip_value && im && im<=9);
    for(int32_t row=0;row<h;++row)for(int32_t col=0;col<w;++col)canvas[239-y-row][x+col]=images[im][row][col];
}
static void mock_palette(uint32_t flags,void *out,uint32_t color) {
    assert(flags==0);uint32_t *p=out;p[0]=2;p[2]=color;
}
static uint64_t mock_font(uint32_t index) {assert(!index);return 0x43f00000;}
static uint32_t mock_font_bytes(uint32_t index) {assert(!index);return 170000;}
static uint64_t mock_text_init(BzTextRequest *q) {
    assert(graphics_depth==1);++text_inits;
    assert(text_get(q,0,8)==0x43f00000 && text_get(q,8,4)==170000);
    assert(text_get(q,0xc,2)==12 && text_get(q,0xe,2)==12);
    assert(q->b[0x12]==100 && q->b[0x13]==100 && text_get(q,0x3c,4)==1);
    assert(text_get(q,0x28,4)==text_get(q,0x2c,4));
    const uint16_t *v=(const uint16_t *)(uintptr_t)text_get(q,0x20,8);
    uint32_t n=(uint32_t)text_get(q,0x2c,4)/2u,value=0;
    assert(n>=1 && n<=3 && !v[n]);
    for(uint32_t i=0;i<n;++i){assert(v[i]>='0' && v[i]<='9');value=value*10u+v[i]-'0';}
    assert(value<=100 && (n==1 || v[0]!='0'));
    if(!font_fail){text_put(q,0xb8,1,8);text_put(q,0xc0,2,8);}return 1;
}
static uint64_t mock_text_draw(BzTextRequest *q,uint64_t a,uint64_t b) {
    assert(graphics_depth==1 && !a && !b);++text_draws;++draw_count;
    uint32_t color=(uint32_t)text_get(q,0x30,4),stroke=(uint32_t)text_get(q,0x44,4);
    assert(text_get(q,0x34,4)==0 && text_get(q,0x58,4)==2 && text_get(q,0x5c,4)==1);
    assert(stroke==((text_draws&1u)?2u:0u));
    assert(color==((text_draws&1u)?0xffu:U32(fake_obj(0)+0x30)));
    int32_t right=(int32_t)text_get(q,0x6a,2),top=240-(int32_t)text_get(q,0x6c,2);
    int32_t h=(int32_t)text_get(q,0xe,2),n=(int32_t)text_get(q,0x2c,4)/2;
    int32_t left=right-n*6,edge=stroke?1:0;
    /* Synthetic pixels only: verify ABI, clipping, colors and cleanup. This
     * mock deliberately does not claim to reproduce Nikon font outlines. */
    for(int32_t y=top-edge;y<top+h+edge;++y)for(int32_t x=left-edge;x<right+edge;++x) {
        assert(x>=0 && x<320 && y>=0 && y<240);canvas[y][x]=color;
    }
    text_put(q,0xdc,(uint32_t)(n*6),2);text_put(q,0xde,(uint32_t)h,2);return 1;
}
static uint64_t mock_text_release(BzTextRequest *q) {(void)q;assert(graphics_depth==1);++text_releases;return 1;}
static uint64_t mock_original(uint64_t a,uint64_t b,uint64_t c,uint64_t d,uint64_t e,uint64_t f,uint64_t g,uint64_t h) {
    (void)a;(void)b;(void)c;(void)d;(void)e;(void)f;(void)g;(void)h;++stock_calls;
    /* Match the real compound's local +60 -> absolute +10 layout update. */
    BzRect local=*(BzRect *)PTR(fake_obj(0)+0x60),root=*(BzRect *)PTR(fake_group(0)+0x10);
    *(BzRect *)PTR(fake_obj(0)+0x10)=(BzRect){local.x0+root.x0,local.y0+root.y0,
        local.x1+root.x0,local.y1+root.y0};
    if(dirty_background) {
        /* An unrelated OSD writer updates the area under our digits. */
        for(uint32_t y=50;y<64;++y)for(uint32_t x=160;x<197;++x)canvas[y][x]=dirty_background;
        dirty_background=0;
    }
    /* Simulate a stale error left by an unrelated stock OSD path.  The
     * companion must consume it before judging its own background capture. */
    post_stock_error=0x1000u;
    return stock_result;
}
static void *bz_host_function(uint64_t a) {
    switch(a) {
#define F(a,f) case a:return (void *)f
        F(0x40d31444,mock_lock);F(0x40d313f0,mock_unlock);
        F(0x40328c98,mock_graphics_lock);F(0x40328c9c,mock_graphics_unlock);
        F(0x40329164,mock_bind);F(0x40329194,mock_dimensions);
        F(0x4039ae04,mock_view_id);F(0x4039adc0,mock_view_state);F(0x40329544,mock_blink);
        F(0x40e7ed74,mock_snapshot);F(0x40c7b110,mock_count);F(0x40c7b4c0,mock_begin);F(0x40c7b27c,mock_next);
        F(0x40251a84,mock_geti);F(0x402518a8,mock_seti);F(0x402517fc,mock_error);
        F(0x40253d10,mock_create);F(0x40253e40,mock_destroy);F(0x40254730,mock_get_pixels);F(0x40254534,mock_set_pixels);
        F(0x40338bd0,mock_palette);F(0x40338d74,mock_font);F(0x40338dac,mock_font_bytes);
        F(0x402f74dc,mock_text_init);F(0x402f7940,mock_text_draw);F(0x402f7828,mock_text_release);F(0x4033083c,mock_original);F(0x40334634,mock_original);
#undef F
    }
    fprintf(stderr,"Unexpected function %llx\n",(unsigned long long)a);abort();
}
static void redraw(void) {assert(fm_dispatch(surfaces[0],0,0,0,0,0,0,1)==1);}
static void poll(uint32_t percent) {snapshot_data[0]=1;snapshot_data[0x34/4]=percent;assert(!fm_control(4));}
static int marked(void) {
    int count=0;for(uint32_t y=0;y<240;++y)for(uint32_t x=0;x<320;++x)if(canvas[y][x]==0x35)++count;return count;
}
int main(void) {
    fixture.magic=FM_MAGIC;fm_state_pointer=(uintptr_t)&fixture;
    for(uint32_t y=0;y<240;++y)for(uint32_t x=0;x<320;++x)canvas[y][x]=0x1000+y*320+x;
    for(uint32_t i=0;i<FM_GATES;++i)U64(callback_slot(i))=original(i);
    for(uint32_t i=0;i<3;++i) {
        U64(items[i]+2u*0x50u+0x40u)=fake_obj(i);
        U64(items[i]+0x40u)=fake_group(i);U64(fake_entry(i))=fake_obj(i);
    }
    U8(fake_obj(0)+0x28)=1;
    U32(fake_obj(0)+0x30)=0x35;
    *(BzRect *)PTR(fake_obj(0)+0x60)=(BzRect){20,10,44,24};
    *(BzRect *)PTR(fake_group(0)+0x10)=(BzRect){180,40,300,100};
    assert(!fm_control(0));assert(fm_control(0)==2);
    assert(fm_control(1)==11); /* Unpublished gates must never be installed. */
    for(uint32_t i=0;i<FM_GATES;++i)fixture.slots[i]=UINT64_C(0xc01000000)+32u*i;
    assert(!fm_control(1));assert(fixture.installed==63);
    uint64_t install_status=fm_control(3);
    assert((install_status>>32)==0 && (install_status&63u)==63u);
    poll(100);redraw();assert(marked()>0 && read_count==1 && stock_calls==1 && !fixture.error);
    assert(!member(surfaces[0]+200u,fake_obj(0),0)); /* r5 rejected this real topology. */
    assert(fixture.reason[0]==13 && fixture.callbacks[0]==1);
    poll(99);redraw();poll(9);redraw();poll(0);redraw();assert(marked()>0 && read_count==4);
    for(uint32_t y=0;y<240;++y)for(uint32_t x=0;x<320;++x)
        if(y<50 || y>=64 || x<160 || x>=197)assert(canvas[y][x]==0x1000+y*320+x);
    /* A new factory update under the digit survives the next redraw. */
    dirty_background=0x11223344;redraw();
    U8(fake_obj(0)+0x28)=0;redraw();assert(!marked());
    for(uint32_t y=50;y<64;++y)for(uint32_t x=160;x<197;++x)assert(canvas[y][x]==0x11223344);
    U8(fake_obj(0)+0x28)=1;poll(101);redraw();assert(!marked());
    poll(50);snapshot_data[0]=0;assert(!fm_control(4));redraw();assert(!marked());
    poll(50);redraw();assert(marked()>0 && !fixture.error);
    *(BzRect *)PTR(fake_group(0)+0x10)=(BzRect){220,70,300,100};redraw();
    for(uint32_t y=50;y<64;++y)for(uint32_t x=160;x<197;++x)assert(canvas[y][x]==0x11223344);
    /* Alternate supply: hidden for AC, selected cached percentage otherwise. */
    supply=2;redraw();assert(!marked());supply=3;fixture.percentage[1]=42;redraw();assert(marked()>0);
    missing_group=1;redraw();assert(!marked() && fixture.reason[0]==8);missing_group=0;
    missing_child=1;redraw();assert(!marked() && fixture.reason[0]==9);missing_child=0;
    U8(fake_entry(0)+0x12u)=1;redraw();assert(!marked() && fixture.reason[0]==9);
    U8(fake_entry(0)+0x12u)=0;redraw();assert(marked()>0);
    capture_fail=1;uint32_t strokes=draw_count;redraw();
    assert(!marked() && draw_count==strokes && fixture.reason[0]==12 && fixture.capture_error==0x1000);
    assert(!fixture.backing[0][0].saved && !fixture.backing[0][0].image && !fixture.error);
    capture_fail=0;create_fail=1;redraw();assert(!marked() && fixture.capture_error==0x1002);
    create_fail=0;redraw();assert(marked()>0 && fixture.reason[0]==13);
    view_id=4;redraw();assert(!marked() && fixture.reason[0]==13);view_id=3;
    stock_result=0;assert(!fm_dispatch(surfaces[0],0,0,0,0,0,0,0));
    assert(!marked() && fixture.reason[0]==14);stock_result=1;redraw();
    for(uint32_t gate=0;gate<6u;++gate)assert(fm_dispatch(surfaces[gate/2u],0,0,0,0,0,0,gate)==1);
    uint64_t diagnostic=fm_control(6);
    for(uint32_t k=0;k<3u;++k) {
        assert(((diagnostic>>(8u*k))&255u)==fixture.callbacks[k]);
        assert(((diagnostic>>(24u+5u*k))&31u)==13u);
    }
    /* Each surface has its own saved area. Restore other surfaces before
     * continuing this single-canvas mock's unload checks. */
    assert(back_3(surfaces[1],0,0,0,0,0,0,0)==1);
    assert(back_5(surfaces[2],0,0,0,0,0,0,0)==1);
    font_fail=1;redraw();assert(!marked() && fixture.reason[0]==18);font_fail=0;
    font_root=0;redraw();assert(!marked() && fixture.reason[0]==18);font_root=1;redraw();
    assert(text_inits==text_releases);
    assert(!fm_control(2));redraw();assert(!marked());assert(!fm_control(1));redraw();assert(marked()>0);
    for(uint32_t i=0;i<20u;++i) {
        assert(!fm_control(2));redraw();assert(!marked() && !fixture.enabled);
        assert(!fm_control(5));redraw();assert(!marked());
        assert(!fm_control(1));redraw();assert(marked()>0 && fixture.enabled);
    }
    assert(back_1(surfaces[0],0,0,0,0,0,0,0)==1);assert(!marked());
    assert(U64(callback_slot(0))==original(0) && U64(callback_slot(1))==original(1));
    assert(!fixture.backing[0][0].image && !mutex_depth && !graphics_depth && clip_value==1);
    assert(read_count==8);assert(!fixture.error);
    printf("PASS: actual companion compiled for host; %u stock redraws, %u native text passes, %u snapshot reads\n",stock_calls,draw_count,read_count);
    return 0;
}
