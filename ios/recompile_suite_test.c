// Execute independent synthetic translations, not Skyrim.
#include "rt.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
extern const uint32_t rt_fn_addr[];
extern const GuestFn rt_fn_ptr[];
extern const int rt_fn_count;
static uint8_t arena[4096];
uint8_t *MEM=arena;
int64_t rt_budget=100000;
void rt_trap(CPU *c,int code,uint32_t addr){
    (void)c;fprintf(stderr,"unexpected trap %d at %#x\n",code,addr);abort();
}
void rt_fallback(CPU *c,uint32_t a){rt_trap(c,TRAP_NOFN,a);}
// rt_call and rt_has_fn are the production MacBeth dispatcher.
extern int rt_has_fn(uint32_t);
int main(void){
    if(rt_fn_count!=3||!rt_has_fn(0x401000u)||!rt_has_fn(0x401100u)||
       !rt_has_fn(0x401200u)||rt_has_fn(0x401080u))return 1;
    uint32_t seed=0x1234abcd;
    for(unsigned i=0;i<2048;i++){
        seed=seed*1664525u+1013904223u;uint32_t a=seed;
        seed=seed*1664525u+1013904223u;uint32_t b=seed;
        if(i==0){a=0xffffffffu;b=1;}
        if(i==1){a=0x80000000u;b=2;}
        for(unsigned f=0;f<3;f++){
            memset(arena,0xa5,sizeof arena);
            CPU cpu={0};uint32_t ptr=1024, ret=0x402000;
            STV(cpu.r+16,128,4);STV(arena+128,ret,4);
            STV(arena+132,a,4);STV(arena+136,f==1?ptr:b,4);
            STV(arena+ptr,b,4);
            uint32_t expected=f==0?a+b:f==1?a^b:a*b;
            rt_call(&cpu,0x401000u+f*0x100u);
            if(LDV(cpu.r,4)!=expected||LDV(cpu.r+16,4)!=140)return 2;
            if(LDV(arena+128,4)!=ret||LDV(arena+132,4)!=a||
               LDV(arena+136,4)!=(f==1?ptr:b))return 3;
            if(LDV(arena+ptr,4)!=(f==1?expected:b)||
               LDV(arena+ptr-4,4)!=0xa5a5a5a5u||
               LDV(arena+ptr+4,4)!=0xa5a5a5a5u)return 4;
        }
    }
    puts("PASS: 6144 host-native arithmetic and memory trials through real MacBeth dispatch; no game code");
    return 0;
}
