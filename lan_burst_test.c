/* Real mixer and audio callback, generated stereo tones mixed with two
 * independent noise streams. No sockets, hardware or private recordings.
 * Delayed batches arrive together, in order, without losing any samples. */
#include "lan/audio_darwin.c"
#include <assert.h>
#include <stdio.h>

#define PERIOD 512
#define SECONDS 180
#define PHASES 4

static int16_t audio[48000*2];
static uint32_t seed;
static int noise(void) {
    seed=1664525u*seed+1013904223u;
    return (int)(seed>>16)-32768;
}
typedef struct {
    double sum, tail;
    unsigned samples, tail_samples, near_silent;
    uint64_t stalls, unfilled, concealed, dropped;
} result;

static void trial(result *stats,const unsigned *gaps,size_t count,unsigned step,unsigned phase) {
    assert(lan_begin(0,100,1,""));
    seed=1234+phase;
    int16_t out[PERIOD*2];
    int peak=0;
    unsigned span=0;
    long next=480,prev=0;
    unsigned batch=0;
    for(long clock=phase*PERIOD/PHASES;clock<48000L*SECONDS;clock+=PERIOD) {
        while(next<=clock) {
            unsigned elapsed=(unsigned)((next-prev)/48);
            if(elapsed>=24)lan_risk(elapsed);
            lan_push(audio+960*(batch%100));
            lan_push(audio+960*(batch%100)+480);
            prev=next;
            batch++;
            unsigned delay=0;
            if(batch>=2700 && batch<15000 && (batch-2700)%step==0)
                delay=gaps[((batch-2700)/step)%count]-10;
            long t=(long)((batch+1)*480*1.0001)+48*delay+(noise()+32768)%145;
            if(t>next)next=t;
        }
        long queued=(long)(pc->written-pc->read+pc->remaining);
        assert(!lan_test_render(out,PERIOD));
        if(clock<2*48000)continue;
        double depth=(queued+(long)(pc->written-pc->read+pc->remaining))/96.0;
        stats->sum+=depth;
        stats->samples++;
        if(clock>48000L*(SECONDS-10)) {
            stats->tail+=depth;
            stats->tail_samples++;
        }
        for(unsigned i=0;i<PERIOD;i++) {
            int l=abs(out[2*i]),r=abs(out[2*i+1]);
            if(l>peak)peak=l;
            if(r>peak)peak=r;
            if(++span==48) {
                if(peak<500)stats->near_silent++;
                peak=0;span=0;
            }
        }
    }
    stats->stalls+=pc->stalls;
    stats->concealed+=pc->concealed;
    stats->unfilled+=pc->exhausted;
    stats->dropped+=pc->dropped_frames;
    lan_end();
}
static result run(const char *name,const unsigned *gaps,size_t count,unsigned step) {
    result v={0};
    for(unsigned i=0;i<PHASES;i++)trial(&v,gaps,count,step,i);
    printf("%s: mean %.2f ms, final 10s %.2f ms, stalls %llu, bridged %.2f ms, unfilled %.2f ms, near-silent %u ms, dropped %llu\n",
           name,v.sum/v.samples,v.tail/v.tail_samples,v.stalls,v.concealed/48.0,v.unfilled/48.0,v.near_silent,v.dropped);
    fflush(stdout);
    assert(!v.dropped);
    return v;
}
#ifndef COMPARE_ONLY
static void check_texture(void) {
    static int16_t history[QUEUE_FRAMES][2];
    lan_bridge b={0};
    unsigned peak[2]={12000,0};
    /* Straddle the ring boundary. Even when the older right channel
     * contained sound, an already silent channel must stay silent. */
    uint64_t end=QUEUE_FRAMES+512;
    for(unsigned i=0;i<2500;i++) {
        unsigned slot=(end-2500+i)%QUEUE_FRAMES;
        history[slot][0]=audio[i*2];
        history[slot][1]=i>=2404 ? 0 : audio[i*2+1];
    }
    assert(lan_texture(&b,history,end,end-2500,peak));
    assert(b.limit==LAN_TEXTURE && b.length==b.limit);
    for(unsigned i=0;i<b.limit;i++){
        assert(abs(b.cycle[i][0])<=12000 && !b.cycle[i][1]);
    }
    assert(!lan_predict(&b,b.limit,0));
    assert(!lan_texture(&b,history,end,end-500,peak));
    for(unsigned i=0;i<3000;i++) {
        unsigned slot=(end-3000+i)%QUEUE_FRAMES;
        history[slot][0]=audio[i*2];
        history[slot][1]=audio[i*2+1];
    }
    assert(lan_texture(&b,history,end,end-3000,peak));
    assert(b.limit==LAN_EXTENDED_TEXTURE && b.length==b.limit);
    for(unsigned i=0;i<b.limit;i++)assert(!b.cycle[i][1]);
    assert(!lan_predict(&b,b.limit,0));
    /* A loud event 50 ms ago must disqualify only the long segment. */
    for(unsigned i=2305;i<=2496;i++)history[(end-i)%QUEUE_FRAMES][0]=32000;
    assert(lan_texture(&b,history,end,end-3000,peak) && b.limit==LAN_TEXTURE);
    memset(history,0,sizeof(history));
    history[(end-10)%QUEUE_FRAMES][0]=30000;
    assert(!lan_texture(&b,history,end,end-2500,peak));
    lan_bridge_begin(&b,history,end,end-2500);
    assert(b.limit<=8*48);
    assert(lan_begin(0,100,1,""));
    for(unsigned i=0;i<33;i++)lan_push(audio);
    uint64_t trimmed=lan_trimmed();
    assert(trimmed>0);
    lan_clear();
    assert(lan_trimmed()==trimmed);
    lan_end();
    assert(!lan_trimmed());
}
#endif
int main(void) {
    seed=22;
    for(unsigned i=0;i<48000;i++){
        audio[2*i]=(int16_t)(10000*sin(220*i*2*M_PI/48000)+noise()/4);
        audio[2*i+1]=(int16_t)(9000*cos(330*i*2*M_PI/48000)+noise()/4);
    }
#ifndef COMPARE_ONLY
    check_texture();
    assert(lan_begin(0,100,1,""));
    lan_risk(95);
    observe(pc,30,OUTPUT_RATE);
    assert(pc->goal_ms>=100);
    for(int i=0;i<55;i++)observe(pc,100,OUTPUT_RATE);
    assert(pc->goal_ms>=100);
    for(int i=0;i<75;i++)observe(pc,30,OUTPUT_RATE);
    assert(pc->goal_ms<35);
    lan_risk(95);
    observe(pc,30,OUTPUT_RATE);
    assert(pc->goal_ms>=100);
    lan_clear();
    assert(!pc->clock.long_hold && !pc->goal_ms);
    lan_end();
#endif
    const unsigned light[]={25,28,30,29,31,25};
    const unsigned mixed[]={42,55,86,31,73,96,38,69,80,92,110,30,66,70,82};
    const unsigned severe[]={82,98,112,86,124,110,90,130,90,118,40,112};
    /* Occasional long gaps separated by nearly a minute of clean audio. */
    const unsigned sparse[]={95,98,99};
    const unsigned recurring[]={68,77,83,74,92,86,98,79,88,93,76};
    result e=run("recurring",recurring,11,1200);
    result d=run("sparse",sparse,3,5300);
    result a=run("light",light,sizeof(light)/sizeof(*light),300);
    result b=run("mixed",mixed,sizeof(mixed)/sizeof(*mixed),315);
    result c=run("severe",severe,sizeof(severe)/sizeof(*severe),45);
#ifndef COMPARE_ONLY
    /* Periodic material can trade the long reserve for synthesis.
     * Bound both the cost and the audible gaps against 2.0.4. */
    assert(e.stalls<=19 && !e.unfilled && !e.near_silent && e.sum/e.samples<78);
    assert(d.stalls<=3*PHASES && !d.unfilled && !d.near_silent && d.sum/d.samples<68);
    assert(a.sum/a.samples<49 && a.stalls<=3 && !a.unfilled);
    assert(b.sum/b.samples<92 && b.stalls<=30 && b.unfilled<=48*20 && b.near_silent<50);
    assert(c.sum/c.samples<110 && c.stalls<=45 && c.unfilled<=48*130 && c.near_silent<175);
    assert(c.tail/c.tail_samples<c.sum/c.samples);
    assert(!a.near_silent && !b.near_silent && !c.near_silent);
#else
    (void)e;(void)d;(void)a;(void)b;(void)c;
#endif
    /* A changing pitch cannot use the long predictor. Keep the original
     * conservative reserve tests for this branch. */
    seed=22;
    for(unsigned i=0;i<48000;i++){
        double t=i/48000.0;
        audio[2*i]=(int16_t)(10000*sin(2*M_PI*(175*t+430*t*t))+noise()/4);
        audio[2*i+1]=(int16_t)(9000*cos(2*M_PI*(770*t-280*t*t))+noise()/4);
    }
    e=run("sweep-recurring",recurring,11,1200);
    d=run("sweep-sparse",sparse,3,5300);
#ifndef COMPARE_ONLY
    assert(e.stalls<=6 && e.unfilled<=48*10 && e.sum/e.samples<92);
    assert(d.stalls<=PHASES && d.unfilled<=48*150 && d.sum/d.samples<94);
#else
    (void)e;(void)d;
#endif
    /* Exercise delays beyond the original 56-second protection window.
     * Delay two deliveries near seconds 27 and 117, with a changing pitch
     * first, then with uncorrelated noise. */
    const unsigned widely_spaced[]={101,110};
    result slow=run("sweep-90s",widely_spaced,2,9000);
    /* Unpredictable content gets no harmonic extension. Exercise the
     * reserve through a sequence of bunched deliveries and clean windows. */
    seed=22;
    for(unsigned i=0;i<48000;i++){
        audio[2*i]=noise()/2;
        audio[2*i+1]=noise()/2;
    }
    const unsigned bursts[]={54,104,105,110,96,114,101,142,84,92,103,103,103,104,
                             42,59,91,89,83,103,105,55,72,95,100,67,70};
    result f=run("noise-cluster",bursts,27,445);
    result white=run("noise-90s",widely_spaced,2,9000);
#ifndef COMPARE_ONLY
    assert(slow.stalls<=8 && slow.unfilled<110*48 && slow.sum/slow.samples<92);
    assert(white.stalls<=8 && white.unfilled<275*48 && white.sum/white.samples<92);
    assert(f.stalls<=14 && f.unfilled<255*48 && f.sum/f.samples<97);
#else
    (void)f;(void)slow;(void)white;
#endif
}
