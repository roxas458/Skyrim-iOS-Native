// Public, independently authored synthetic fixture for the actual MacBeth host.
// No original game bytes, executable loading, or authentication emulation here.
#include "host.h"
#include "FNVGuestMemory.h"
#include "FNVNativeMedia.h"
#include "FNVDisplay.h"
#include "FNVLSFG.h"
#include "FNVPad.h"
#include "BootDiagnostics.h"
extern uint32_t fnv_ios_map_boot_fixture(void);
extern void fnv_wait_active(void);
#include <stdlib.h>
#include <sys/stat.h>
extern void host_path(const char *,char *,size_t);
#include <stdio.h>
#include <unistd.h>
#include <math.h>

extern int host_run_guest(CPU *, uint32_t);
extern int rt_has_fn(uint32_t);
extern const int rt_fn_count;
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

// Real guest COM path, actual PCM output callback, no game audio assets.
// A quiet, short synthetic tone is the only audible test.
static int xaudio_device_probe(CPU *c) {
    uint32_t v=0,clsid=gmalloc(16),iid=gmalloc(16),out=gmalloc(4);
    static const uint8_t cls[16]={0x49,0x9b,0xda,0x3e,0x85,0x20,0x8b,0x49,0x9b,0xb2,0x39,0xa6,0x77,0x84,0x93,0xde};
    static const uint8_t interface[16]={0x58,0x1f,0xcf,0x8b,0xe7,0x9f,0x83,0x45,0x8a,0xc6,0xe2,0xad,0xc4,0x65,0xc8,0xbb};
    memcpy(MEM+clsid,cls,16);memcpy(MEM+iid,interface,16);
    uint32_t cocreate=import_address("ole32.dll","CoCreateInstance");
    if(!call(c,cocreate,(uint32_t[]){clsid,0,1,iid,out},5,&v)||v||!G32(out))return 15;
    uint32_t engine=G32(out),master=0,source=0;
    int result=16;
    if(!call(c,method(engine,5),(uint32_t[]){engine,0,0},3,&v)||v)goto done;
    if(!call(c,method(engine,10),(uint32_t[]){engine,out,2,48000,0,0,0},7,&v)||v||!G32(out))goto done;
    master=G32(out);
    uint32_t fmt=gmalloc(18);
    // WAVEFORMATEX, stereo signed PCM16 at 48 kHz.
    P32(fmt,0x00020001u);P32(fmt+4,48000);P32(fmt+8,192000);P32(fmt+12,0x00100004u);
    if(!call(c,method(engine,8),(uint32_t[]){engine,out,fmt,0,0x40000000u,0,0,0},8,&v)||v||!G32(out))goto done;
    source=G32(out);
    enum {FRAMES=24000};
    uint32_t pcm=gmalloc(FRAMES*4),desc=gmalloc(36),state=gmalloc(16);
    for(unsigned i=0;i<FRAMES;i++){
        double fade=fmin(1.0,fmin(i/960.0,(FRAMES-1-i)/960.0));
        int16_t l=(int16_t)(1100.0*fade*sin(2.0*3.141592653589793*440.0*i/48000.0));
        int16_t rr=(int16_t)(1100.0*fade*sin(2.0*3.141592653589793*523.25*i/48000.0));
        memcpy(MEM+pcm+4*i,&l,2);memcpy(MEM+pcm+4*i+2,&rr,2);
    }
    P32(desc,0x40);P32(desc+4,FRAMES*4);P32(desc+8,pcm);P32(desc+32,0x1234);
    if(!call(c,method(source,21),(uint32_t[]){source,desc,0},3,&v)||v)goto done;
    if(!call(c,method(source,25),(uint32_t[]){source,state},2,&v)||v||
       G32(state)!=0x1234||G32(state+4)!=1)goto done;
    uint64_t baseline=fnv_audio_nonzero_frames();
    uint64_t rendered=fnv_audio_rendered_frames();
    if(!call(c,method(source,19),(uint32_t[]){source,0,0},3,&v)||v)goto done;
    result=17;
    for(unsigned i=0;i<150;i++){
        fnv_wait_active();
        if(!call(c,method(source,25),(uint32_t[]){source,state},2,&v)||v)break;
        uint64_t played;
        memcpy(&played,MEM+state+8,8);
        if(G32(state+4)==0&&played>=FRAMES&&
           fnv_audio_rendered_frames()-rendered>=FRAMES&&
           fnv_audio_nonzero_frames()-baseline>=FRAMES/2){
            result=0;break;
        }
        usleep(20000);
    }
done:
    if(source){
        (void)call(c,method(source,20),(uint32_t[]){source,0,0},3,&v);
        (void)call(c,method(source,18),(uint32_t[]){source},1,&v);
    }
    if(master)(void)call(c,method(master,18),(uint32_t[]){master},1,&v);
    (void)call(c,method(engine,2),(uint32_t[]){engine},1,&v);
    fnv_audio_stop();
    return result;
}

