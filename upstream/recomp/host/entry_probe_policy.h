#pragma once
#include "host.h"
#include <strings.h>
#include "entry_probe_version.h"
#include "entry_probe_text.h"

// Bounded CRT startup observation. No license, module-loading, file,
// graphics or network functions. Unknown calls stop.
#define ENTRY_PROBE_MAX_IMPORTS 512u
#define ENTRY_PROBE_STARTUPINFO_SIZE 68u
#define ENTRY_PROBE_KERNEL32 0xFD000000u
typedef struct {uint32_t start,end;} ProbeWriteRange;
static ProbeWriteRange probe_write_ranges[256];
static unsigned probe_write_count;
static uint32_t probe_image_lo;
static uint64_t probe_image_hi;
static void entry_probe_set_image(uint32_t base,uint32_t size){
    probe_write_count=0;
    probe_image_lo=base;
    probe_image_hi=(uint64_t)base+size;
    if(!base||!size||probe_image_hi>0x100000000ull)probe_image_lo=0,probe_image_hi=0;
}
static int entry_probe_add_writable(uint32_t start,uint32_t end){
    if(!probe_image_lo||start<probe_image_lo||end<=start||(uint64_t)end>probe_image_hi||probe_write_count>=256)return 0;
    probe_write_ranges[probe_write_count++]=(ProbeWriteRange){start,end};return 1;
}
static int entry_probe_readable(uint32_t p,uint64_t n,uint32_t bottom,uint32_t top){
    uint64_t end=(uint64_t)p+n;
    return p&&n&&end<=0x100000000ull&&
        ((p>=bottom&&end<=top)||(probe_image_lo&&p>=probe_image_lo&&end<=probe_image_hi));
}
static int entry_probe_string(uint32_t p,int wide,uint32_t bottom,uint32_t top,char *out,unsigned cap){
    if(!p||!out||!cap)return 0;
    for(unsigned i=0;i<cap;i++){
        uint64_t pos=(uint64_t)p+i*(wide?2u:1u);
        if(pos>UINT32_MAX||!entry_probe_readable((uint32_t)pos,wide?2u:1u,bottom,top))return 0;
        uint16_t ch=MEM[pos];if(wide)ch|=(uint16_t)MEM[pos+1]<<8;
        if(ch>127)return 0;
        out[i]=(char)ch;if(!ch)return 1;
    }
    return 0;
}
static int entry_probe_stack_out(uint32_t p,uint64_t n,uint32_t bottom,uint32_t top,uint32_t sp,unsigned frame){
    return p&&n&&p>=bottom&&(uint64_t)p+n<=top&&
        !((uint64_t)p+n>sp&&p<(uint64_t)sp+frame);
}
static int entry_probe_write_out(uint32_t p,uint64_t n,uint32_t bottom,uint32_t top,uint32_t sp,unsigned frame){
    if(entry_probe_stack_out(p,n,bottom,top,sp,frame))return 1;
    if(!p||!n||(uint64_t)p+n>0x100000000ull)return 0;
    for(unsigned i=0;i<probe_write_count;i++)
        if(p>=probe_write_ranges[i].start&&(uint64_t)p+n<=probe_write_ranges[i].end)return 1;
    return 0;
}
enum { PROBE_NO_ARGS=0, PROBE_OUT64=1, PROBE_STARTUPINFO=2, PROBE_SCALAR=3, PROBE_THREE_ARGS=4, PROBE_FOUR_ARGS=5, PROBE_TWO_ARGS=6, PROBE_MODULE_A=7, PROBE_MODULE_W=8, PROBE_PROC=9, PROBE_FILENAME_A=10, PROBE_FILENAME_W=11, PROBE_SYSDIR=12, PROBE_CPINFO=13, PROBE_FLS_ALLOC=14, PROBE_VM_ALLOC=15, PROBE_VM_FREE=16, PROBE_VERSION_A=17, PROBE_VERSION_W=18, PROBE_SYSINFO=19, PROBE_CS1=20, PROBE_CS2=21, PROBE_CS3=22, PROBE_SLIST=23, PROBE_ATOMIC1=24, PROBE_ATOMIC2=25, PROBE_ATOMIC3=26, PROBE_MB2W=27, PROBE_W2MB=28, PROBE_STD_HANDLE=29, PROBE_FILE_TYPE=30, PROBE_CWD_A=31, PROBE_CWD_W=32 };
static int entry_probe_name_kind(const char *name){
    if(!name||!*name)return -1;
    if(!strcmp(name,"GetCurrentProcessId")||!strcmp(name,"GetCurrentThreadId")||
       !strcmp(name,"GetTickCount")||!strcmp(name,"GetLastError")||
       !strcmp(name,"GetCurrentProcess")||!strcmp(name,"GetCurrentThread")||
       !strcmp(name,"GetACP")||!strcmp(name,"GetOEMCP")||!strcmp(name,"GetProcessHeap")||
       !strcmp(name,"GetCommandLineA")||!strcmp(name,"GetCommandLineW")||!strcmp(name,"TlsAlloc")||!strcmp(name,"GetEnvironmentStrings")||
       !strcmp(name,"GetEnvironmentStringsA")||!strcmp(name,"GetEnvironmentStringsW")||
       !strcmp(name,"GetVersion")||!strcmp(name,"GetUserDefaultLCID")||
       !strcmp(name,"GetUserDefaultLangID")||!strcmp(name,"GetConsoleCP")||
       !strcmp(name,"GetConsoleOutputCP"))return PROBE_NO_ARGS;
    if(!strcmp(name,"GetSystemTimeAsFileTime")||
       !strcmp(name,"QueryPerformanceCounter")||
       !strcmp(name,"QueryPerformanceFrequency"))return PROBE_OUT64;
    if(!strcmp(name,"GetStartupInfoA")||!strcmp(name,"GetStartupInfoW"))return PROBE_STARTUPINFO;
    if(!strcmp(name,"SetLastError")||!strcmp(name,"HeapDestroy")||
       !strcmp(name,"TlsFree")||!strcmp(name,"TlsGetValue")||!strcmp(name,"FlsFree")||
       !strcmp(name,"FlsGetValue")||!strcmp(name,"FreeEnvironmentStringsA")||
       !strcmp(name,"FreeEnvironmentStringsW")||!strcmp(name,"IsValidCodePage")||
       !strcmp(name,"EncodePointer")||!strcmp(name,"DecodePointer")||
       !strcmp(name,"SetHandleCount")||!strcmp(name,"IsProcessorFeaturePresent"))return PROBE_SCALAR;
    if(!strcmp(name,"GetStdHandle"))return PROBE_STD_HANDLE;
    if(!strcmp(name,"GetFileType"))return PROBE_FILE_TYPE;
    if(!strcmp(name,"GetCurrentDirectoryA"))return PROBE_CWD_A;
    if(!strcmp(name,"GetCurrentDirectoryW"))return PROBE_CWD_W;
    if(!strcmp(name,"TlsSetValue")||!strcmp(name,"FlsSetValue"))return PROBE_TWO_ARGS;
    if(!strcmp(name,"FlsAlloc"))return PROBE_FLS_ALLOC;
    if(!strcmp(name,"VirtualAlloc"))return PROBE_VM_ALLOC;
    if(!strcmp(name,"VirtualFree"))return PROBE_VM_FREE;
    if(!strcmp(name,"GetModuleHandleA"))return PROBE_MODULE_A;
    if(!strcmp(name,"GetModuleHandleW"))return PROBE_MODULE_W;
    if(!strcmp(name,"GetProcAddress"))return PROBE_PROC;
    if(!strcmp(name,"GetModuleFileNameA"))return PROBE_FILENAME_A;
    if(!strcmp(name,"GetModuleFileNameW"))return PROBE_FILENAME_W;
    if(!strcmp(name,"GetSystemDirectoryW"))return PROBE_SYSDIR;
    if(!strcmp(name,"GetCPInfo"))return PROBE_CPINFO;
    if(!strcmp(name,"GetVersionExA"))return PROBE_VERSION_A;
    if(!strcmp(name,"GetVersionExW"))return PROBE_VERSION_W;
    if(!strcmp(name,"GetSystemInfo")||!strcmp(name,"GetNativeSystemInfo"))return PROBE_SYSINFO;
    if(!strcmp(name,"InitializeCriticalSection")||!strcmp(name,"DeleteCriticalSection")||
       !strcmp(name,"EnterCriticalSection")||!strcmp(name,"LeaveCriticalSection")||
       !strcmp(name,"TryEnterCriticalSection"))return PROBE_CS1;
    if(!strcmp(name,"InitializeCriticalSectionAndSpinCount"))return PROBE_CS2;
    if(!strcmp(name,"InitializeCriticalSectionEx"))return PROBE_CS3;
    if(!strcmp(name,"InitializeSListHead"))return PROBE_SLIST;
    if(!strcmp(name,"InterlockedIncrement")||!strcmp(name,"InterlockedDecrement"))return PROBE_ATOMIC1;
    if(!strcmp(name,"InterlockedExchange")||!strcmp(name,"InterlockedExchangeAdd"))return PROBE_ATOMIC2;
    if(!strcmp(name,"InterlockedCompareExchange"))return PROBE_ATOMIC3;
    if(!strcmp(name,"MultiByteToWideChar"))return PROBE_MB2W;
    if(!strcmp(name,"WideCharToMultiByte"))return PROBE_W2MB;
    if(!strcmp(name,"HeapCreate")||!strcmp(name,"HeapAlloc")||
       !strcmp(name,"HeapFree")||!strcmp(name,"HeapSize"))return PROBE_THREE_ARGS;
    if(!strcmp(name,"HeapReAlloc"))return PROBE_FOUR_ARGS;
    return -1;
}

