#pragma once
#include <stdint.h>
#include <string.h>

// Single-guest-thread CRT startup subset. No thread creation or blocking waits.
#define PROBE_CS_MAX 128u
typedef struct { uint32_t address,depth; } ProbeCS;
typedef struct { ProbeCS slots[PROBE_CS_MAX]; } ProbeCSState;
static inline ProbeCS *probe_cs_find(ProbeCSState *s,uint32_t p){
    if(p)for(unsigned i=0;i<PROBE_CS_MAX;i++)if(s->slots[i].address==p)return &s->slots[i];
    return 0;
}
static inline int probe_cs_init(ProbeCSState *s,uint32_t p){
    if(!p||probe_cs_find(s,p))return 0;
    for(unsigned i=0;i<PROBE_CS_MAX;i++)if(!s->slots[i].address){
        s->slots[i]=(ProbeCS){p,0};return 1;
    }
    return 0;
}
static inline int probe_cs_enter(ProbeCSState *s,uint32_t p){
    ProbeCS *v=probe_cs_find(s,p);
    if(!v||v->depth==UINT32_MAX)return 0;
    v->depth++;return 1;
}
static inline int probe_cs_leave(ProbeCSState *s,uint32_t p){
    ProbeCS *v=probe_cs_find(s,p);
    if(!v||!v->depth)return 0;
    v->depth--;return 1;
}
static inline int probe_cs_delete(ProbeCSState *s,uint32_t p){
    ProbeCS *v=probe_cs_find(s,p);
    if(!v||v->depth)return 0;
    *v=(ProbeCS){0};return 1;
}
static inline void probe_sys_put32(unsigned char *p,uint32_t v){
    for(unsigned i=0;i<4;i++)p[i]=(unsigned char)(v>>(8u*i));
}
static inline void probe_system_info(unsigned char *p){
    // Guest x86, 4 KiB logical pages, one startup thread, 64 KiB allocation granularity.
    // This describes the restricted guest runtime, not the physical Apple CPU.
    memset(p,0,36);
    probe_sys_put32(p+4,4096);
    probe_sys_put32(p+8,0x10000);
    probe_sys_put32(p+12,0x7ffeffff);
    probe_sys_put32(p+16,1);
    probe_sys_put32(p+20,1);
    probe_sys_put32(p+24,586);
    probe_sys_put32(p+28,65536);
    p[32]=6;
}
