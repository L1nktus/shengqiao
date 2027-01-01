/* Offline only. Compare final stereo PCM against analytic tones at the
 * playback clock's actual fractional positions. No audio device or files. */
#include "mixer.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static const double tau=6.2831853071795864769;
static double tone(unsigned rate,unsigned hz,double frame,unsigned channel) {
    return 16000*sin(tau*hz*frame/rate+channel*1.1);
}

static void quality(unsigned rate) {
    const unsigned frequencies[]={100,440,1000,2000,4000,8000,12000,16000,18000,20000};
    double linear=0,current=0;
    unsigned total=0;
    for(unsigned f=0;f<sizeof(frequencies)/sizeof(*frequencies);f++) {
        unsigned hz=frequencies[f];
        mixer_source *s=mixer_source_create(1,rate);
        assert(s);
        mixer_source_playing(s,1);
        int16_t input[4096],output[960];
        unsigned written=0,read=0,target=rate*32/1000;
        double phase=0,old_error=0,new_error=0;
        for(unsigned block=0;block<200;block++) {
            unsigned frames=block ? rate/100 : target;
            for(unsigned i=0;i<frames;i++)
                for(unsigned c=0;c<2;c++)
                    input[2*i+c]=(int16_t)lrint(tone(rate,hz,written+i,c));
            mixer_source_push(s,input,frames,2);
            written+=frames;
            for(unsigned j=0;j<4;j++)mixer_render(output+240*j,120);
            for(unsigned i=0;i<480;i++) {
                for(unsigned c=0;c<2;c++) {
                    double ideal=tone(rate,hz,read+phase,c);
                    double a=lrint(tone(rate,hz,read,c)),b=lrint(tone(rate,hz,read+1,c));
                    double e=lrint(a*(1-phase)+b*phase)-ideal;
                    double actual=output[2*i+c]-ideal;
                    old_error+=e*e;new_error+=actual*actual;
                    total++;
                }
                /* Reconstruct the same sample clock for both interpolators. */
                double error=((double)(written-read)-target)/target;
                phase+=(rate/48000.0)*(1+error*0.001);
                unsigned advance=(unsigned)phase;
                read+=advance;phase-=advance;
            }
        }
        mixer_source_statistics stats;
        mixer_source_get_statistics(s,&stats);
        assert(!stats.underruns && !stats.dropped_frames);
        assert(fabs(stats.queued_ms-(written-read)*1000.0/rate)<0.001);
        assert(new_error<old_error*1.02);
        linear+=old_error;current+=new_error;
        mixer_source_destroy(s);
    }
    printf("%u Hz stereo, 100 Hz to 20 kHz, RMS error (PCM units): linear %.3f, mixer %.3f, ratio %.2fx\n",
           rate,sqrt(linear/total),sqrt(current/total),sqrt(linear/current));
    assert(current*100<linear);
}

/* A packet becomes available 5 ms into the fourth 10 ms block.
 * There are 6 ms left. The third slice must see the new packet. */
static void late_packet(int deliver) {
    mixer_source *s=mixer_source_create(1,48000);
    assert(s);
    mixer_source_playing(s,1);
    int16_t input[1728],output[240];
    for(unsigned i=0;i<1728;i++)input[i]=1200;
    mixer_source_push(s,input,1728,1);
    for(unsigned j=0;j<16;j++) {
        if(deliver && j==14)mixer_source_push(s,input,960,1);
        mixer_render(output,120);
        if(deliver || j<14)for(unsigned i=0;i<240;i++)assert(output[i]==1200);
    }
    mixer_source_statistics stats;
    mixer_source_get_statistics(s,&stats);
    assert(stats.underruns==(deliver?0u:1u) && stats.target_ms==(deliver?32u:47u));
    assert(!stats.dropped_frames);
    mixer_source_destroy(s);
}

/* An overflow during a short callback must invalidate both cached
 * output and the previous waveform's filter history. */
static void overflow(void) {
    mixer_source *s=mixer_source_create(1,48000);
    assert(s);
    mixer_source_playing(s,1);
    int16_t input[7680],out[240];
    for(unsigned i=0;i<7680;i++)input[i]=10000;
    mixer_source_push(s,input,1728,1);
    mixer_render(out,120);
    assert(out[0]==10000);
    for(unsigned i=0;i<7680;i++)input[i]=-5000;
    mixer_source_push(s,input,7680,1);
    mixer_render(out,120);
    for(unsigned i=0;i<240;i++)assert(out[i]==-5000);
    mixer_source_destroy(s);
}

