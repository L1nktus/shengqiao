#include "mixer.h"
#include <assert.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <sched.h>
static _Atomic int done;
static _Atomic unsigned callbacks;
static int16_t samples[9600];
static void *reader(void *ctx) {
    (void)ctx;
    int16_t out[960];
    while(!done) {
        unsigned n=(callbacks%3==0)?480:120;
        mixer_render(out,n);
        for(unsigned i=0;i<2*n;i++)assert(out[i]>=0 && out[i]<=1200);
        callbacks++;
        sched_yield();
    }
    return NULL;
}
int main(void) {
    for(unsigned i=0;i<9600;i++)samples[i]=1200;
    mixer_source *s=mixer_source_create(1,48000);
    mixer_source_playing(s,1);
    int16_t out[960];
    for(unsigned i=0;i<4;i++){
        mixer_source_push(s,samples,4800,2);
        for(unsigned j=0;j<16;j++)mixer_render(out,480);
    }
    mixer_source_statistics a,b;
    mixer_source_get_statistics(s,&a);
    assert(a.target_ms==90);
    mixer_source_push(s,samples,4320,2);
    for(unsigned i=0;i<72000;i++){
        mixer_source_push(s,samples,480,2);
        for(unsigned k=0;k<4;k++)mixer_render(out+240*k,120);
        for(unsigned j=0;j<960;j++)assert(out[j]==1200);
        if(i==9999) {
            mixer_source_get_statistics(s,&b);
            assert(b.target_ms==32 && b.queued_ms<=32);
        }
    }
    mixer_source_get_statistics(s,&b);
    printf("720s stable: %u -> %u ms, queue %.2f ms\n",a.target_ms,b.target_ms,b.queued_ms);
    assert(b.target_ms==32 && b.underruns==a.underruns && b.dropped_frames==0);
    mixer_source_destroy(s);
    pthread_t th;assert(!pthread_create(&th,NULL,reader,NULL));
    for(unsigned i=0;i<1000;i++){
        s=mixer_source_create(i,48000);
        mixer_source_playing(s,1);
        for(unsigned j=0;j<80;j++){
            mixer_source_push(s,samples,128,2);
            mixer_source_volume(s,j,127);
            mixer_source_get_statistics(s,&a);
            if(j==26)mixer_flush();
            if(j==60)mixer_source_rate(s,44100);
        }
        mixer_source_destroy(s);
    }
    done=1;pthread_join(th,NULL);
    assert(callbacks && mixer_audio_contentions()==0);
    printf("PASS: 1000 lifecycle cycles, %u callbacks\n",(unsigned)callbacks);
}
