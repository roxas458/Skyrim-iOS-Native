#pragma once
#include "host.h"
#include <stdio.h>
#include <strings.h>

typedef struct { uint32_t address; const char *dll,*name; } NativeImportSlot;
typedef struct { unsigned bound, missing, protected_count; int verified; } NativeBindingResult;

// Preparation only, called before guest execution on a single thread.
// Do not resolve or rewrite Steam imports. No license or API behavior is emulated.
static NativeBindingResult native_bind_imports(const NativeImportSlot *slots, size_t count,
                                                uint32_t base, uint32_t size) {
    NativeBindingResult result={0};
    ShimFn candidates[MAX_IMPORTS]={0};
    uint32_t prior[MAX_IMPORTS]={0};
    if(!MEM || host_import_count!=0 || count>MAX_IMPORTS || size<4 ||
       (uint64_t)base+size>0x100000000ull) return result;
    for(size_t i=0;i<count;i++){
        const NativeImportSlot *s=&slots[i];
        if(!s->dll||!s->name||s->address<base||(uint64_t)s->address+4>(uint64_t)base+size||
           strlen(s->dll)>=sizeof host_imports[0].dll || strlen(s->name)>=sizeof host_imports[0].name)
            return result;
        for(size_t j=0;j<i;j++)
            if((uint64_t)slots[j].address+4>s->address && (uint64_t)s->address+4>slots[j].address)
                return result;
        prior[i]=G32(s->address);
        if(!strncasecmp(s->dll,"steam_api",9)){result.protected_count++;continue;}
        candidates[i]=host_find_shim(s->dll,s->name);
        if(!candidates[i])result.missing++;
    }
    if(result.missing)return result;
    for(size_t i=0;i<count;i++){
        if(!candidates[i])continue;
        unsigned index=(unsigned)host_import_count++;
        HostImport *entry=&host_imports[index];
        snprintf(entry->dll,sizeof entry->dll,"%s",slots[i].dll);
        snprintf(entry->name,sizeof entry->name,"%s",slots[i].name);
        entry->fn=candidates[i];
        P32(slots[i].address,IMPORT_THUNK_BASE+4u*index);
        result.bound++;
    }
    unsigned index=0;
    for(size_t i=0;i<count;i++){
        if(!candidates[i]){
            if(G32(slots[i].address)!=prior[i])goto rollback;
            continue;
        }
        HostImport *entry=&host_imports[index];
        if(G32(slots[i].address)!=IMPORT_THUNK_BASE+4u*index ||
           entry->fn!=candidates[i] || strcmp(entry->dll,slots[i].dll) ||
           strcmp(entry->name,slots[i].name))goto rollback;
        index++;
    }
    if(index!=(unsigned)host_import_count)goto rollback;
    result.verified=1;
    return result;
rollback:
    for(size_t i=0;i<count;i++)if(candidates[i])P32(slots[i].address,prior[i]);
    memset(host_imports,0,(size_t)host_import_count*sizeof host_imports[0]);
    host_import_count=0;result.bound=0;
    return result;
}
