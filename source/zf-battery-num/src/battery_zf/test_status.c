#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "status_text.h"
int main(void) {
    struct {char text[48];char guard;} b={{0},'X'};
    bz_summary(b.text,63u|(UINT64_C(1)<<16)|(UINT64_C(98)<<17));
    assert(!strcmp(b.text,"Hooks 6/6; battery 98; drawn no"));
    for(uint32_t i=0;i<=100u;++i) {
        char expected[48];snprintf(expected,sizeof(expected),"Hooks 6/6; battery %u; drawn yes",i);
        bz_summary(b.text,63u|(UINT64_C(1)<<16)|((uint64_t)i<<17)|(UINT64_C(1)<<24));
        assert(!strcmp(b.text,expected) && b.guard=='X');
    }
    bz_diagnostic(b.text,UINT64_MAX);
    assert(!strcmp(b.text,"CB 255/255/255; R 31/31/31; VG ffff"));
    bz_failure(b.text,0x1e,0x1000,UINT64_C(0x1000007d013f));
    assert(!strcmp(b.text,"S1e E00001000 R00001000007d013f") && b.guard=='X');
    puts("PASS: status fields, every 0-100 number, complete error hex, diagnostic bounds");
}
