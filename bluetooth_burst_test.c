/* Offline 48 kHz playback. Delayed packets catch up in order, with no
 * packet loss. Constant input excludes any benefit from prediction. */
#include "mixer.h"
#include <stdio.h>
#include <math.h>
#include <assert.h>

static uint32_t rng;
static unsigned pick(void){rng=1664525u*rng+1013904223u;return rng>>1;}
typedef struct {
    uint64_t stalls, empty, dropped, samples;
    double sum;
} totals;

static void trial(totals *v,unsigned frames,int kind,int phase){
    int16_t pcm[1024],out[240];
    for(int i=0;i<1024;i++)pcm[i]=2000;
    mixer_source *s=mixer_source_create(1,48000);
    assert(s);
    mixer_source_playing(s,1);
    rng=7891+phase*37+kind*235;
    int started=0,n=0;
    long next=0;
    mixer_source_statistics st;
    for(long clock=24*phase;clock<48000L*40;clock+=120) {
        while(next<=clock){
            mixer_source_push(s,pcm,frames,1);
            n++;
            long delay=pick()%(48*4);
            long normal=lround(n*(double)frames*(1+(phase-2)*.00015));
            int offset=(int)((normal/48)%7000);
            int extra=90+kind*15;
            const int gaps[]={0,370,1360};
            for(unsigned i=0;i<3;i++){
                int t=offset-gaps[i];
                if(normal>48000*3 && t>=0 && t<extra)delay+=(extra-t)*48;
            }
            if(normal+delay>next)next=normal+delay;
        }
        mixer_render(out,120);
        for(int i=0;i<120;i++){
            if(out[2*i])started=1;
            else if(started)v->empty++;
        }
        if(clock>=48000){
            mixer_source_get_statistics(s,&st);
            v->sum+=st.queued_ms;
            v->samples++;
        }
    }
    v->stalls+=st.underruns;
    v->dropped+=st.dropped_frames;
    mixer_source_destroy(s);
}

#ifndef COMPARE_ONLY
static void recovery(void){
    mixer_source *s=mixer_source_create(1,48000);
    assert(s);
    mixer_source_playing(s,1);
    mixer_source_statistics st;
    int16_t pcm[5760],out[240];
    for(int j=0;j<5760;j++)pcm[j]=1200;
    const unsigned expected[]={47,77,90,120};
    for(int j=0;j<4;j++){
        mixer_source_push(s,pcm,4800,1);
        for(int k=0;k<60;k++)mixer_render(out,120);
        mixer_source_get_statistics(s,&st);
        assert(st.target_ms==expected[j]);
    }
    mixer_source_push(s,pcm,5760,1);
    unsigned steady=0;
    for(unsigned t=0;t<180*400;t++){
        if(t%4==0)mixer_source_push(s,pcm,480,1);
        mixer_render(out,120);
        mixer_source_get_statistics(s,&st);
        if(!steady && st.target_ms==32)steady=t;
    }
    printf("After four gaps, back to 32 ms at %.2f s, final %.2f ms\n",steady/400.,st.queued_ms);
    assert(steady && steady<=135*400 && st.underruns==4 && !st.dropped_frames);
    assert(st.target_ms==32 && st.queued_ms<32);
    mixer_source_destroy(s);
}
#endif

int main(void){
    totals v={0};
    const unsigned sizes[]={480,960,1024};
    for(unsigned i=0;i<3;i++)
        for(int kind=0;kind<6;kind++)
            for(int phase=0;phase<5;phase++)trial(&v,sizes[i],kind,phase);
    printf("Bluetooth severe: queue %.2f ms, stalls %llu, empty %.2f ms, dropped %.2f ms\n",
        v.sum/v.samples,v.stalls,v.empty/48.,v.dropped/48.);
#ifndef COMPARE_ONLY
    recovery();
    assert(v.stalls<660 && v.sum/v.samples<111);
    assert(v.empty<48*15500 && v.dropped<48*2500);
#endif
}
