/* Fake PortAudio. No system device or Bluetooth access. */
#include "mixer.h"
#include <portaudio.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>

static int initialized,opened,started,fail_open,fail_start;
static unsigned long size;
static PaStreamCallback *callback;
static PaStream *handle=(PaStream *)&opened;
PaError Pa_Initialize(void){assert(!initialized);initialized=1;return 0;}
PaError Pa_Terminate(void){assert(initialized&&!opened);initialized=0;return 0;}
PaDeviceIndex Pa_GetDeviceCount(void){return 1;}
const PaDeviceInfo *Pa_GetDeviceInfo(PaDeviceIndex i){
    static PaDeviceInfo d={.name="fake",.maxOutputChannels=2};
    assert(i==0);return &d;
}
PaError Pa_OpenStream(PaStream **s,const PaStreamParameters *input,
    const PaStreamParameters *output,double rate,unsigned long n,
    PaStreamFlags flags,PaStreamCallback *cb,void *context){
    assert(initialized&&!opened&&!input&&output->channelCount==2&&rate==48000);
    assert((n==120||n==480)&&flags==paClipOff&&!context);
    if(fail_open){fail_open--;return paInternalError;}
    *s=handle;size=n;callback=cb;opened=1;return 0;
}
const PaStreamInfo *Pa_GetStreamInfo(PaStream *s){
    static PaStreamInfo info={.outputLatency=.010};
    assert(s==handle&&opened);return &info;
}
PaError Pa_StartStream(PaStream *s){
    assert(s==handle&&opened&&!started);
    if(fail_start){fail_start--;return paInternalError;}
    started=1;return 0;
}
PaError Pa_StopStream(PaStream *s){
    assert(s==handle&&started);started=0;return 0;
}
PaError Pa_CloseStream(PaStream *s){
    assert(s==handle&&opened&&!started);opened=0;return 0;
}
static void render(int value,PaStreamCallbackFlags flags){
    int16_t out[960];PaStreamCallbackTimeInfo t={.outputBufferDacTime=.005};
    assert(started&&callback(NULL,out,size,&t,flags,NULL)==paContinue);
    for(unsigned i=0;i<size*2;i++)assert(out[i]==value);
    assert(mixer_audio_latency_ms()==5);
}
static void feed(mixer_source *s,int value){
    int16_t samples[3072];for(unsigned i=0;i<3072;i++)samples[i]=value;
    mixer_source_push(s,samples,1536,2);
}
int main(int argc,char **argv){
    assert(argc==2);
    assert(mixer_audio_open("missing")==paInvalidDevice&&!initialized);
    if(!strcmp(argv[1],"open"))fail_open=1;
    if(!strcmp(argv[1],"start"))fail_start=1;
    if(!strcmp(argv[1],"both")){
        fail_open=2;
        assert(mixer_audio_open("fake")==paInternalError&&!initialized&&!opened);
        assert(!fail_open);return 0;
    }
    assert(!mixer_audio_open("fake"));
    if(!strcmp(argv[1],"normal")){
        assert(size==120);
        mixer_source *s=mixer_source_create(1,48000);
        mixer_source_playing(s,1);feed(s,1400);render(1400,0);
        mixer_source_volume(s,50,127);render(700,0);
        mixer_set_master(0,100);render(0,0);mixer_set_master(100,100);
        mixer_flush();render(0,0);
        mixer_flush();feed(s,1600);render(800,0);
        mixer_source_rate(s,44100);render(0,0);
        mixer_source_rate(s,48000);feed(s,1800);render(900,0);
        mixer_source_playing(s,0);render(0,0);
        mixer_source_playing(s,1);feed(s,2000);render(1000,0);
        mixer_source_destroy(s);render(0,0);
        s=mixer_source_create(2,48000);mixer_source_playing(s,1);
        feed(s,3000);render(3000,paOutputUnderflow);
        mixer_source_destroy(s);mixer_audio_close();
        assert(!mixer_audio_open("fake")&&size==120);
        render(0,paOutputUnderflow);render(0,paOutputUnderflow);
        assert(mixer_audio_underruns()==2);
        mixer_audio_close();
        assert(!mixer_audio_open("fake"));
    }
    assert(size==480&&!fail_open&&!fail_start);
    render(0,0);mixer_audio_close();
    assert(!opened&&!started&&!initialized);
    puts("PASS: output lifecycle and fallback");
}
