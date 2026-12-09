#import <AVFoundation/AVFoundation.h>
#import "FNVNativeMedia.h"
#include <stdio.h>
#include <string.h>
#include <TargetConditionals.h>
#if TARGET_OS_IOS && !TARGET_OS_MACCATALYST
#include <stdatomic.h>
#include <math.h>

void fnv_video_all_active(int active);
void fnv_dshow_all_active(int active);
static AVAudioEngine *audioEngine;
static AVAudioSourceNode *audioSource;
static BOOL mediaActive=YES, interrupted=NO, requested=NO;
static atomic_uint_fast64_t renderedFrames, nonzeroFrames;
static id interruptionObserver, routeObserver, configurationObserver;

uint64_t fnv_audio_rendered_frames(void) {
    return atomic_load_explicit(&renderedFrames,memory_order_relaxed);
}
uint64_t fnv_audio_nonzero_frames(void) {
    return atomic_load_explicit(&nonzeroFrames,memory_order_relaxed);
}

static int startLocked(void);
static void pauseLocked(void) {
    [audioEngine pause];
}
static void installObserversLocked(void) {
    if(interruptionObserver)return;
    NSNotificationCenter *nc=NSNotificationCenter.defaultCenter;
    interruptionObserver=[nc addObserverForName:AVAudioSessionInterruptionNotification object:nil
        queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification *note) {
        @synchronized(AVAudioEngine.class){
            AVAudioSessionInterruptionType type=[note.userInfo[AVAudioSessionInterruptionTypeKey] unsignedIntegerValue];
            if(type==AVAudioSessionInterruptionTypeBegan){
                interrupted=YES;pauseLocked();
            }else if(type==AVAudioSessionInterruptionTypeEnded){
                interrupted=NO;
                AVAudioSessionInterruptionOptions options=[note.userInfo[AVAudioSessionInterruptionOptionKey] unsignedIntegerValue];
                if(options&AVAudioSessionInterruptionOptionShouldResume){
                    if(requested&&mediaActive)startLocked();
                }else requested=NO;
            }
        }
    }];
    routeObserver=[nc addObserverForName:AVAudioSessionRouteChangeNotification object:nil
        queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification *note){
        @synchronized(AVAudioEngine.class){
            AVAudioSessionRouteChangeReason reason=[note.userInfo[AVAudioSessionRouteChangeReasonKey] unsignedIntegerValue];
            if(reason==AVAudioSessionRouteChangeReasonOldDeviceUnavailable){
                // Do not unexpectedly play through speakers after headphones disconnect.
                requested=NO;pauseLocked();
            }else if(requested&&mediaActive&&!interrupted&&!audioEngine.running)startLocked();
        }
    }];
    configurationObserver=[nc addObserverForName:AVAudioEngineConfigurationChangeNotification object:nil
        queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification *note){
        @synchronized(AVAudioEngine.class){
            if(note.object==audioEngine&&requested&&mediaActive&&!interrupted&&!audioEngine.running)
                startLocked();
        }
    }];
}
static int startLocked(void) {
    if(!mediaActive||interrupted||!requested)return 0;
    if(audioEngine.running)return 1;
    NSError *error=nil;
    AVAudioSession *session=AVAudioSession.sharedInstance;
    if(![session setCategory:AVAudioSessionCategoryPlayback mode:AVAudioSessionModeDefault options:0 error:&error]||
       ![session setActive:YES error:&error]){
        fprintf(stderr,"[audio] session failed: %s\n",error.localizedDescription.UTF8String);return 0;
    }
    if(!audioEngine){
        AVAudioEngine *engine=[AVAudioEngine new];
        AVAudioFormat *format=[[AVAudioFormat alloc] initStandardFormatWithSampleRate:48000 channels:2];
        if(!engine||!format)return 0;
        AVAudioSourceNode *node=[[AVAudioSourceNode alloc] initWithFormat:format
            renderBlock:^OSStatus(BOOL *silence,const AudioTimeStamp *time,AVAudioFrameCount frames,AudioBufferList *data){
                (void)time;
                if(!data)return kAudio_ParamError;
                size_t bytes=(size_t)frames*sizeof(float);
                if(data->mNumberBuffers!=2||!data->mBuffers[0].mData||!data->mBuffers[1].mData||
                   data->mBuffers[0].mNumberChannels!=1||data->mBuffers[1].mNumberChannels!=1||
                   data->mBuffers[0].mDataByteSize<bytes||data->mBuffers[1].mDataByteSize<bytes){
                    for(unsigned i=0;i<data->mNumberBuffers;i++)
                        if(data->mBuffers[i].mData)memset(data->mBuffers[i].mData,0,data->mBuffers[i].mDataByteSize);
                    if(silence)*silence=YES;
                    return noErr;
                }
                float *left=data->mBuffers[0].mData,*right=data->mBuffers[1].mData;
                fnv_audio_mix(left,right,frames,48000);
                uint64_t nonzero=0;
                for(unsigned i=0;i<frames;i++)
                    if(fabsf(left[i])>0.00001f||fabsf(right[i])>0.00001f)++nonzero;
                if(silence)*silence=nonzero==0;
                atomic_fetch_add_explicit(&renderedFrames,frames,memory_order_relaxed);
                atomic_fetch_add_explicit(&nonzeroFrames,nonzero,memory_order_relaxed);
                return noErr;
            }];
        if(!node)return 0;
        [engine attachNode:node];
        [engine connect:node to:engine.mainMixerNode format:format];
        audioSource=node;audioEngine=engine;
    }
    if(![audioEngine startAndReturnError:&error]){
        fprintf(stderr,"[audio] output failed: %s\n",error.localizedDescription.UTF8String);return 0;
    }
    fprintf(stderr,"[audio] native stereo PCM output started at 48000 Hz\n");
    return audioEngine.running?1:0;
}
int fnv_audio_start(void) {
    @synchronized(AVAudioEngine.class){
        installObserversLocked();requested=YES;return startLocked();
    }
}
void fnv_audio_stop(void) {
    @synchronized(AVAudioEngine.class){
        requested=NO;
        [audioEngine stop];
        NSError *error=nil;
        if(![AVAudioSession.sharedInstance setActive:NO
              withOptions:AVAudioSessionSetActiveOptionNotifyOthersOnDeactivation error:&error])
            fprintf(stderr,"[audio] session deactivation: %s\n",error.localizedDescription.UTF8String);
    }
}
void fnv_media_active(int active) {
    @synchronized(AVAudioEngine.class){
        mediaActive=!!active;
        if(!active)pauseLocked();
        else if(requested&&!interrupted)startLocked();
    }
    fnv_video_all_active(active);
    fnv_dshow_all_active(active);
}
#else
void fnv_video_all_active(int active);
void fnv_dshow_all_active(int active);
static AVAudioEngine *audioEngine;
static AVAudioSourceNode *audioSource;
static BOOL mediaActive=YES;
int fnv_audio_start(void){
    @synchronized(AVAudioEngine.class){
        NSError *error=nil;
#if TARGET_OS_IPHONE
        AVAudioSession *session=AVAudioSession.sharedInstance;
        if(![session setCategory:AVAudioSessionCategoryPlayback mode:AVAudioSessionModeDefault options:0 error:&error] ||
           ![session setActive:YES error:&error]){fprintf(stderr,"[audio] session failed: %s\n",error.localizedDescription.UTF8String);return 0;}
#endif
        if(!audioEngine){
            audioEngine=[AVAudioEngine new];AVAudioFormat *format=[[AVAudioFormat alloc] initStandardFormatWithSampleRate:48000 channels:2];
            audioSource=[[AVAudioSourceNode alloc] initWithFormat:format renderBlock:^OSStatus(BOOL *silence,const AudioTimeStamp *time,AVAudioFrameCount frames,AudioBufferList *data){
                (void)time;*silence=NO;
                if(data->mNumberBuffers==2)fnv_audio_mix(data->mBuffers[0].mData,data->mBuffers[1].mData,frames,48000);
                else for(unsigned i=0;i<data->mNumberBuffers;i++)memset(data->mBuffers[i].mData,0,data->mBuffers[i].mDataByteSize);
                return noErr;
            }];
            [audioEngine attachNode:audioSource];[audioEngine connect:audioSource to:audioEngine.mainMixerNode format:format];
        }
        if(!audioEngine.running && mediaActive && ![audioEngine startAndReturnError:&error]){
            fprintf(stderr,"[audio] output failed: %s\n",error.localizedDescription.UTF8String);return 0;
        }
        fprintf(stderr,"[audio] native stereo PCM output ready at 48000 Hz\n");return 1;
    }
}
void fnv_media_active(int active){
    @synchronized(AVAudioEngine.class){mediaActive=!!active;if(!active)[audioEngine pause];else if(audioEngine)fnv_audio_start();}
    fnv_video_all_active(active);
    fnv_dshow_all_active(active);
}

#endif
