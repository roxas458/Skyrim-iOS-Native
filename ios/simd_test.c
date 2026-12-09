/* Independent SIMD regression vectors, no game-derived code. */
#include "rt.h"
#include <assert.h>
#include <stdio.h>
static U words(const uint16_t *p, int n) {
    U v = 0;
    for (int i=0;i<n;++i) v |= (U)p[i] << (16*i);
    return v;
}
static U dwords(const uint32_t *p, int n) {
    U v = 0;
    for (int i=0;i<n;++i) v |= (U)p[i] << (32*i);
    return v;
}
int main(void) {
    const uint16_t in[]={1,0x8000,0xffff,0x1234,2,3,4,5};
    const uint16_t shifted[]={2,0,0xfffe,0x2468,4,6,8,10};
    U x=words(in,8);
    assert(PSLLW(x,0,16)==x);
    assert(PSLLW(x,1,16)==words(shifted,8));
    assert(PSLLW(x,((U)0xdeadbeef<<64)|1,16)==words(shifted,8));
    assert(PSLLW(x,16,16)==0);
    assert(PSLLW(x,256,16)==0);
    assert(PSLLW(x,1,8)==words(shifted,4));
    assert(PSLLW(x,15,8)==words((uint16_t[]){0x8000,0,0x8000,0},4));
    U a=dwords((uint32_t[]){0x80000000u,0xffff7fffu,32767,32768},4);
    U b=dwords((uint32_t[]){0x7fffffffu,0xffff8000u,42,0xffffffffu},4);
    assert(PACKSSDW(a,b,16)==words((uint16_t[]){0x8000,0x8000,0x7fff,0x7fff,0x7fff,0x8000,42,0xffff},8));
    assert(PACKSSDW(a,b,8)==words((uint16_t[]){0x8000,0x8000,0x7fff,0x8000},4));
    U f=dwords((uint32_t[]){0x40800000,0x41100000,0x80000000,0x7f800000},4);
    assert(SQRTPS(f)==dwords((uint32_t[]){0x40000000,0x40400000,0x80000000,0x7f800000},4));
    assert(SQRTPS(dwords((uint32_t[]){0xbf800000,0x7f800001,0xffc12345,0},4))==
           dwords((uint32_t[]){0xffc00000,0x7fc00001,0xffc12345,0},4));
    puts("PASS: packed SIMD value regressions");
    return 0;
}
