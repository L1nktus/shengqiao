/* Offline performance comparison. Compile against either release's receiver.
 * One deterministic 10 ms capture batch becomes two adjacent 5 ms packets.
 * Integrate pending frames over time, including rendered but unsubmitted PCM.
 * No network, audio device, Bluetooth or pairing files are involved. */
#include "lan/audio_darwin.c"
#include <stdio.h>
#include <assert.h>
static unsigned seed;
static unsigned dice(void){seed=1664525u*seed+1013904223u;return seed;}

typedef struct {
    double area, measured, first, worst_first;
    uint64_t silent, underruns, dropped;
} result;

static void simulate(result *v, unsigned period, int test, int phase, int ppm) {
    seed=1234+phase;
    assert(lan_begin(0,100,1,""));
    int16_t input[960], out[2048];
    for(int i=0;i<480;i++){
        input[2*i]=10000+4000*sin(i*2*M_PI*1000/48000);
        input[2*i+1]=9000+3000*sin(i*2*M_PI*500/48000);
    }
    long nextpush=480, nextrender=phase*period/8, past=0, n=0;
    int started=0;
    while(nextrender<48000*120) {
        int push=nextpush<=nextrender;
        long now=push?nextpush:nextrender;
        if(past>=48000*2) {
            v->area+=(now-past)*(pc->written-pc->read+pc->remaining)/48.0;
            v->measured+=now-past;
        }
        past=now;
        if(push) {
            lan_push(input);lan_push(input+480);
            n++;
            int delay=test ? dice()%289 : 0;
            if(test && dice()%150==0)delay+=7*48;
            if(test==2 && n%500==0)delay+=45*48;
            long arrival=(long)((n+1)*480*(1.0+ppm/1e6))+delay;
            nextpush=arrival>now?arrival:now;
        } else {
            assert(lan_test_render(out,period)==0);
            for(unsigned i=0;i<period;i++) {
                if(!started && out[2*i]) {
                    double first=(now+i-480)/48.0;
                    v->first+=first;
                    v->worst_first=fmax(v->worst_first,first);
                    started=1;
                }
                if(now>48000*2 && !out[2*i] && !out[2*i+1])v->silent++;
            }
            nextrender+=period;
        }
    }
    assert(started);
    v->underruns+=pc->underruns;v->dropped+=pc->dropped_frames;
    lan_end();
}
int main(int argc,char** argv){
    int period=argc>1 ? atoi(argv[1]) : 512;
    int ppm=argc>2 ? atoi(argv[2]) : 100;
    int phases=argc>3 ? atoi(argv[3]) : 8;
    assert(period>0 && period<=1024 && phases>0 && phases<=8 && abs(ppm)<=500);
    for(int test=0;test<3;test++){
        result v={0};
        for(int phase=0;phase<phases;phase++)simulate(&v,period,test,phase,ppm);
        printf("period %d ppm %+d case %d start %.2f max %.2f mean %.2f ms, underruns %llu, silent %.2f ms, dropped %llu\n",
            period,ppm,test,v.first/phases,v.worst_first,v.area/v.measured,v.underruns,v.silent/48.0,v.dropped);
        fflush(stdout);
        if(period==512 && phases==8 && ppm==100) {
            if(test<2) {
                assert(!v.underruns && !v.silent && !v.dropped);
                assert(v.first/phases<31.0);
                assert(v.area/v.measured<(test ? 25.5 : 20.0));
            } else {
                assert(v.underruns<=14 && !v.dropped && v.silent<48*330);
            }
        }
    }
    return 0;
}
