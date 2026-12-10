#include "entry_probe_policy.h"
#include <assert.h>
#include <stdio.h>
#include <sys/mman.h>
#include "entry_probe_heap.h"
#include "entry_probe_vm.h"
#include "entry_probe_pointer.h"
#include "entry_probe_sync.h"
// Compile the actual guest allocator into the standalone regression binary.
#include "../upstream/recomp/host/gheap.c"
uint8_t *MEM;
HostImport host_imports[MAX_IMPORTS];
int host_import_count;
static void dummy(CPU *c){(void)c;}
static int permitted(CPU *c,unsigned i){return entry_probe_import_permitted(c,IMPORT_THUNK_BASE+4*i,256,768);}
static void test_heap(void){
    uint8_t *guest=mmap(NULL,1ull<<32,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANON,-1,0);
    assert(guest!=MAP_FAILED);MEM=guest;
    uint32_t err=0,h=ph_create(0,4096,65536,&err),other=ph_create(0,0,0,&err);
    assert(h&&other&&h!=other&&h!=PH_PROCESS);
    assert(!ph_create(0,8192,4096,&err)&&err==87);
    assert(!ph_create(0x40000,0,0,&err)&&err==87);
    uint32_t p=ph_alloc(h,PH_ZERO,24,&err);assert(p&&ph_size(h,0,p,&err)==24);
    for(unsigned i=0;i<24;i++){assert(MEM[p+i]==0);MEM[p+i]=0x5a;}
    assert(!ph_free(other,0,p,&err)&&err==87);
    assert(!ph_free(h,0,p+1,&err)&&err==87);
    assert(ph_size(other,0,p,&err)==UINT32_MAX);
    assert(!ph_alloc(h,0,65536,&err)&&err==8);
    assert(!ph_realloc(h,PH_IN_PLACE,p,128,&err)&&err==8);
    assert(ph_size(h,0,p,&err)==24);
    uint32_t q=ph_realloc(h,PH_ZERO,p,128,&err);assert(q&&ph_size(h,0,q,&err)==128);
    for(unsigned i=0;i<24;i++)assert(MEM[q+i]==0x5a);
    for(unsigned i=24;i<128;i++)assert(MEM[q+i]==0);
    assert(ph_free(h,0,q,&err));assert(!ph_free(h,0,q,&err)&&err==87);
    assert(ph_alloc(h,0,8,&err));assert(ph_destroy(h,&err));
    assert(!ph_alloc(h,0,8,&err)&&err==87);
    assert(!ph_destroy(PH_PROCESS,&err)&&err==87);
    assert(!ph_alloc(other,0,PH_MAX_BLOCK+1,&err)&&err==8);
    assert(ph_destroy(other,&err));assert(ph_live==0);
    uint32_t v=pvm_alloc(0,4097,0x3000,4,&err);assert(v&&!(v&4095u));
    for(unsigned i=0;i<8192;i++)assert(MEM[v+i]==0);
    MEM[v]=0x42;
    assert(!pvm_free(v,4096,0x8000,&err)&&err==87);
    assert(!pvm_free(v+4096,0,0x8000,&err)&&err==487);
    assert(pvm_free(v,0,0x8000,&err)&&MEM[v]==0);
    assert(!pvm_free(v,0,0x8000,&err)&&err==487);
    assert(!pvm_alloc(0,4096,0x2000,4,&err)&&err==87);
    assert(!pvm_alloc(0,4096,0x3000,0x40,&err)&&err==87);
    assert(!pvm_alloc(0,PVM_BLOCK_LIMIT+1,0x3000,4,&err)&&err==87);
    assert(!munmap(guest,1ull<<32));MEM=NULL;
}
static void test_pointer(void){
    const uint32_t values[]={0,1,0xffffffffu,0x80000000u,0x00401000u,0xfee00000u};
    for(unsigned r=0;r<32;r++){
        uint32_t cookie=0xa5bcd000u|r;
        for(unsigned i=0;i<sizeof values/sizeof values[0];i++){
            uint32_t p=values[i],e=probe_encode_pointer(p,cookie);
            assert(probe_decode_pointer(e,cookie)==p);
            assert(probe_encode_pointer(probe_decode_pointer(p,cookie),cookie)==p);
        }
        assert(probe_encode_pointer(0,cookie)!=0);
    }
}
static void test_version(void){
    unsigned char bytes[286];memset(bytes,0xa5,sizeof bytes);
    assert(probe_version_fill(bytes+1,284,1));
    assert(bytes[0]==0xa5&&bytes[285]==0xa5);
    assert(bytes[1+4]==5&&bytes[1+8]==1&&bytes[1+20]=='S'&&bytes[1+21]==0);
    assert(bytes[1+276]==2&&bytes[1+282]==1);
    assert(!probe_version_fill(bytes+1,283,1));
    assert(probe_version_fill(bytes+1,156,0)&&bytes[1+21]=='e');
}
static void test_sync(void){
    ProbeCSState s={0};
    assert(!probe_cs_enter(&s,100));assert(probe_cs_init(&s,100));
    assert(!probe_cs_init(&s,100));assert(probe_cs_enter(&s,100));assert(probe_cs_enter(&s,100));
    assert(!probe_cs_delete(&s,100));assert(probe_cs_leave(&s,100));assert(probe_cs_leave(&s,100));
    assert(!probe_cs_leave(&s,100));assert(probe_cs_delete(&s,100));assert(!probe_cs_enter(&s,100));
    unsigned char out[38];memset(out,0xaa,sizeof out);probe_system_info(out+1);
    assert(out[0]==0xaa&&out[37]==0xaa&&out[6]==16&&out[21]==1);
}
static void test_text(void){
    for(unsigned i=0;i<256;i++){
        int used=0;
        assert(probe_cp1252_encode(probe_cp1252_decode((uint8_t)i),'?',&used)==i&&!used);
    }
    assert(probe_cp1252_decode(0x80)==0x20ac);
    int used=0;assert(probe_cp1252_encode(0x0410,'?',&used)=='?'&&used);
    assert(probe_text_overlap(100,4,103,2));
    assert(!probe_text_overlap(100,4,104,2));
}
int main(void){
    test_pointer();test_version();test_sync();test_text();
    uint8_t bytes[1024]={0};MEM=bytes;
    CPU cpu={0};SETREG(&cpu,R_ESP,512);
    const char *names[]={"GetCurrentProcessId","QueryPerformanceCounter","GetStartupInfoA","GetStartupInfoW",
        "GetLastError","SetLastError","GetACP","GetOEMCP","GetCurrentProcess","GetCurrentThread","GetProcAddress","GetStartupInfoA","GetStartupInfoA",
        "HeapCreate","HeapAlloc","HeapFree","HeapSize","HeapReAlloc","HeapDestroy","GetProcessHeap","GetCommandLineA","GetCommandLineW","VirtualAlloc","LoadLibraryA",
        "GetModuleHandleA","GetModuleHandleW","GetModuleFileNameA","GetModuleFileNameW",
        "GetSystemDirectoryW","GetCPInfo","TlsAlloc","TlsGetValue","TlsSetValue","TlsFree",
        "FlsAlloc","FlsFree","FlsGetValue","FlsSetValue","GetEnvironmentStringsW","FreeEnvironmentStringsW","VirtualFree","GetVersionExA","GetVersionExW","GetSystemInfo","InitializeCriticalSection","InitializeCriticalSectionEx","InterlockedCompareExchange","MultiByteToWideChar","WideCharToMultiByte","GetStdHandle","GetFileType","GetCurrentDirectoryA","GetCurrentDirectoryW","GetUserDefaultLCID","GetUserDefaultLangID","GetConsoleCP","GetConsoleOutputCP","IsProcessorFeaturePresent","SetHandleCount"};
    host_import_count=sizeof names/sizeof names[0];
    for(int i=0;i<host_import_count;i++){
        snprintf(host_imports[i].dll,sizeof host_imports[i].dll,"%s",i==11?"steam_api.dll":"kernel32.dll");
        snprintf(host_imports[i].name,sizeof host_imports[i].name,"%s",names[i]);
        host_imports[i].fn=i==12?NULL:dummy;
    }
    assert(permitted(&cpu,0));
    P32(516,600);
    assert(permitted(&cpu,1));
    P32(516,512);assert(!permitted(&cpu,1));
    P32(516,765);assert(!permitted(&cpu,1));
    for(unsigned i=2;i<=3;i++){
        P32(516,600);assert(permitted(&cpu,i));
        P32(516,700);assert(permitted(&cpu,i)); // exact upper boundary
        P32(516,701);assert(!permitted(&cpu,i));
        P32(516,256);assert(permitted(&cpu,i));
        P32(516,255);assert(!permitted(&cpu,i));
        P32(516,444);assert(permitted(&cpu,i)); // ends at call frame
        P32(516,445);assert(!permitted(&cpu,i));
        P32(516,516);assert(!permitted(&cpu,i));
        P32(516,520);assert(permitted(&cpu,i));
        P32(516,0);assert(!permitted(&cpu,i));
        P32(516,0xfffffff0u);assert(!permitted(&cpu,i));
    }
    for(unsigned i=4;i<=9;i++)assert(permitted(&cpu,i));
    for(unsigned i=10;i<=12;i++)assert(!permitted(&cpu,i));
    for(unsigned i=13;i<=21;i++)assert(permitted(&cpu,i));
    for(unsigned i=22;i<=23;i++)assert(!permitted(&cpu,i));
    assert(!permitted(&cpu,59));
    P32(516,(uint32_t)-10);assert(permitted(&cpu,49));
    P32(516,0);assert(!permitted(&cpu,49));
    P32(516,0x10);assert(permitted(&cpu,50));
    P32(516,0x13);assert(!permitted(&cpu,50));
    P32(516,32);P32(520,600);
    assert(permitted(&cpu,51));assert(permitted(&cpu,52));
    P32(520,510);assert(!permitted(&cpu,51));
    P32(516,0);P32(520,0);assert(permitted(&cpu,52));
    for(unsigned i=53;i<=58;i++)assert(permitted(&cpu,i));
    P32(516,1252);P32(520,0);P32(524,300);P32(528,2);P32(532,600);P32(536,2);
    assert(permitted(&cpu,47));assert(permitted(&cpu,48));
    P32(532,300);assert(!permitted(&cpu,47));assert(!permitted(&cpu,48));
    P32(532,600);P32(536,0);assert(permitted(&cpu,47));
    P32(516,65001);assert(!permitted(&cpu,47));
    P32(516,1252);P32(528,0);assert(!permitted(&cpu,47));
    P32(528,0xffffffffu);bytes[300]=0x80;bytes[301]=0;assert(permitted(&cpu,47));
    P32(528,2);P32(536,2);P32(544,600);assert(!permitted(&cpu,48));P32(544,0);
    P32(520,0);
    P32(516,600);assert(permitted(&cpu,43));assert(permitted(&cpu,44));
    P32(524,1);assert(!permitted(&cpu,45));P32(524,0);assert(permitted(&cpu,45));
    assert(permitted(&cpu,46));
    P32(516,601);assert(!permitted(&cpu,46));
    entry_probe_set_image(32,128);assert(entry_probe_add_writable(48,80));assert(entry_probe_add_writable(84,128));
    P32(516,48);assert(permitted(&cpu,44));
    P32(516,64);assert(!permitted(&cpu,44)); /* crosses excluded region */
    P32(516,80);assert(!permitted(&cpu,46));
    P32(516,84);assert(permitted(&cpu,46));
    entry_probe_set_image(0,0);
    P32(516,256);P32(256,148);assert(permitted(&cpu,41));
    P32(256,276);assert(!permitted(&cpu,42)); /* overlaps active frame */
    P32(516,530);P32(530,276);assert(!permitted(&cpu,42));
    P32(516,232);assert(!permitted(&cpu,41));
    entry_probe_set_image(32,128);
    memcpy(bytes+32,"kernel32.dll",13);
    for(unsigned i=0;i<13;i++)bytes[64+i*2]=(uint8_t)"kernel32.dll"[i];
    P32(516,32);assert(permitted(&cpu,24));
    P32(516,64);assert(permitted(&cpu,25));
    P32(516,0);assert(permitted(&cpu,25));
    P32(516,160);assert(!permitted(&cpu,25));
    memcpy(bytes+96,"steam_api.dll",14);
    P32(516,96);assert(!permitted(&cpu,24));
    memcpy(bytes+96,"GetLastError",13);
    P32(516,ENTRY_PROBE_KERNEL32);P32(520,96);assert(permitted(&cpu,10));
    // Lookup of an approved function not present in the static import table.
    memcpy(bytes+96,"GetEnvironmentStringsA",23);assert(permitted(&cpu,10));
    memcpy(bytes+96,"EncodePointer",14);assert(permitted(&cpu,10));
    memcpy(bytes+96,"DecodePointer",14);assert(permitted(&cpu,10));
    assert(entry_probe_name_kind("EncodePointer")==PROBE_SCALAR);
    assert(entry_probe_name_kind("DecodePointer")==PROBE_SCALAR);
    memcpy(bytes+96,"SteamAPI_Init",14);assert(!permitted(&cpu,10));
    memcpy(bytes+96,"LoadLibraryA",13);assert(!permitted(&cpu,10));
    P32(516,0);P32(520,4096);P32(524,0x3000);P32(528,4);
    assert(permitted(&cpu,22));P32(528,0x40);assert(!permitted(&cpu,22));
    P32(516,0x40000000);P32(520,0);P32(524,0x8000);assert(permitted(&cpu,40));
    P32(520,4096);assert(!permitted(&cpu,40));
    P32(516,0);assert(permitted(&cpu,34));P32(516,0x400000);assert(!permitted(&cpu,34));
    P32(516,64);assert(permitted(&cpu,34)); /* resolver additionally checks native body */
    for(unsigned i=35;i<=39;i++)assert(permitted(&cpu,i));
    P32(516,0);P32(520,600);P32(524,32);
    assert(permitted(&cpu,26));assert(permitted(&cpu,27));
    P32(524,100);assert(!permitted(&cpu,27));
    P32(516,600);P32(520,32);assert(permitted(&cpu,28));
    P32(516,1252);P32(520,600);assert(permitted(&cpu,29));
    P32(516,65001);assert(!permitted(&cpu,29));
    for(unsigned i=30;i<=33;i++)assert(permitted(&cpu,i));
    entry_probe_set_image(0,0);
    SETREG(&cpu,R_ESP,752);assert(permitted(&cpu,13));assert(!permitted(&cpu,17));
    SETREG(&cpu,R_ESP,748);assert(permitted(&cpu,17));
    SETREG(&cpu,R_ESP,756);assert(!permitted(&cpu,13));assert(permitted(&cpu,18));
    SETREG(&cpu,R_ESP,512);
    assert(!entry_probe_import_permitted(&cpu,IMPORT_THUNK_BASE+1,256,768));
    SETREG(&cpu,R_ESP,764);assert(permitted(&cpu,0));assert(!permitted(&cpu,2));assert(!permitted(&cpu,5));
    SETREG(&cpu,R_ESP,0xfffffffcu);assert(!permitted(&cpu,0));
    test_heap();
    puts("PASS: dynamic export policy, FLS subset, guest heap and committed virtual memory regression");
    return 0;
}
