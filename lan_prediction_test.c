/* Predict a withheld 60 ms tone from noisy stereo history at 12 phases.
 * The reference excludes unpredictable noise. Never touch a device. */
#include "lan/audio_darwin.c"
#include <stdio.h>
#include <assert.h>
static int16_t q[QUEUE_FRAMES][2];
static uint32_t seed=13;
static double noise(void){seed=1664525*seed+1013904223;return ((double)(seed>>16)-32768)/32768;}
static double tone(double f,int i,int c){
    double t=2*M_PI*i/48000;
    return 9000*sin(f*t+c*0.4)+2800*cos(f*2*t+c)+1800*sin(f*3*t);
}
int main(void) {
    double freqs[]={82.41,110,146.83,196,261.63,311.13,440,523.25,659.25,880,1250.7};
    uint64_t end=QUEUE_FRAMES+20;
    double total=0,energy=0;
    for(unsigned k=0;k<sizeof(freqs)/sizeof(*freqs);k++) {
        double err=0,ref=0;
        unsigned long covered=0;
        for(int phase=0;phase<12;phase++) {
            for(int i=-8000;i<0;i++)for(unsigned c=0;c<2;c++)
                q[(end+i)%QUEUE_FRAMES][c]=(int16_t)(tone(freqs[k],i+phase*53,c)+noise()*4000);
            lan_bridge b={0};
            lan_bridge_begin(&b,q,end,end-8000);
            covered+=b.limit>48*48;
            for(int i=0;i<48*60;i++)for(unsigned c=0;c<2;c++) {
                double ideal=tone(freqs[k],i+phase*53,c);
                double diff=lan_predict(&b,i,c)-ideal;
                err+=diff*diff;ref+=ideal*ideal;
            }
        }
        total+=err;
        energy+=ref;
        printf("%.2f Hz: long predictions %lu/12, normalized RMS error %.3f\n",
               freqs[k],covered,sqrt(err/ref));
#ifndef COMPARE_ONLY
        assert(covered==12 && err<0.06*ref);
#endif
    }
    printf("Prediction normalized MSE %.6f\n",total/energy);
#ifndef COMPARE_ONLY
    assert(total<0.04*energy);
    lan_bridge b={0};
    /* No extrapolation of pre-flush PCM, or a stereo channel that stopped. */
    lan_bridge_begin(&b,q,end,end-7200);
    assert(!b.period_q4);
    for(int j=1;j<=96;j++)q[(end-j)%QUEUE_FRAMES][1]=0;
    lan_bridge_begin(&b,q,end,end-8000);
    assert(b.period_q4);
    for(unsigned i=0;i<b.limit;i++)assert(!lan_predict(&b,i,1));
    assert(!lan_predict(&b,b.limit,0));
    /* Unrelated noise on one channel cannot ride the periodic other one. */
    for(int j=1;j<=8000;j++)q[(end-j)%QUEUE_FRAMES][1]=(int16_t)(noise()*8000);
    lan_bridge_begin(&b,q,end,end-8000);
    assert(!b.period_q4);
    for(int j=1;j<=8000;j++) {
        q[(end-j)%QUEUE_FRAMES][0]=(int16_t)(tone(440,-j,0)*(j<500?0.05:1));
        q[(end-j)%QUEUE_FRAMES][1]=0;
    }
    lan_bridge_begin(&b,q,end,end-8000);
    assert(!b.period_q4);
#endif
}
