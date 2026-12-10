#pragma once
#include "host.h"

// Private boot probe only. Bounded logical heaps backed by the real guest allocator.
// Not a complete Win32 heap implementation; unsupported options fail explicitly.
#define PH_PROCESS 0x00F00000u
#define PH_BASE 0xFC100000u
#define PH_HEAPS 16u
#define PH_BLOCKS 128u
#define PH_MAX_BLOCK (8u*1024u*1024u)
#define PH_MAX_LIVE (32u*1024u*1024u)
#define PH_ZERO 8u
#define PH_IN_PLACE 16u
#define PH_NO_SERIALIZE 1u
typedef struct {uint32_t handle, maximum, live;} ProbeHeap;
typedef struct {uint32_t ptr, handle, size;} ProbeBlock;
static ProbeHeap ph_heaps[PH_HEAPS]={{PH_PROCESS,0,0}};
static ProbeBlock ph_blocks[PH_BLOCKS];
static uint32_t ph_live,ph_next_handle=PH_BASE;

static ProbeHeap *ph_find_heap(uint32_t h){
    if(h)for(unsigned i=0;i<PH_HEAPS;i++)if(ph_heaps[i].handle==h)return &ph_heaps[i];
    return NULL;
}
static ProbeBlock *ph_find_block(uint32_t h,uint32_t p){
    if(p)for(unsigned i=0;i<PH_BLOCKS;i++)if(ph_blocks[i].ptr==p&&ph_blocks[i].handle==h)return &ph_blocks[i];
    return NULL;
}
static uint32_t ph_create(uint32_t flags,uint32_t initial,uint32_t maximum,uint32_t *err){
    if((flags&~PH_NO_SERIALIZE)||initial>PH_MAX_LIVE||maximum>PH_MAX_LIVE||(maximum&&initial>maximum)){
        *err=87;return 0;
    }
    for(unsigned i=1;i<PH_HEAPS;i++)if(!ph_heaps[i].handle){
        if(ph_next_handle>=PH_BASE+0x100000u){*err=8;return 0;}
        uint32_t h=ph_next_handle++;
        ph_heaps[i]=(ProbeHeap){h,maximum,0};
        return h;
    }
    *err=8;return 0;
}
static int ph_room(ProbeHeap *h,uint32_t old,uint32_t n){
    return n<=PH_MAX_BLOCK&&old<=h->live&&old<=ph_live&&
        (uint64_t)ph_live-old+n<=PH_MAX_LIVE&&
        (!h->maximum||(uint64_t)h->live-old+n<=h->maximum);
}
static uint32_t ph_alloc(uint32_t handle,uint32_t flags,uint32_t n,uint32_t *err){
    ProbeHeap *h=ph_find_heap(handle);
    if(!h||(flags&~(PH_NO_SERIALIZE|PH_ZERO))){*err=87;return 0;}
    if(!n)n=1;
    if(!ph_room(h,0,n)){*err=8;return 0;}
    for(unsigned i=0;i<PH_BLOCKS;i++)if(!ph_blocks[i].ptr){
        uint32_t p=gmalloc(n);
        if(!p){*err=8;return 0;}
        if(flags&PH_ZERO)memset(MEM+p,0,n);
        ph_blocks[i]=(ProbeBlock){p,handle,n};h->live+=n;ph_live+=n;return p;
    }
    *err=8;return 0;
}
static uint32_t ph_free(uint32_t handle,uint32_t flags,uint32_t p,uint32_t *err){
    ProbeHeap *h=ph_find_heap(handle);ProbeBlock *b=ph_find_block(handle,p);
    if(!h||!b||(flags&~PH_NO_SERIALIZE)){*err=87;return 0;}
    gfree(p);h->live-=b->size;ph_live-=b->size;*b=(ProbeBlock){0};return 1;
}
static uint32_t ph_size(uint32_t handle,uint32_t flags,uint32_t p,uint32_t *err){
    ProbeBlock *b=ph_find_block(handle,p);
    if(!b||(flags&~PH_NO_SERIALIZE)){*err=87;return UINT32_MAX;}
    return gsize(p);
}
static uint32_t ph_realloc(uint32_t handle,uint32_t flags,uint32_t p,uint32_t n,uint32_t *err){
    ProbeHeap *h=ph_find_heap(handle);ProbeBlock *b=ph_find_block(handle,p);
    if(!h||!b||(flags&~(PH_NO_SERIALIZE|PH_ZERO|PH_IN_PLACE))){*err=87;return 0;}
    if(!n)n=1;
    uint32_t old=b->size;
    if(!ph_room(h,old,n)){*err=8;return 0;}
    if(n==old)return p;
    // The underlying allocator does not guarantee in-place resizing.
    if(flags&PH_IN_PLACE){*err=8;return 0;}
    uint32_t q=grealloc(p,n);
    if(!q){*err=8;return 0;}
    if((flags&PH_ZERO)&&n>old)memset(MEM+q+old,0,n-old);
    b->ptr=q;b->size=n;h->live=h->live-old+n;ph_live=ph_live-old+n;return q;
}
static uint32_t ph_destroy(uint32_t handle,uint32_t *err){
    ProbeHeap *h=ph_find_heap(handle);
    if(!h||handle==PH_PROCESS){*err=87;return 0;}
    for(unsigned i=0;i<PH_BLOCKS;i++)if(ph_blocks[i].ptr&&ph_blocks[i].handle==handle){
        gfree(ph_blocks[i].ptr);ph_live-=ph_blocks[i].size;ph_blocks[i]=(ProbeBlock){0};
    }
    *h=(ProbeHeap){0};return 1;
}
