/* Synthetic packet clocks, no Bluetooth, settings or audio device. */
#include "mixer.h"
#include <assert.h>
#include <stdio.h>
#include <math.h>

static int16_t samples[4800],out[960];

static mixer_source *start(unsigned rate) {
    mixer_source *s=mixer_source_create(1,rate);
    assert(s);
    mixer_source_playing(s,1);
    return s;
}

static void run_clock(unsigned rate,int ppm,unsigned frames) {
    mixer_source *s=start(rate);
    mixer_source_statistics st;
    uint64_t next=0;
    double sum=0;
    unsigned count=0;
    for(uint64_t t=0;t<90000000;t+=frames*1000/48) {
        /* One 20 ms packet at a time, with a skewed sender clock. */
        if(t*(1000000+ppm)>=next) {
            mixer_source_push(s,samples,rate/50,1);
            next+=20000ULL*1000000;
        }
        mixer_render(out,frames);
        if(t>=60000000 && t%10000==0) {
            mixer_source_get_statistics(s,&st);
            sum+=st.queued_ms;
            count++;
        }
    }
    mixer_source_get_statistics(s,&st);
    double mean=sum/count;
    printf("%u Hz, %+d ppm, %u frames: final 30 s mean queue %.2f ms\n",
           rate,ppm,frames,mean);
    assert(!st.underruns && !st.dropped_frames && st.target_ms==32);
    if(frames==120)assert(mean>10 && mean<22);
    else assert(mean>22 && mean<32);
    mixer_source_destroy(s);
}

static void interruptions(void) {
    mixer_source *s=start(48000);
    mixer_source_statistics st;
    unsigned recovered=0;
    for(unsigned i=0;i<120*400;i++) {
        /* Two 60 ms stalls, preserving order and all delayed frames. */
        unsigned pos=i%1200;
        if(i<2400 && pos==264)mixer_source_push(s,samples,2880,1);
        if(i%8==0 && !(i<2400 && pos>=240 && pos<264))
            mixer_source_push(s,samples,960,1);
        mixer_render(out,120);
        mixer_source_get_statistics(s,&st);
        if(i==1200)assert(st.target_ms==47);
        if(i==2400)assert(st.target_ms==77);
        if(i>2400 && st.target_ms==32 && !recovered)recovered=i;
    }
    assert(st.underruns==2 && st.dropped_frames==0);
    assert(recovered && recovered<100*400);
    printf("Two stalls, refill target back at 32 ms at %.2f s\n",recovered/400.0);
    mixer_flush();
    mixer_source_get_statistics(s,&st);
    assert(st.queued_ms==0 && st.target_ms==32);
    mixer_source_push(s,samples,1535,1);
    mixer_render(out,120);
    assert(out[0]==0);
    mixer_source_push(s,samples,1,1);
    for(unsigned j=0;j<3;j++){mixer_render(out,120);assert(out[0]==0);}
    mixer_render(out,120);
    assert(out[0]==1000);
    mixer_source_destroy(s);
}

/* Seven or eight 128-frame decodes at each delivery. Offset every 43rd
 * batch by 6 ms and one later batch by 14 or 16 ms. Check both a small
 * delay that should fit entirely and a larger one that may still starve. */
static void alternating(unsigned rate,int delay) {
    int16_t input[1024],output[240];
    for(unsigned i=0;i<1024;i++)input[i]=5000;
    unsigned stalls=0,missing=0,depths=0;
    double average=0;
    for(unsigned phase=0;phase<8;phase++){
        mixer_source *s=mixer_source_create(1,rate);
        assert(s);
        mixer_source_playing(s,1);
        unsigned batch=0;
        double next=0;
        unsigned total=0;
        unsigned seed=421+phase;
        mixer_source_statistics st={0};
        for(unsigned t=phase*60;t<70*48000;t+=120){
            while(next<=t){
                unsigned n=896+(batch%2)*128;
                mixer_source_push(s,input,n,1);
                total+=n;
                batch++;
                seed=seed*1664525u+1013904223u;
                double offset=(seed>>16)%144;
                if(batch%43==4)offset+=48*6;
                if(batch==2690) offset+=48*delay;
                next=total*48000.0/rate+offset;
            }
            mixer_render(output,120);
            if(t<2*48000)continue;
            for(unsigned i=0;i<120;i++)if(!output[2*i])missing++;
            mixer_source_get_statistics(s,&st);
            average+=st.queued_ms;
            depths++;
        }
        assert(!st.dropped_frames);
        stalls+=st.underruns;
        mixer_source_destroy(s);
    }
    assert(average/depths<26);
    if(delay==14)assert(!stalls && !missing);
    if(delay==16)assert(stalls<=3 && missing<48*80);
    printf("%u Hz alternating, late by %d ms: mean %.2f ms, %u underruns, %.2f ms silent\n",
        rate,delay,average/depths,stalls,missing/48.0);
}
int main(void) {
    alternating(48000,14);alternating(44100,14);
    alternating(48000,16);alternating(44100,16);
    for(unsigned i=0;i<4800;i++)samples[i]=1000;
    for(int ppm=-400;ppm<=400;ppm+=400) {
        run_clock(44100,ppm,120);
        run_clock(48000,ppm,120);
    }
    run_clock(48000,0,480);
    interruptions();
    puts("PASS: clock skew, stable queue, 480-frame fallback, stalls and flush");
}
