// Independent D3D9 bridge test. No game code, assets or authentication calls.
// Runs after the original startup report has been saved, with a fresh guest CPU.
#include "host.h"
#include "FNVDisplay.h"
#include "FNVLSFG.h"
#include "BootDiagnostics.h"
#include <stdio.h>
#include <strings.h>

extern int host_run_guest(CPU *,uint32_t);
extern unsigned fnv_ios_probe_completed_frames(void);
extern unsigned fnv_ios_probe_verified_pixels(void);
extern void fnv_ios_probe_expect_pixel(uint32_t);

static uint32_t import_address(void){
    const char *dll="d3d9.dll",*name="Direct3DCreate9";
    ShimFn fn=host_find_shim(dll,name);
    if(!fn||host_import_count<0||host_import_count>=MAX_IMPORTS)return 0;
    for(int i=0;i<host_import_count;i++){
        HostImport *h=&host_imports[i];
        if(h->fn==fn&&!strcasecmp(h->dll,dll)&&!strcmp(h->name,name))
            return IMPORT_THUNK_BASE+4u*(unsigned)i;
    }
    unsigned i=(unsigned)host_import_count++;
    HostImport *h=&host_imports[i];h->fn=fn;
    snprintf(h->dll,sizeof h->dll,"%s",dll);
    snprintf(h->name,sizeof h->name,"%s",name);
    return IMPORT_THUNK_BASE+4u*i;
}
static uint32_t method(uint32_t object,unsigned index){
    // Objects and vtables in this test are produced by the host D3D9 bridge.
    if(!object||object>UINT32_MAX-4)return 0;
    uint32_t table=G32(object);
    if(!table||(uint64_t)table+4u*index+4u>0x100000000ull)return 0;
    uint32_t thunk=G32(table+4u*index);
    if(thunk<IMPORT_THUNK_BASE||(thunk-IMPORT_THUNK_BASE)%4u)return 0;
    unsigned slot=(thunk-IMPORT_THUNK_BASE)/4u;
    return slot<(unsigned)host_import_count&&slot<MAX_IMPORTS&&host_imports[slot].fn?thunk:0;
}
static int invoke(CPU *c,uint32_t address,const uint32_t *args,unsigned count,uint32_t *value){
    if(!address||count>8)return 0;
    uint32_t original=REG(c,R_ESP),sp=original-4u*(count+1u);
    SETREG(c,R_ESP,sp);P32(sp,HOST_EXIT_THUNK);
    for(unsigned i=0;i<count;i++)P32(sp+4u*(i+1u),args[i]);
    int rc=host_run_guest(c,address);
    int ok=!rc&&REG(c,R_ESP)==original;
    *value=REG(c,R_EAX);SETREG(c,R_ESP,original);return ok;
}
int fnv_startup_graphics_probe(unsigned *frames,unsigned *pixels){
    if(!frames||!pixels)return 1;
    *frames=0;*pixels=0;
    if(!MEM)return 1;
    CPU cpu={0};host_thread_init(&cpu,1u<<20);
    fnv_graphics_configure(FNV_UPSCALER_BILINEAR,0);
    fnv_display_configure(960,540);
    fnv_lsfg_set_mode(0);
    uint32_t v=0,d3d=0,dev=0,pp=0,out=0;
    int result=2;
    unsigned baseline=fnv_ios_probe_completed_frames(),pixelBaseline=fnv_ios_probe_verified_pixels();
    fnv_ios_boot_stage("startup_graphics_direct3dcreate9");
    if(!invoke(&cpu,import_address(),(uint32_t[]){32},1,&d3d)||!d3d)goto done;
    result=3;fnv_ios_boot_stage("startup_graphics_createdevice");
    pp=gmalloc(56);out=gmalloc(4);if(!pp||!out)goto done;
    memset(MEM+pp,0,56);P32(out,0);
    P32(pp,960);P32(pp+4,540);P32(pp+8,21);P32(pp+32,1);
    if(!invoke(&cpu,method(d3d,16),(uint32_t[]){d3d,0,1,0,0,pp,out},7,&v)||v||!G32(out))goto done;
    dev=G32(out);
    for(unsigned i=0;i<3;i++){
        uint32_t color=0xff000000u|((64u+32u*i)<<16)|(96u<<8)|160u;
        result=4;fnv_ios_boot_stage("startup_graphics_clear");
        if(!invoke(&cpu,method(dev,43),(uint32_t[]){dev,0,0,1,color,0x3f800000,0},7,&v)||v)goto done;
        fnv_ios_probe_expect_pixel(color);
        result=5;fnv_ios_boot_stage("startup_graphics_present");
        if(!invoke(&cpu,method(dev,17),(uint32_t[]){dev,0,0,0,0},5,&v)||v)goto done;
    }
    result=6;
    *frames=fnv_ios_probe_completed_frames()-baseline;
    *pixels=fnv_ios_probe_verified_pixels()-pixelBaseline;
    if(*frames==3&&*pixels==3)result=0;
done:
    *frames=fnv_ios_probe_completed_frames()-baseline;
    *pixels=fnv_ios_probe_verified_pixels()-pixelBaseline;
    // Device is process-global in the current bridge: no second initialization in this app session.
    if(dev)(void)invoke(&cpu,method(dev,2),(uint32_t[]){dev},1,&v);
    if(d3d)(void)invoke(&cpu,method(d3d,2),(uint32_t[]){d3d},1,&v);
    if(pp)gfree(pp);
    if(out)gfree(out);
    return result;
}
