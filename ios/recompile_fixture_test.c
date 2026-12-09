// Standalone macOS ARM64 execution test for the exact generated fixture
// also linked into the iPhone app. This harness is not the game host.
#include "rt.h"
#include <stdio.h>
#include <stdlib.h>

extern const uint32_t rt_fn_addr[];
extern const GuestFn rt_fn_ptr[];
extern const int rt_fn_count;
static uint8_t arena[4096];
uint8_t *MEM=arena;
int64_t rt_budget=10000;
void rt_trap(CPU *c,int code,uint32_t addr) {
    (void)c;
    fprintf(stderr,"unexpected trap %d at %#x\n",code,addr);
    abort();
}
void rt_call(CPU *c,uint32_t a) { rt_trap(c,TRAP_NOFN,a); }
void rt_fallback(CPU *c,uint32_t a) { rt_trap(c,TRAP_NOFN,a); }
int main(void) {
    if(rt_fn_count!=1||rt_fn_addr[0]!=0x401000u) return 1;
    uint32_t seed=0x12345678u;
    for(unsigned i=0;i<1024;i++) {
        CPU cpu={0};
        seed=seed*1664525u+1013904223u;
        uint32_t a=seed;
        seed=seed*1664525u+1013904223u;
        uint32_t b=seed;
        if(i==0){a=0xffffffffu;b=1;}
        if(i==1){a=0;b=0;}
        STV(cpu.r+16,128,4);
        STV(arena+128,0x00402000u,4);
        STV(arena+132,a,4);STV(arena+136,b,4);
        rt_fn_ptr[0](&cpu);
        if(LDV(cpu.r,4)!=(uint32_t)(a+b)||LDV(cpu.r+16,4)!=140) return 2;
        if(LDV(arena+128,4)!=0x00402000u||LDV(arena+132,4)!=a||LDV(arena+136,4)!=b) return 3;
    }
    puts("PASS: 1024 generated arithmetic/stack trials on native ARM64 (not full x86 differential testing)");
    return 0;
}