/* Interrupt a constant stereo signal partway through a short slice.
 * Measure the largest amplitude step on both sides of the gap. */
static void starvation_edge(unsigned rate,unsigned duration){
    mixer_source *s=mixer_source_create(1,rate);
    assert(s);
    mixer_source_playing(s,1);
    int16_t pcm[9600],out[240];
    for(int i=0;i<4800;i++){pcm[2*i]=12000;pcm[2*i+1]=-6000;}
    mixer_source_push(s,pcm,rate*duration/1000,2);
    int last=12000,max=0;
    unsigned first_missing=0,first_recovered=0;
    for(unsigned j=0;j<40;j++) {
        if(j==22)mixer_source_push(s,pcm,rate*60/1000,2);
        mixer_render(out,120);
        for(unsigned i=0;i<120;i++) {
            unsigned t=j*120+i;
            int cur=out[2*i];
            assert(cur>=0 && cur<=12000 && abs(cur+2*out[2*i+1])<=1);
            if(!cur && !first_missing)first_missing=t;
            if(cur && first_missing && !first_recovered)first_recovered=t;
            if(abs(cur-last)>max)max=abs(cur-last);
            last=cur;
        }
    }
    mixer_source_statistics st;
    mixer_source_get_statistics(s,&st);
    assert(st.underruns==1 && !st.dropped_frames && st.target_ms==47);
    printf("%u Hz %u ms: first silent frame %u, resumed %u, largest step %d\n",rate,duration,first_missing,first_recovered,max);
    assert(first_missing==duration*48 && first_recovered==22*120 && max<=250);
    mixer_source_destroy(s);
}
/* Withhold a stereo tone after a ring wrap. The right channel has gone
 * quiet. Check actual output, real consumption and bounded gap counters. */
static void bluetooth_gap(int action) {
    mixer_source *s=mixer_source_create(1,48000);
    assert(s);
    mixer_source_playing(s,1);
    int16_t input[1920],out[240];
    for(int j=0;j<40;j++){
        for(int i=0;i<960;i++){
            int frame=960*j+i;
            input[2*i]=(int16_t)tone(48000,440,frame,0);
            input[2*i+1]=j<38?(int16_t)tone(48000,440,frame,1):0;
        }
        mixer_source_push(s,input,960,2);
        if(j)for(int i=0;i<8;i++)mixer_render(out,120);
    }
    mixer_source_statistics st;
    for(int attempts=0;attempts<16;attempts++){
        mixer_render(out,120);
        mixer_source_get_statistics(s,&st);
        if(st.underruns)break;
    }
    assert(st.underruns==1 && !st.dropped_frames && st.target_ms==47);
    assert(st.queued_ms<0.1);
    for(unsigned j=0;j<6;j++){
        int peak=0;
        mixer_render(out,120);
        for(int i=0;i<120;i++){
            if(abs(out[2*i])>peak)peak=abs(out[2*i]);
            assert(!out[2*i+1]);
        }
        assert(peak>12000 && peak<=16000);
    }
    if(action==1)mixer_flush();
    if(action==2)mixer_source_playing(s,0);
    if(action==3)mixer_source_rate(s,44100);
    if(action==4)mixer_source_volume(s,0,127);
    if(action==5){
        for(int j=0;j<3;j++)mixer_source_push(s,input,960,2);
        mixer_render(out,120);
        mixer_source_get_statistics(s,&st);
        assert(st.queued_ms<51 && st.queued_ms>49 && !st.unfilled_frames);
        assert(st.concealed_frames>=720 && st.concealed_frames<=840);
        assert(out[238]!=0);
    }else{
        for(int j=0;j<110;j++){
            mixer_render(out,120);
            if(action || j>=11)for(int i=0;i<240;i++)assert(!out[i]);
        }
        mixer_source_get_statistics(s,&st);
        if(!action){
            assert(st.concealed_frames==42*48);
            assert(st.concealed_frames+st.unfilled_frames==250*48);
        }
    }
    mixer_source_destroy(s);
}

int main(void) {
    for(int j=0;j<=5;j++)bluetooth_gap(j);
    starvation_edge(48000,34);starvation_edge(44100,34);
    starvation_edge(48000,36);starvation_edge(44100,36);
    quality(44100);quality(48000);
    late_packet(1);late_packet(0);overflow();
    puts("PASS: late packet rescue and true starvation");
}
