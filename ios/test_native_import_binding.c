#include "NativeImportBinding.h"
#include <assert.h>
uint8_t *MEM;
HostImport host_imports[MAX_IMPORTS];
int host_import_count;
static unsigned resolved;
static void fixture(CPU *cpu){(void)cpu;}
ShimFn host_find_shim(const char *dll,const char *name){
    resolved++;
    assert(strncasecmp(dll,"steam_api",9)!=0);
    return strcmp(name,"Missing")?fixture:NULL;
}
int main(void){
    uint8_t memory[256]={0};MEM=memory;
    NativeImportSlot slots[]={{32,"kernel32.dll","FixtureA"},{36,"steam_api.dll","Protected"},{40,"user32.dll","FixtureB"}};
    P32(32,11);P32(36,22);P32(40,33);
    NativeBindingResult r=native_bind_imports(slots,3,16,128);
    assert(r.verified&&r.bound==2&&r.protected_count==1&&resolved==2);
    assert(G32(32)==IMPORT_THUNK_BASE&&G32(36)==22&&G32(40)==IMPORT_THUNK_BASE+4);
    assert(host_import_count==2&&host_imports[1].fn==fixture);
    assert(!native_bind_imports(slots,3,16,128).verified);
    host_import_count=0;P32(32,11);P32(40,33);
    slots[2].name="Missing";
    r=native_bind_imports(slots,3,16,128);
    assert(!r.verified&&r.missing==1&&host_import_count==0&&G32(32)==11&&G32(36)==22&&G32(40)==33);
    slots[2].name="FixtureB";slots[2].address=34;
    assert(!native_bind_imports(slots,3,16,128).verified&&host_import_count==0);
    slots[2].address=144;
    assert(!native_bind_imports(slots,3,16,128).verified&&host_import_count==0);
    puts("PASS: native binding, protected slots, missing imports, overlap and bounds");
    return 0;
}
