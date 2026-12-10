#include "entry_probe_policy.h"
#include <assert.h>
#include <stdio.h>
uint8_t *MEM;
HostImport host_imports[MAX_IMPORTS];
int host_import_count;
static void dummy(CPU *c){(void)c;}
int main(void){
    uint8_t bytes[1024]={0};MEM=bytes;
    CPU cpu={0};SETREG(&cpu,R_ESP,512);
    host_import_count=3;
    host_imports[0]=(HostImport){"kernel32.dll","GetCurrentProcessId",dummy};
    host_imports[1]=(HostImport){"kernel32.dll","QueryPerformanceCounter",dummy};
    host_imports[2]=(HostImport){"steam_api.dll","GetCurrentProcessId",dummy};
    assert(entry_probe_import_permitted(&cpu,IMPORT_THUNK_BASE,256,768));
    P32(516,600);
    assert(entry_probe_import_permitted(&cpu,IMPORT_THUNK_BASE+4,256,768));
    P32(516,512);assert(!entry_probe_import_permitted(&cpu,IMPORT_THUNK_BASE+4,256,768));
    P32(516,765);assert(!entry_probe_import_permitted(&cpu,IMPORT_THUNK_BASE+4,256,768));
    assert(!entry_probe_import_permitted(&cpu,IMPORT_THUNK_BASE+8,256,768));
    assert(!entry_probe_import_permitted(&cpu,IMPORT_THUNK_BASE+1,256,768));
    assert(!entry_probe_import_permitted(&cpu,IMPORT_THUNK_BASE+12,256,768));
    puts("PASS: bounded startup query allowlist and protection rejection");
    return 0;
}
