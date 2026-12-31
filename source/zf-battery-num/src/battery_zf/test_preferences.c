/* Actual native persistence code with an in-memory Nikon file-wrapper mock. */
#define BZ_HOST_TEST 1
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native_payload.c"
static FmState fixture;
static uint8_t files[2][32];
static uint32_t lengths[2],present[2],position,open_mode,writes,removes,calls;
static int active=-1;
static uint32_t fail_open,fail_read,fail_write,fail_close,fail_remove,short_write,corrupt_write,read_chunk=32u;
static void *bz_host_address(uint64_t a){(void)a;abort();}
static uint32_t slot_for(const char *path) {
    if(!strcmp(path,"A:\\FENESTRA\\bat-num-pref0.bin"))return 0;
    assert(!strcmp(path,"A:\\FENESTRA\\bat-num-pref1.bin"));return 1;
}
static int32_t mock_open(const char *path,uint32_t flags,uint32_t zero) {
    ++calls;assert(!zero && active<0);uint32_t slot=slot_for(path);
    if(fail_open)return (int32_t)UINT32_C(0x80000001);
    assert(flags==0u || flags==0x101u);
    if(!flags && !present[slot])return (int32_t)UINT32_C(0x80000010);
    if(flags && present[slot])return (int32_t)UINT32_C(0x80000011);
    if(flags){present[slot]=1;lengths[slot]=0;}
    active=(int)slot;position=0;open_mode=flags;return 10+(int32_t)slot;
}
static uint32_t mock_read(int32_t fd,void *out,uint32_t bytes,uint32_t *done) {
    ++calls;assert(active>=0 && fd==10+active && !open_mode);*done=0;
    if(fail_read)return 1;
    uint32_t n=lengths[active]-position;if(n>bytes)n=bytes;if(n>read_chunk)n=read_chunk;
    memcpy(out,files[active]+position,n);position+=n;*done=n;return 0;
}
static uint32_t mock_write(int32_t fd,const void *data,uint32_t bytes,uint32_t *done,void *extra) {
    ++calls;++writes;assert(active>=0 && fd==10+active && open_mode==0x101u && !extra && bytes==20u);
    *done=0;if(fail_write)return 1;
    uint32_t n=short_write?10u:bytes;memcpy(files[active],data,n);lengths[active]=n;*done=n;
    if(corrupt_write)files[active][0]^=1u;
    return 0;
}
static uint32_t mock_close(int32_t fd) {
    ++calls;assert(active>=0 && fd==10+active);
    if(fail_close)return 1;
    active=-1;return 0;
}
static uint32_t mock_remove(const char *path) {
    ++calls;assert(active<0);uint32_t slot=slot_for(path);assert(present[slot]);
    if(fail_remove)return 1;
    ++removes;present[slot]=lengths[slot]=0;return 0;
}
static void *bz_host_function(uint64_t a) {
    switch(a) {
    case 0x402e661c:return (void *)mock_open;
    case 0x402e67ec:return (void *)mock_read;
    case 0x402e68b0:return (void *)mock_write;
    case 0x402e667c:return (void *)mock_close;
    case 0x402e6b78:return (void *)mock_remove;
    }
    abort();
}
static void boot(void) {
    fixture=(FmState){.magic=FM_MAGIC};fm_state_pointer=(uintptr_t)&fixture;active=-1;
    assert(!fm_control(0));
}
static void reset(void) {
    memset(files,0,sizeof(files));memset(present,0,sizeof(present));memset(lengths,0,sizeof(lengths));
    writes=removes=calls=fail_open=fail_read=fail_write=fail_close=fail_remove=short_write=corrupt_write=0;
    read_chunk=32;boot();
}
static void expect_saved(uint32_t index) {
    assert(fm_control(8u+index)==index+1u);boot();assert(fm_control(7)==index+1u);
}
int main(void) {
    reset();assert(fm_control(7)==0 && !writes && !removes);
    for(uint32_t i=0;i<50u;++i) {
        expect_saved(i%5u);uint32_t count=writes;expect_saved(i%5u);assert(writes==count);
    }
    assert(writes==50 && removes==48 && present[0] && present[1]);
    /* Short successful reads are permitted; restore still validates the full record. */
    read_chunk=3;boot();assert(fm_control(7)==5u);read_chunk=32;
    reset();expect_saved(0);short_write=1;assert(fm_control(9)>>32==BZ_PREF_WRITE);
    short_write=0;boot();assert(fm_control(7)==1u);expect_saved(2);
    reset();expect_saved(0);fail_write=1;assert(fm_control(9)>>32==BZ_PREF_WRITE);
    fail_write=0;boot();assert(fm_control(7)==1u);expect_saved(2);
    reset();expect_saved(0);corrupt_write=1;assert(fm_control(9)>>32==BZ_PREF_VERIFY);
    corrupt_write=0;boot();assert(fm_control(7)==1u);expect_saved(2);
    reset();expect_saved(0);expect_saved(1);fail_remove=1;
    assert(fm_control(10)>>32==BZ_PREF_REMOVE);fail_remove=0;boot();assert(fm_control(7)==2u);
    fail_read=1;assert(fm_control(7)>>32==BZ_PREF_READ);uint32_t count=removes;
    assert(fm_control(10)>>32==BZ_PREF_READ && removes==count);fail_read=0;
    fail_open=1;assert(fm_control(7)>>32==BZ_PREF_OPEN);fail_open=0;
    /* A close of uncertain outcome stops further file I/O until reboot. */
    fail_close=1;assert(fm_control(7)>>32==BZ_PREF_CLOSE);count=calls;
    assert(fm_control(11)>>32==BZ_PREF_CLOSE && calls==count);
    fail_close=0;boot();assert(fm_control(7)==2u);
    /* The newest record may be invalid; retain and load the previous one. */
    files[1][0]^=1u;boot();assert(fm_control(7)==1u);
    files[0][0]^=1u;boot();assert(fm_control(7)==0u);
    expect_saved(4);assert(fm_control(7)==5u);
    /* Complete but unsupported/out-of-range records are rejected even with a checksum. */
    BzPreference bad={UINT32_C(0x425a5052),1u,99u,5u,0};bad.checksum=preference_checksum(&bad);
    memcpy(files[1],&bad,sizeof(bad));present[1]=1;lengths[1]=sizeof(bad);boot();assert(fm_control(7)==5u);
    bad.index=0;bad.version=2;bad.checksum=preference_checksum(&bad);memcpy(files[1],&bad,sizeof(bad));boot();assert(fm_control(7)==5u);
    puts("PASS: five choices survive reboot; 50 alternating saves; no-op dedup; short I/O, corruption and interrupted-save recovery; file errors; uncertain-close guard; fixed card paths only");
}
