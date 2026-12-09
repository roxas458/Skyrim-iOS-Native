// Public, independently authored synthetic fixture for the actual MacBeth host.
// No original game bytes, executable loading, or authentication emulation here.
#include "host.h"
#include "FNVGuestMemory.h"
#include "FNVNativeMedia.h"
#include "FNVDisplay.h"
#include "FNVLSFG.h"
#include <stdio.h>
#include <unistd.h>
#include <math.h>

extern int host_run_guest(CPU *, uint32_t);
extern unsigned fnv_ios_probe_completed_frames(void);

// rt_fn_addr, rt_fn_ptr and rt_fn_count are supplied by the actual
// MacBeth emitter from independent synthetic P-code, never handwritten here.

static int invoke(CPU *c, uint32_t address, const uint32_t *args,
                  unsigned count, uint32_t *value) {
    uint32_t original = REG(c,R_ESP);
    uint32_t sp = original - 4u*(count+1);
    SETREG(c,R_ESP,sp);
    P32(sp,HOST_EXIT_THUNK);
    for (unsigned i=0;i<count;i++) P32(sp+4u*(i+1),args[i]);
    int rc=host_run_guest(c,address);
    if (rc || REG(c,R_ESP)!=original) return 0;
    *value=REG(c,R_EAX);
    return 1;
}

static uint32_t import_address(const char *dll, const char *name) {
    if (host_import_count >= MAX_IMPORTS) return 0;
    ShimFn fn=host_find_shim(dll,name);
    if (!fn) return 0;
    unsigned i=host_import_count++;
    host_imports[i].fn=fn;
    snprintf(host_imports[i].dll,sizeof host_imports[i].dll,"%s",dll);
    snprintf(host_imports[i].name,sizeof host_imports[i].name,"%s",name);
    return IMPORT_THUNK_BASE+4u*i;
}

static uint32_t method(uint32_t object,unsigned index) {
    if (!object) return 0;
    uint32_t thunk=G32(G32(object)+4u*index);
    if (thunk<IMPORT_THUNK_BASE || (thunk-IMPORT_THUNK_BASE)%4u ||
        (thunk-IMPORT_THUNK_BASE)/4u >= (unsigned)host_import_count) return 0;
    return thunk;
}

static int call(CPU *c,uint32_t addr,const uint32_t *args,
                unsigned n,uint32_t *value) {
    return addr && invoke(c,addr,args,n,value);
}

int fnv_ios_runtime_probe(void) {
    MEM=fnv_reserve_guest();
    if (MEM==MAP_FAILED) { MEM=NULL; return 1; }
    CPU c={0};
    host_thread_init(&c,1u<<20);
    uint32_t v=0;
    if (!invoke(&c,0x00401000u,(uint32_t[]){19,23},2,&v)||v!=42) return 2;
    uint32_t seed=0x9e3779b9u;
    for (unsigned i=0;i<256;i++) {
        seed=1664525u*seed+1013904223u;
        uint32_t a=seed;
        seed=1664525u*seed+1013904223u;
        uint32_t b=seed;
        if (!invoke(&c,0x00401000u,(uint32_t[]){a,b},2,&v)||v!=a+b) return 2;
    }
    uint32_t pid=import_address("kernel32.dll","GetCurrentProcessId");
    if (!call(&c,pid,NULL,0,&v)||v!=(uint32_t)getpid()) return 3;
    uint32_t set=import_address("kernel32.dll","SetLastError");
    uint32_t get=import_address("kernel32.dll","GetLastError");
    if (!call(&c,set,(uint32_t[]){1234},1,&v) ||
        !call(&c,get,NULL,0,&v)||v!=1234) return 4;
    uint32_t buffer=gmalloc(128);
    if (!buffer || gsize(buffer)<128) return 5;
    P32(buffer,0xabcdef01u);
    if (G32(buffer)!=0xabcdef01u) return 5;
    gfree(buffer);
    uint32_t voice=fnv_audio_voice_create(8,1,48000,16,1);
    if (!voice) return 6;
    int16_t pcm[4]={8192,-8192,4096,-4096};
    float left[4],right[4];
    fnv_audio_voice_write(voice,0,pcm,sizeof pcm);
    fnv_audio_voice_play(voice,0);
    fnv_audio_mix(left,right,4,48000);
    fnv_audio_voice_destroy(voice);
    for (int i=0;i<4;i++) {
        float expected=pcm[i]/32768.0f;
        if (!isfinite(left[i])||!isfinite(right[i])||
            fabsf(left[i]-expected)>0.001f||
            fabsf(right[i]-expected)>0.001f) return 7;
    }

    fnv_graphics_configure(FNV_UPSCALER_BILINEAR,0);
    fnv_display_configure(960,540);
    fnv_lsfg_set_mode(0);
    uint32_t create=import_address("d3d9.dll","Direct3DCreate9"),d3d=0;
    if (!call(&c,create,(uint32_t[]){32},1,&d3d)||!d3d) return 8;
    uint32_t pp=gmalloc(56),out=gmalloc(4);
    P32(pp,960);P32(pp+4,540);P32(pp+8,21);P32(pp+32,1);
    if (!call(&c,method(d3d,16),(uint32_t[]){d3d,0,1,0,0,pp,out},7,&v)||
        v||!G32(out)) return 9;
    uint32_t dev=G32(out);
    for (unsigned i=0;i<60;i++) {
        uint32_t color=0xff000000u|((30+i*3)<<16)|(80u<<8)|140u;
        if (!call(&c,method(dev,43),(uint32_t[]){dev,0,0,1,color,0x3f800000,0},7,&v)||v) return 10;
        if (!call(&c,method(dev,17),(uint32_t[]){dev,0,0,0,0},5,&v)||v) return 11;
    }
    return fnv_ios_probe_completed_frames()==60 ? 0 : 12;
}
