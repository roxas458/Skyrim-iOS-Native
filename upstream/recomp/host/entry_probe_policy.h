#pragma once
#include "host.h"
#include <strings.h>

// Limited startup observation: only real time/process queries, not license,
// module-loading, file, graphics or network functions. Unknown calls stop.
static int entry_probe_import_kind(uint32_t address) {
    if(address<IMPORT_THUNK_BASE||(address-IMPORT_THUNK_BASE)%4||
       host_import_count<0||host_import_count>MAX_IMPORTS)return -1;
    unsigned index=(address-IMPORT_THUNK_BASE)/4;
    if(index>=(unsigned)host_import_count)return -1;
    const HostImport *h=&host_imports[index];
    if(!h->fn||strcasecmp(h->dll,"kernel32.dll"))return -1;
    if(!strcmp(h->name,"GetCurrentProcessId")||!strcmp(h->name,"GetCurrentThreadId")||
       !strcmp(h->name,"GetTickCount"))return 0;
    if(!strcmp(h->name,"GetSystemTimeAsFileTime")||
       !strcmp(h->name,"QueryPerformanceCounter")||
       !strcmp(h->name,"QueryPerformanceFrequency"))return 1;
    return -1;
}

static int entry_probe_import_permitted(CPU *c,uint32_t address,uint32_t bottom,uint32_t top){
    int kind=entry_probe_import_kind(address);
    if(!c||!MEM||kind<0||bottom>=top)return 0;
    uint32_t sp=REG(c,R_ESP);
    if(sp<bottom||(uint64_t)sp+4u+4u*(unsigned)kind>top)return 0;
    if(kind==1){
        uint32_t out=G32(sp+4);
        // Initial CRT time/counter outputs must reside in the prepared stack.
        if(out<bottom||(uint64_t)out+8>top)return 0;
        if((uint64_t)out+8>sp&&out<(uint64_t)sp+8)return 0;
    }
    return 1;
}
