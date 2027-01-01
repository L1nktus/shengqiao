/* This translation unit belongs to the independent LAN helper. It has no
 * Bluetooth or PortAudio dependencies and never changes the default output. */
#define MIXER_NO_AUDIO
#define MIXER_LAN
#include "../mixer.c"
#include <AudioUnit/AudioUnit.h>
#include <CoreAudio/CoreAudio.h>

static AudioUnit unit;
static mixer_source *pc;
static _Atomic unsigned callbacks;
static OSStatus render(void *ctx, AudioUnitRenderActionFlags *flags,
                       const AudioTimeStamp *ts, UInt32 bus, UInt32 n,
                       AudioBufferList *list) {
    if (!list || list->mNumberBuffers!=1 || !list->mBuffers[0].mData ||
        list->mBuffers[0].mDataByteSize/4<n) return kAudio_ParamError;
    /* Large CoreAudio callbacks consume several network frames at once.
     * Raise the floor only for those devices. Never request a global buffer change. */
    unsigned floor = n<=256 ? 20 : (n>MIX_FRAMES ? LAN_LARGE_RESERVE_MS : 20)+(n+47)/48;
    lan_large_callback = n>MIX_FRAMES;
    if(floor>MAX_TARGET_BUFFER_MS)floor=MAX_TARGET_BUFFER_MS;
    if(floor!=TARGET_BUFFER_MS){
        atomic_store_explicit(&lan_minimum_ms,floor,memory_order_relaxed);
        if(pc && pc->target_ms<floor)pc->target_ms=floor;
    }
    int16_t *dst=list->mBuffers[0].mData;
    while(n){
        unsigned count=n>FAST_FRAMES?FAST_FRAMES:n;
        mixer_render(dst,count);
        dst+=2*count;n-=count;
    }
    atomic_fetch_add(&callbacks,1);
    return noErr;
}
unsigned lan_calls(void){return atomic_load(&callbacks);}
void lan_end(void){
    if(unit){
        AudioOutputUnitStop(unit);
        AudioUnitUninitialize(unit);
        AudioComponentInstanceDispose(unit);
        unit=NULL;
    }
    if(pc){mixer_source_destroy(pc);pc=NULL;}
}
void lan_volume(unsigned volume){if(pc)mixer_source_volume(pc,volume,127);}
/* The ID is only a hint from the GUI. Resolve the persistent UID in
 * this process and fail closed if a different device inherited the ID. */
static AudioDeviceID resolve(const char *uid){
    if(!uid || !*uid)return kAudioObjectUnknown;
    CFStringRef name=CFStringCreateWithCString(NULL,uid,kCFStringEncodingUTF8);
    if(!name)return kAudioObjectUnknown;
    AudioObjectPropertyAddress addr={kAudioHardwarePropertyTranslateUIDToDevice,
        kAudioObjectPropertyScopeGlobal,kAudioObjectPropertyElementMain};
    AudioDeviceID id=kAudioObjectUnknown;
    UInt32 size=sizeof(id);
    OSStatus status=AudioObjectGetPropertyData(kAudioObjectSystemObject,&addr,
        sizeof(name),&name,&size,&id);
    CFRelease(name);
    return status==noErr?id:kAudioObjectUnknown;
}
int lan_matches(const char *uid){
    AudioDeviceID id=kAudioObjectUnknown;UInt32 size=sizeof(id);
    return unit && AudioUnitGetProperty(unit,kAudioOutputUnitProperty_CurrentDevice,
        kAudioUnitScope_Global,0,&id,&size)==noErr && id && id==resolve(uid);
}
int lan_begin(unsigned device,unsigned volume,int mock,const char *uid){
    lan_end();
    atomic_store(&lan_minimum_ms,20u);
    pc=mixer_source_create(1,48000);
    if(!pc)return 0;
    lan_volume(volume);
    mixer_source_playing(pc,1);
    if(mock)return 1;
    device=resolve(uid);
    AudioComponentDescription d={kAudioUnitType_Output,kAudioUnitSubType_HALOutput,kAudioUnitManufacturer_Apple,0,0};
    AudioComponent comp=AudioComponentFindNext(NULL,&d);
    if(!device||!comp||AudioComponentInstanceNew(comp,&unit))goto fail;
    AudioStreamBasicDescription f={48000,kAudioFormatLinearPCM,
        kLinearPCMFormatFlagIsSignedInteger|kLinearPCMFormatFlagIsPacked,4,1,4,2,16,0};
    AURenderCallbackStruct cb={render,NULL};
    if(AudioUnitSetProperty(unit,kAudioOutputUnitProperty_CurrentDevice,kAudioUnitScope_Global,0,&device,sizeof(device)) ||
       AudioUnitSetProperty(unit,kAudioUnitProperty_StreamFormat,kAudioUnitScope_Input,0,&f,sizeof(f)) ||
       AudioUnitSetProperty(unit,kAudioUnitProperty_SetRenderCallback,kAudioUnitScope_Input,0,&cb,sizeof(cb)) ||
       AudioUnitInitialize(unit) || !lan_matches(uid) || AudioOutputUnitStart(unit))goto fail;
    return 1;
fail:
    lan_end();return 0;
}
void lan_push(void *samples){if(pc)mixer_source_push(pc,samples,240,2);}
void lan_clear(void){if(pc)mixer_flush();}
void lan_risk(unsigned ms){
    if(!pc || ms<24 || ms>150)return;
    /* Only the producer raises this value. The callback exchanges it for zero. */
    if(atomic_load_explicit(&pc->risk_ms,memory_order_relaxed)<ms)
        atomic_store_explicit(&pc->risk_ms,ms,memory_order_relaxed);
}
void lan_metrics(uint64_t *v){
    if(!pc)return;
    v[0]=pc->stalls;
    v[1]=pc->concealed;
    v[2]=pc->exhausted;
    v[3]=pc->goal_ms;
    if(!v[3])v[3]=pc->target_ms;
}
uint64_t lan_trimmed(void){return pc ? pc->overflow_frames+pc->padding_frames : 0;}
double lan_queue(void){
    mixer_source_statistics st;
    if(!pc)return 0;
    mixer_source_get_statistics(pc,&st);
    return st.queued_ms;
}
int lan_test_render(void *dst,unsigned frames){
    AudioBufferList list={1,{{2,4*frames,dst}}};
    return render(NULL,NULL,NULL,0,frames,&list);
}
