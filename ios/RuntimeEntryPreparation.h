#pragma once
#include "NativeImportBinding.h"
#include <unistd.h>

extern int host_run_guest(CPU *,uint32_t);
extern int rt_has_fn(uint32_t);

typedef struct {
    unsigned tested, passed, failed;
    int entry_present, stack_prepared;
} RuntimeEntryResult;

// Only exercise explicitly allowlisted, read-only OS shims.
// The game's entry point and authentication imports are never invoked.
static int runtime_test_import(const NativeImportSlot *slot, CPU *cpu,
                               uint32_t teb, uint32_t expected) {
    uint32_t thunk=G32(slot->address);
    if(thunk<IMPORT_THUNK_BASE || (thunk-IMPORT_THUNK_BASE)%4u)return 0;
    unsigned index=(thunk-IMPORT_THUNK_BASE)/4u;
    if(index>=(unsigned)host_import_count)return 0;
    HostImport *entry=&host_imports[index];
    if(!entry->fn||strcmp(entry->dll,slot->dll)||strcmp(entry->name,slot->name))return 0;
    uint32_t sp=REG(cpu,R_ESP),bottom=G32(teb+8),top=G32(teb+4);
    if(sp<bottom||sp-bottom<4||sp>=top)return 0;
    CPU scratch=*cpu;
    uint32_t saved=G32(sp-4);
    P32(sp-4,HOST_EXIT_THUNK);SETREG(&scratch,R_ESP,sp-4);
    int rc=host_run_guest(&scratch,thunk);
    int pass=!rc&&REG(&scratch,R_ESP)==sp&&REG(&scratch,R_EAX)==expected;
    P32(sp-4,saved);
    return pass;
}

static RuntimeEntryResult runtime_prepare_entry(const NativeImportSlot *slots,size_t count,
                                                CPU *cpu,uint32_t entry) {
    RuntimeEntryResult r={0};
    if(!MEM||!cpu||count>MAX_IMPORTS||host_import_count<0||host_import_count>MAX_IMPORTS)return r;
    r.entry_present=rt_has_fn(entry)!=0;
    uint32_t teb=REG(cpu,272),sp=REG(cpu,R_ESP);
    if(!teb||teb>0xfffffff0u||G32(teb+0x18)!=teb)return r;
    uint32_t bottom=G32(teb+8),top=G32(teb+4);
    if(sp<bottom||sp-bottom<4||sp>=top)return r;
    // Verify the initial return slot on a scratch frame, then restore it.
    // This is preparation only, not a call into the original engine.
    CPU scratch=*cpu;
    uint32_t saved=G32(sp-4);
    P32(sp-4,HOST_EXIT_THUNK);SETREG(&scratch,R_ESP,sp-4);
    r.stack_prepared=REG(&scratch,R_ESP)==sp-4&&G32(sp-4)==HOST_EXIT_THUNK;
    P32(sp-4,saved);
    for(size_t i=0;i<count;i++){
        const NativeImportSlot *s=&slots[i];
        if(strcasecmp(s->dll,"kernel32.dll"))continue;
        uint32_t expected;
        if(!strcmp(s->name,"GetCurrentProcessId"))expected=(uint32_t)getpid();
        else if(!strcmp(s->name,"GetCurrentThreadId"))expected=G32(teb+0x24);
        else continue;
        r.tested++;
        if(runtime_test_import(s,cpu,teb,expected))r.passed++;
        else r.failed++;
    }
    return r;
}
