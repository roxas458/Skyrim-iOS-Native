#pragma once
#include "host.h"
#include <strings.h>

// Bounded CRT startup observation. No license, module-loading, file,
// graphics or network functions. Unknown calls stop.
#define ENTRY_PROBE_MAX_IMPORTS 128u
#define ENTRY_PROBE_STARTUPINFO_SIZE 68u
enum { PROBE_NO_ARGS=0, PROBE_OUT64=1, PROBE_STARTUPINFO=2, PROBE_SCALAR=3, PROBE_THREE_ARGS=4, PROBE_FOUR_ARGS=5 };
static int entry_probe_import_kind(uint32_t address) {
    if(address<IMPORT_THUNK_BASE||(address-IMPORT_THUNK_BASE)%4||
       host_import_count<0||host_import_count>MAX_IMPORTS)return -1;
    unsigned index=(address-IMPORT_THUNK_BASE)/4;
    if(index>=(unsigned)host_import_count)return -1;
    const HostImport *h=&host_imports[index];
    if(!h->fn||strcasecmp(h->dll,"kernel32.dll"))return -1;
    if(!strcmp(h->name,"GetCurrentProcessId")||!strcmp(h->name,"GetCurrentThreadId")||
       !strcmp(h->name,"GetTickCount")||!strcmp(h->name,"GetLastError")||
       !strcmp(h->name,"GetCurrentProcess")||!strcmp(h->name,"GetCurrentThread")||
       !strcmp(h->name,"GetACP")||!strcmp(h->name,"GetOEMCP")||!strcmp(h->name,"GetProcessHeap")||
       !strcmp(h->name,"GetCommandLineA")||!strcmp(h->name,"GetCommandLineW"))return PROBE_NO_ARGS;
    if(!strcmp(h->name,"GetSystemTimeAsFileTime")||
       !strcmp(h->name,"QueryPerformanceCounter")||
       !strcmp(h->name,"QueryPerformanceFrequency"))return PROBE_OUT64;
    if(!strcmp(h->name,"GetStartupInfoA")||!strcmp(h->name,"GetStartupInfoW"))return PROBE_STARTUPINFO;
    if(!strcmp(h->name,"SetLastError")||!strcmp(h->name,"HeapDestroy"))return PROBE_SCALAR;
    if(!strcmp(h->name,"HeapCreate")||!strcmp(h->name,"HeapAlloc")||
       !strcmp(h->name,"HeapFree")||!strcmp(h->name,"HeapSize"))return PROBE_THREE_ARGS;
    if(!strcmp(h->name,"HeapReAlloc"))return PROBE_FOUR_ARGS;
    return -1;
}

static int entry_probe_import_permitted(CPU *c,uint32_t address,uint32_t bottom,uint32_t top){
    int kind=entry_probe_import_kind(address);
    if(!c||!MEM||kind<0||bottom>=top)return 0;
    uint32_t sp=REG(c,R_ESP);
    unsigned frame=kind==PROBE_NO_ARGS?4u:kind==PROBE_THREE_ARGS?16u:kind==PROBE_FOUR_ARGS?20u:8u;
    if(sp<bottom||(uint64_t)sp+frame>top)return 0;
    unsigned size=kind==PROBE_OUT64?8u:kind==PROBE_STARTUPINFO?ENTRY_PROBE_STARTUPINFO_SIZE:0u;
    if(size){
        uint32_t out=G32(sp+4);
        // Output must stay inside the allocated stack, away from the active call frame.
        if(!out||out<bottom||(uint64_t)out+size>top)return 0;
        if((uint64_t)out+size>sp&&out<(uint64_t)sp+frame)return 0;
    }
    return 1;
}
