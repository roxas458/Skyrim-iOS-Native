#include "RuntimeEntryPreparation.h"
#include <assert.h>
uint8_t *MEM;
HostImport host_imports[MAX_IMPORTS];
int host_import_count;
static unsigned calls;
static void fixture(CPU *c){RET(c,(uint32_t)getpid(),0);}
ShimFn host_find_shim(const char *dll,const char *name){
    return !strcmp(dll,"kernel32.dll")&&!strcmp(name,"GetCurrentProcessId")?fixture:NULL;
}
int rt_has_fn(uint32_t entry){return entry==0x401000u;}
int host_run_guest(CPU *c,uint32_t thunk){
    assert(thunk==IMPORT_THUNK_BASE);calls++;
    host_imports[0].fn(c);return 0;
}
int main(void){
    uint8_t memory[512]={0};MEM=memory;
    CPU cpu={0};
    P32(100+0x18,100);P32(100+4,480);P32(100+8,256);P32(100+0x24,7);
    SETREG(&cpu,272,100);SETREG(&cpu,R_ESP,448);P32(444,0x12345678);
    NativeImportSlot slots[]={{32,"kernel32.dll","GetCurrentProcessId"},{36,"steam_api.dll","Protected"}};
    P32(36,0x88);
    NativeBindingResult b=native_bind_imports(slots,2,16,64);
    assert(b.verified);
    RuntimeEntryResult r=runtime_prepare_entry(slots,2,&cpu,0x401000);
    assert(r.entry_present&&r.stack_prepared&&r.tested==1&&r.passed==1&&r.failed==0&&calls==1);
    assert(G32(444)==0x12345678&&REG(&cpu,R_ESP)==448&&G32(36)==0x88);
    P32(32,IMPORT_THUNK_BASE+4);
    r=runtime_prepare_entry(slots,2,&cpu,0x401000);
    assert(r.tested==1&&r.failed==1&&calls==1);
    SETREG(&cpu,R_ESP,256);
    r=runtime_prepare_entry(slots,2,&cpu,0x401000);
    assert(!r.stack_prepared&&r.tested==0&&calls==1);
    puts("PASS: allowlisted runtime calls, stack restoration and invalid thunk rejection");
    return 0;
}