static int entry_probe_import_kind(uint32_t address) {
    if(address<IMPORT_THUNK_BASE||(address-IMPORT_THUNK_BASE)%4||
       host_import_count<0||host_import_count>MAX_IMPORTS)return -1;
    unsigned index=(address-IMPORT_THUNK_BASE)/4;
    if(index>=(unsigned)host_import_count)return -1;
    const HostImport *h=&host_imports[index];
    if(!h->fn||strcasecmp(h->dll,"kernel32.dll"))return -1;
    return entry_probe_name_kind(h->name);
}

static int entry_probe_import_permitted(CPU *c,uint32_t address,uint32_t bottom,uint32_t top){
    int kind=entry_probe_import_kind(address);
    if(!c||!MEM||kind<0||bottom>=top)return 0;
    uint32_t sp=REG(c,R_ESP);
    unsigned frame=kind==PROBE_MB2W?28u:kind==PROBE_W2MB?36u:kind==PROBE_NO_ARGS?4u:
        (kind==PROBE_THREE_ARGS||kind==PROBE_CS3||kind==PROBE_ATOMIC3||kind==PROBE_VM_FREE||kind==PROBE_FILENAME_A||kind==PROBE_FILENAME_W)?16u:
        (kind==PROBE_FOUR_ARGS||kind==PROBE_VM_ALLOC)?20u:
        (kind==PROBE_TWO_ARGS||kind==PROBE_CWD_A||kind==PROBE_CWD_W||kind==PROBE_CS2||kind==PROBE_ATOMIC2||kind==PROBE_PROC||kind==PROBE_SYSDIR||kind==PROBE_CPINFO)?12u:8u;
    if(sp<bottom||(uint64_t)sp+frame>top)return 0;
    unsigned size=kind==PROBE_OUT64?8u:kind==PROBE_STARTUPINFO?ENTRY_PROBE_STARTUPINFO_SIZE:0u;
    if(size){
        uint32_t out=G32(sp+4);
        // Output must stay inside the allocated stack, away from the active call frame.
        if(!out||out<bottom||(uint64_t)out+size>top)return 0;
        if((uint64_t)out+size>sp&&out<(uint64_t)sp+frame)return 0;
    }
    if(kind==PROBE_MODULE_A||kind==PROBE_MODULE_W){
        uint32_t p=G32(sp+4);char name[96];
        if(!p)return probe_image_lo!=0;
        if(!entry_probe_string(p,kind==PROBE_MODULE_W,bottom,top,name,sizeof name))return 0;
        return !strcasecmp(name,"kernel32.dll")||!strcasecmp(name,"kernel32")||
            (probe_image_lo&&(!strcasecmp(name,"TESV.exe")||!strcasecmp(name,"TESV")));
    }
    if(kind==PROBE_PROC){
        // A real kernel32 shim may be looked up dynamically even if it is not in
        // the original static IAT. Unknown or protected exports remain blocked.
        char name[96];
        if(G32(sp+4)!=ENTRY_PROBE_KERNEL32||
           !entry_probe_string(G32(sp+8),0,bottom,top,name,sizeof name))return 0;
        int k=entry_probe_name_kind(name);
        return k>=0&&k!=PROBE_PROC;
    }
    if(kind==PROBE_STD_HANDLE){
        uint32_t h=G32(sp+4);return h==(uint32_t)-10||h==(uint32_t)-11||h==(uint32_t)-12;
    }
    if(kind==PROBE_FILE_TYPE){
        uint32_t h=G32(sp+4);return h>=0x10u&&h<=0x12u;
    }
    if(kind==PROBE_CWD_A||kind==PROBE_CWD_W){
        uint32_t n=G32(sp+4);
        return n==0||(n<=32768u&&entry_probe_write_out(G32(sp+8),(uint64_t)n*(kind==PROBE_CWD_W?2u:1u),bottom,top,sp,frame));
    }
    if(kind==PROBE_MB2W||kind==PROBE_W2MB){
        int wide=kind==PROBE_W2MB;
        uint32_t cp=G32(sp+4),flags=G32(sp+8),src=G32(sp+12),dst=G32(sp+20);
        int32_t n=(int32_t)G32(sp+16),cap=(int32_t)G32(sp+24);
        unsigned unit=wide?2u:1u,outunit=wide?1u:2u;
        if((cp!=0&&cp!=1252)||(flags!=0&&flags!=(wide?0x400u:1u))||
           !src||n==0||n< -1||n>(int32_t)PROBE_TEXT_MAX||cap<0||cap>(int32_t)PROBE_TEXT_MAX)return 0;
        if(n==-1){
            unsigned i;
            for(i=0;i<PROBE_TEXT_MAX;i++){
                uint64_t a=(uint64_t)src+i*unit;
                if(a>UINT32_MAX||!entry_probe_readable((uint32_t)a,unit,bottom,top))return 0;
                if(!MEM[a]&&(!wide||!MEM[a+1]))break;
            }
            if(i==PROBE_TEXT_MAX)return 0;
            n=(int32_t)i+1;
        }
        if(!entry_probe_readable(src,(uint64_t)n*unit,bottom,top))return 0;
        if(cap&&(!entry_probe_write_out(dst,(uint64_t)cap*outunit,bottom,top,sp,frame)||
                 probe_text_overlap(src,(uint64_t)n*unit,dst,(uint64_t)cap*outunit)))return 0;
        if(wide){
            uint32_t repl=G32(sp+28),used=G32(sp+32);
            if(repl&&!entry_probe_readable(repl,1,bottom,top))return 0;
            if(used&&(!entry_probe_write_out(used,4,bottom,top,sp,frame)||
                probe_text_overlap(used,4,src,(uint64_t)n*unit)||
                probe_text_overlap(used,4,dst,cap)))return 0;
        }
        return 1;
    }
    if(kind>=PROBE_SYSINFO&&kind<=PROBE_ATOMIC3){
        uint32_t p=G32(sp+4);
        unsigned n=kind==PROBE_SYSINFO?36u:(kind>=PROBE_CS1&&kind<=PROBE_CS3)?24u:kind==PROBE_SLIST?8u:4u;
        if((p&(kind==PROBE_SLIST?7u:3u))||!entry_probe_write_out(p,n,bottom,top,sp,frame))return 0;
        if(kind==PROBE_CS3&&G32(sp+12)!=0)return 0;
        return 1;
    }
    if(kind==PROBE_VERSION_A||kind==PROBE_VERSION_W){
        uint32_t p=G32(sp+4);
        if(!entry_probe_stack_out(p,4,bottom,top,sp,frame))return 0;
        uint32_t n=G32(p);
        return probe_version_size_valid(n,kind==PROBE_VERSION_W)&&entry_probe_stack_out(p,n,bottom,top,sp,frame);
    }
    if(kind==PROBE_VM_ALLOC)return !G32(sp+4)&&G32(sp+8)>0&&G32(sp+8)<=8u*1024u*1024u&&G32(sp+12)==0x3000u&&G32(sp+16)==4u;
    if(kind==PROBE_VM_FREE)return G32(sp+4)&&!G32(sp+8)&&G32(sp+12)==0x8000u;
    if(kind==PROBE_FLS_ALLOC){
        uint32_t cb=G32(sp+4);
        // The host resolver must additionally prove that this address has a native body.
        return !cb||(probe_image_lo&&cb>=probe_image_lo&&(uint64_t)cb<probe_image_hi);
    }
    if(kind==PROBE_FILENAME_A||kind==PROBE_FILENAME_W){
        uint32_t h=G32(sp+4),p=G32(sp+8),n=G32(sp+12);
        return probe_image_lo&&(!h||h==probe_image_lo)&&n<=32768u&&
            entry_probe_stack_out(p,(uint64_t)n*(kind==PROBE_FILENAME_W?2u:1u),bottom,top,sp,frame);
    }
    if(kind==PROBE_SYSDIR){
        uint32_t n=G32(sp+8);
        return n==0||(n<=32768u&&entry_probe_stack_out(G32(sp+4),(uint64_t)n*2u,bottom,top,sp,frame));
    }
    if(kind==PROBE_CPINFO){
        uint32_t cp=G32(sp+4);
        return (cp==0||cp==1||cp==437||cp==1252)&&
            entry_probe_stack_out(G32(sp+8),20u,bottom,top,sp,frame);
    }
    return 1;
}
