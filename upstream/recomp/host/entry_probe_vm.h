#pragma once
#include "host.h"

// Single-threaded startup subset: committed, read/write, allocator-chosen regions.
// Never claim support for fixed addresses, reserve-only, executable pages or decommit.
#define PVM_LIMIT (32u*1024u*1024u)
#define PVM_BLOCK_LIMIT (8u*1024u*1024u)
#define PVM_SLOTS 32u
typedef struct {uint32_t base,size;} ProbeVmRegion;
static ProbeVmRegion pvm_regions[PVM_SLOTS];
static uint32_t pvm_total;
static int pvm_alloc_args(uint32_t address,uint32_t bytes,uint32_t type,uint32_t protect){
    return !address&&bytes&&bytes<=PVM_BLOCK_LIMIT&&type==0x3000u&&protect==4u;
}
static uint32_t pvm_alloc(uint32_t address,uint32_t bytes,uint32_t type,uint32_t protect,uint32_t *err){
    if(!pvm_alloc_args(address,bytes,type,protect)){*err=87;return 0;}
    uint32_t rounded=(bytes+4095u)&~4095u;
    if(rounded>PVM_LIMIT-pvm_total){*err=8;return 0;}
    for(unsigned i=0;i<PVM_SLOTS;i++)if(!pvm_regions[i].base){
        uint32_t p=gpages(rounded);
        if(!p){*err=8;return 0;}
        pvm_regions[i]=(ProbeVmRegion){p,rounded};pvm_total+=rounded;
        return p;
    }
    *err=8;return 0;
}
static uint32_t pvm_free(uint32_t address,uint32_t bytes,uint32_t type,uint32_t *err){
    if(!address||bytes||type!=0x8000u){*err=87;return 0;}
    for(unsigned i=0;i<PVM_SLOTS;i++)if(pvm_regions[i].base==address){
        // The underlying monotonic page arena cannot recycle these pages.
        // Drop logical ownership and clear content. Retain the cumulative budget.
        memset(MEM+address,0,pvm_regions[i].size);
        pvm_regions[i]=(ProbeVmRegion){0};return 1;
    }
    *err=487;return 0;
}