int fnv_ios_runtime_probe(void) {
    fnv_ios_boot_stage("reserve_guest_memory");
    MEM=fnv_reserve_guest();
    if (MEM==MAP_FAILED) { MEM=NULL; return 1; }
    fnv_ios_boot_stage("map_synthetic_pe_and_bind_imports");
    uint32_t bootEntry=fnv_ios_map_boot_fixture();
    if(!bootEntry)return 18;
    fnv_ios_boot_stage("initialize_guest_thread");
    CPU c={0};
    host_thread_init(&c,1u<<20);
    uint32_t v=0;
    fnv_ios_boot_stage("dispatch_recompiled_entry");
    if (!invoke(&c,bootEntry,(uint32_t[]){19,23},2,&v)||v!=42) return 2;
    fnv_ios_boot_stage("call_bound_win32_import");
    if(!invoke(&c,G32(0x402050u),NULL,0,&v)||v!=(uint32_t)getpid())return 19;
    fnv_ios_boot_stage("verify_recompiled_arithmetic");
    uint32_t seed=0x9e3779b9u;
    for (unsigned i=0;i<256;i++) {
        seed=1664525u*seed+1013904223u;
        uint32_t a=seed;
        seed=1664525u*seed+1013904223u;
        uint32_t b=seed;
        if (!invoke(&c,0x00401000u,(uint32_t[]){a,b},2,&v)||v!=a+b) return 2;
    }
    fnv_ios_boot_stage("linked_multi_entry_dispatch");
    if(rt_fn_count!=3||!rt_has_fn(0x401000u)||!rt_has_fn(0x401100u)||
       !rt_has_fn(0x401200u)||rt_has_fn(0x401080u))return 20;
    uint32_t memory=gmalloc(12);
    if(!memory||gsize(memory)<12)return 21;
    for(unsigned i=0;i<256;i++){
        seed=1664525u*seed+1013904223u;uint32_t a=seed;
        seed=1664525u*seed+1013904223u;uint32_t b=seed;
        P32(memory,0x11223344u);P32(memory+4,b);P32(memory+8,0xaabbccddu);
        if(!invoke(&c,0x401100u,(uint32_t[]){a,memory+4},2,&v)||
           v!=(a^b)||G32(memory+4)!=(a^b)||
           G32(memory)!=0x11223344u||G32(memory+8)!=0xaabbccddu)return 21;
        if(!invoke(&c,0x401200u,(uint32_t[]){a,b},2,&v)||v!=a*b)return 22;
    }
    gfree(memory);
    fnv_ios_boot_stage("win32_and_heap");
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
    fnv_ios_boot_stage("directsound_pcm");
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

    fnv_ios_boot_stage("xaudio2_output");
    int audioResult=xaudio_device_probe(&c);
    if(audioResult)return audioResult;

    // Check the real Win32 path adapter against the configured private roots.
    // A unique synthetic marker never overwrites a real save.
    fnv_ios_boot_stage("save_path_roundtrip");
    const char *root=getenv("SKYRIM_ROOT"),*saves=getenv("FNV_SAVES_DIR");
    if(!root||!saves)return 13;
    char data[1024],save[1024],expected[1024],leaf[100],win[256];
    host_path("C:\\Skyrim\\Data",data,sizeof data);
    if(snprintf(expected,sizeof expected,"%s/Data",root)>=(int)sizeof expected||strcasecmp(data,expected))return 13;
    snprintf(leaf,sizeof leaf,".runtime-probe-%ld-%u.tmp",(long)getpid(),seed);
    snprintf(win,sizeof win,"UserDocuments\\My Games\\Skyrim\\Saves\\%s",leaf);
    host_path(win,save,sizeof save);
    if(snprintf(expected,sizeof expected,"%s/%s",saves,leaf)>=(int)sizeof expected||strcmp(save,expected))return 13;
    FILE *marker=fopen(save,"wx");
    if(!marker)return 13;
    int wrote=fwrite("probe",1,5,marker)==5;
    if(fclose(marker)!=0)wrote=0;
    marker=wrote?fopen(save,"rb"):NULL;
    char check[5]={0};
    int readOK=marker&&fread(check,1,5,marker)==5&&!memcmp(check,"probe",5);
    if(marker)fclose(marker);
    if(unlink(save)!=0||!readOK)return 13;
    fnv_ios_boot_stage("d3d9_device_create");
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
    uint32_t xinput=import_address("xinput1_3.dll","XInputGetState"),pad=gmalloc(16);
    fnv_ios_boot_stage("metal_present_and_input");
    for (unsigned i=0;i<360;i++) {
        if(!call(&c,xinput,(uint32_t[]){0,pad},2,&v))return 14;
        FNVPadState state={0};
        if(v==0)memcpy(&state,MEM+pad,sizeof state);
        else if(v!=1167)return 14;
        unsigned red=64+(unsigned)((state.lx+32767)/1024);
        unsigned green=64+(unsigned)((state.ry+32767)/1024);
        unsigned blue=state.buttons?220:120;
        uint32_t color=0xff000000u|(red<<16)|(green<<8)|blue;
        if (!call(&c,method(dev,43),(uint32_t[]){dev,0,0,1,color,0x3f800000,0},7,&v)||v) return 10;
        if (!call(&c,method(dev,17),(uint32_t[]){dev,0,0,0,0},5,&v)||v) return 11;
    }
    return fnv_ios_probe_completed_frames()==360 ? 0 : 12;
}
