// Native ARM64 tests for the actual XAudio2 queue/mixer (no game inputs).
#include "FNVNativeMedia.h"
#include <stdio.h>
#include <math.h>
#include <string.h>
#include <unistd.h>
#include <stdlib.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x);return 1;}}while(0)
int main(void){
    int id=xa2_voice_alloc(2,48000);
    CHECK(id>=0);
    float pcm[]={0.125f,-0.25f,0.25f,-0.125f,0.5f,-0.5f,0.0f,0.125f};
    CHECK(xa2_voice_submit(id,pcm,4,2,0,0,0,0,0,7)==0);
    uint32_t context=0,queued=0;
    uint64_t played=0;
    xa2_voice_start(id);
    usleep(100000);
    xa2_voice_get_state(id,&context,&queued,&played);
    CHECK(context==7&&queued==1&&played==0);
    float l[4]={0},r[4]={0};
    xa2_audio_mix(l,r,4,48000,1);
    for(unsigned i=0;i<4;i++){CHECK(fabsf(l[i]-pcm[2*i])<0.00001f);CHECK(fabsf(r[i]-pcm[2*i+1])<0.00001f);}
    xa2_voice_get_state(id,&context,&queued,&played);
    CHECK(queued==0&&played==4);
    CHECK(xa2_voice_submit(id,pcm,4,2,0,0,0,2,1,8)==0);
    xa2_voice_stop(id);
    memset(l,0,sizeof l);memset(r,0,sizeof r);
    xa2_audio_mix(l,r,4,48000,1);
    xa2_voice_get_state(id,&context,&queued,&played);
    CHECK(queued==1&&played==4&&l[0]==0&&r[0]==0);
    xa2_voice_start(id);
    xa2_audio_mix(l,r,4,48000,1);
    CHECK(fabsf(l[2]-pcm[0])<0.00001f&&fabsf(r[3]-pcm[3])<0.00001f);
    xa2_voice_flush(id);
    xa2_voice_get_state(id,&context,&queued,&played);CHECK(queued==0);
    CHECK(xa2_voice_submit(id,pcm,0,2,0,0,0,0,0,0)!=0);
    CHECK(xa2_voice_submit(id,pcm,4,9,0,0,0,0,0,0)!=0);
    CHECK(xa2_voice_submit(id,pcm,0xffffffffu,2,0,0,0,0,0,0)!=0);
    xa2_voice_free(id);
    puts("PASS: strict XAudio2 clock, stereo PCM, pause, loops, flush and allocation limits");
    return 0;
}
