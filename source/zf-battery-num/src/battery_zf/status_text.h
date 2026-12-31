#ifndef BZ_STATUS_TEXT_H
#define BZ_STATUS_TEXT_H
#include <stdint.h>
/* Fenestra v1.0 UI fields are 128 bytes; labels/text here stay <= 47 bytes. */
typedef struct {char *p;uint32_t n;} BzText;
static void bz_char(BzText *t,char c) {if(t->n<47u)t->p[t->n++]=c;t->p[t->n]=0;}
static void bz_text(BzText *t,const char *s) {while(*s)bz_char(t,*s++);}
static void bz_decimal(BzText *t,uint32_t v) {
    char b[10];uint32_t n=0;do {b[n++]=(char)('0'+v%10u);v/=10u;}while(v);
    while(n)bz_char(t,b[--n]);
}
static void bz_hex(BzText *t,uint64_t v,uint32_t n) {
    const char *digits="0123456789abcdef";
    while(n)bz_char(t,digits[(v>>(--n*4u))&15u]);
}
static void bz_summary(char *out,uint64_t status) {
    BzText t={out,0};uint32_t n=0;
    for(uint32_t i=0;i<6u;++i)n+=(uint32_t)(status>>i)&1u;
    bz_text(&t,"Hooks ");bz_decimal(&t,n);bz_text(&t,"/6; battery ");
    uint32_t p=(uint32_t)(status>>17)&127u;
    if((status&(UINT64_C(1)<<16)) && p<=100u)bz_decimal(&t,p);else bz_text(&t,"---");
    bz_text(&t,"; drawn ");bz_text(&t,status&(UINT64_C(1)<<24)?"yes":"no");
}
static void bz_diagnostic(char *out,uint64_t v) {
    BzText t={out,0};bz_text(&t,"CB ");
    for(uint32_t k=0;k<3u;++k){if(k)bz_char(&t,'/');bz_decimal(&t,(uint32_t)(v>>(8u*k))&255u);}
    bz_text(&t,"; R ");
    for(uint32_t k=0;k<3u;++k){if(k)bz_char(&t,'/');bz_decimal(&t,(uint32_t)(v>>(24u+5u*k))&31u);}
    bz_text(&t,"; VG ");bz_hex(&t,v>>40,4u);
}
static void bz_failure(char *out,uint32_t stage,uint32_t error,uint64_t status) {
    BzText t={out,0};bz_char(&t,'S');bz_hex(&t,stage,2u);bz_text(&t," E");bz_hex(&t,error,8u);
    bz_text(&t," R");bz_hex(&t,status,16u);
}
#endif
