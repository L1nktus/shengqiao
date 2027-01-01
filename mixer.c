#include "mixer.h"
#include "resampler.h"
#include <math.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifndef MIXER_NO_AUDIO
#include <portaudio.h>
#endif
#define QUEUE_FRAMES 32768u
#define MAX_BUFFER_MS 160u
#define BT_BURST_LIMIT_MS 200u
#define BT_BURST_TARGET_MS 120u
#define OUTPUT_RATE 48000u
#include "lan/continuity.h"
#ifdef MIXER_LAN
/* The LAN helper sees 5 ms packets and uses a separate mixer instance. */
#define LAN_LARGE_RESERVE_MS 16u
static _Atomic unsigned lan_minimum_ms = 20u;
/* Set and consumed exclusively on the output callback thread. */
static int lan_large_callback;
#define TARGET_BUFFER_MS atomic_load_explicit(&lan_minimum_ms,memory_order_relaxed)
#elif defined(OFFLINE_REPLAY)
extern unsigned replay_target;
#define TARGET_BUFFER_MS replay_target
#else
#define TARGET_BUFFER_MS MIXER_DEFAULT_TARGET_MS
#endif
#define MAX_TARGET_BUFFER_MS 90u
#define SLOTS 64u
#define MIX_FRAMES 480u
#define FAST_FRAMES 120u
_Static_assert(MIX_FRAMES % FAST_FRAMES == 0, "whole output slices");
/* Queue observations use the output sample clock, not wall time. */
typedef struct {
    double sum,low,high,goal,drift,command;
    unsigned samples,seconds,hold;
    uint32_t alarms;
#ifdef MIXER_LAN
    double peak;
    unsigned peak_hold, long_hold, recovery_hold;
#endif
} pacing;

_Static_assert(ATOMIC_POINTER_LOCK_FREE==2 && ATOMIC_LLONG_LOCK_FREE==2 &&
               ATOMIC_INT_LOCK_FREE==2,"requires lock-free audio atomics");

/* A normal push can never reach the filter history behind read. Larger
 * writes detach the callback before touching any queue slots. */
_Static_assert(QUEUE_FRAMES > 96000u*BT_BURST_LIMIT_MS/1000+TAPS,"filter history");

/* One BTstack run-loop thread owns creation, control and writing, and one
 * PortAudio callback consumes. Absolute positions prevent wrap ambiguity.
 * Never allocate, wait for the writer or acquire a mutex in the callback. */
struct mixer_source {
    unsigned id, rate, slot;
    int playing, primed, rebuffering;
    pacing clock;
    lan_bridge bridge;
    _Atomic uint64_t concealed, exhausted;
#ifdef MIXER_LAN
    uint64_t overflow_frames, padding_frames; /* producer only, excludes intentional resets */
    _Atomic uint64_t stalls;
    _Atomic unsigned risk_ms, goal_ms;
#else
    int fade_pending;
    unsigned gap_age;
#endif
    unsigned fallback_stable;
    double phase;
    /* Callback-owned, invalidated by the owner only while detached. */
    unsigned remaining, block_size, slice_budget;
    uint64_t history_start;
    double block[2*MIX_FRAMES];
    _Atomic unsigned level, target_ms;
    _Atomic uint64_t read, written, underruns;
    uint64_t peak_count, dropped_frames;
    int16_t queue[QUEUE_FRAMES][2];
};
static mixer_source *owned[SLOTS];  /* run loop only */
static _Atomic(mixer_source *) live[SLOTS];
static _Atomic unsigned rendering;
static _Atomic unsigned master = 10000;
static _Atomic uint64_t clipped, output_underruns, output_contentions;
static _Atomic unsigned output_latency_us;

/* Only the owner waits during removal, reset or exceptional overflow.
 * Sequential consistency ensures a reader either finishes using the old
 * pointer before reclamation or sees the cleared slot. */
static void detach(mixer_source *s) {
    if (!atomic_exchange(&live[s->slot], NULL)) return;
    const struct timespec delay={0,50000};
    while (atomic_load(&rendering)) nanosleep(&delay,NULL);
}
static void publish(mixer_source *s) {
    if(s->playing) atomic_store(&live[s->slot],s);
}
static void reset(mixer_source *s, unsigned keep, int count_drops) {
    uint64_t count=s->written-s->read;
    if(count>keep) {
        if(count_drops) s->dropped_frames+=count-keep;
        s->read=s->written-keep;
    }
    s->bridge.length=0;
#ifdef MIXER_LAN
    s->risk_ms=0;s->goal_ms=0;
#else
    s->fade_pending=0;
#endif
    s->remaining=0; s->slice_budget=0; s->history_start=s->read; s->phase=0;
    s->clock=(pacing){0}; s->fallback_stable=0; s->primed=0; s->rebuffering=0;
    s->target_ms=TARGET_BUFFER_MS;
}
static void recover_single(void) {
    mixer_source *one=NULL;
    for(unsigned i=0;i<SLOTS;i++) if(owned[i] && owned[i]->playing) {
        if(one)return;
        one=owned[i];
    }
    if(one) {
        detach(one);
        reset(one,one->rate*TARGET_BUFFER_MS/1000,1);
        publish(one);
    }
}
mixer_source *mixer_source_create(unsigned id, unsigned rate) {
    if(rate<8000 || rate>96000)return NULL;
    unsigned i=0; while(i<SLOTS && owned[i])i++;
    if(i==SLOTS)return NULL;
    mixer_source *s=calloc(1,sizeof(*s));
    if(!s)return NULL;
    init_resampler();
    s->slot=i;s->id=id;s->rate=rate;s->target_ms=TARGET_BUFFER_MS;
    s->level=12700;owned[i]=s;
    return s;
}
void mixer_source_destroy(mixer_source *s) {
    if(!s)return;
    detach(s);owned[s->slot]=NULL;
    if(s->playing) recover_single();
    free(s);
}
void mixer_source_rate(mixer_source *s,unsigned rate) {
    if(!s || rate<8000 || rate>96000)return;
    detach(s);s->rate=rate;reset(s,0,0);publish(s);
}
void mixer_source_volume(mixer_source *s,unsigned percent,unsigned remote) {
    if(s)s->level=(percent>100?100:percent)*(remote>127?127:remote);
}
void mixer_source_playing(mixer_source *s,int playing) {
    if(!s)return;
    int was=s->playing;
    if(!playing)detach(s);
    s->playing=playing;
    if(!playing){reset(s,0,0);if(was)recover_single();}
    else publish(s);
}
#ifdef MIXER_LAN
/* The sender pads a notification with up to 50 ms of zeroes. If the
 * first queue is already full and ends in silence, discard excess padding
 * rather than the notification. This check runs only on overflow with the
 * callback detached. Neither the current nor retained audio is rewritten. */
static int lan_cold_padding(mixer_source *s,uint64_t r,uint64_t w,
                             const int16_t *samples,size_t frames,unsigned channels) {
    if(s->rate!=OUTPUT_RATE || r!=s->overflow_frames || frames!=240 ||
       w>QUEUE_FRAMES || w-r<480)return 0;
    for(size_t i=0;i<frames*channels;i++)if(samples[i])return 0;
    for(uint64_t i=w-480;i<w;i++)if(s->queue[i][0] || s->queue[i][1])return 0;
    return 1;
}

/* During a slow device open several complete queues may arrive before
 * the first callback. read advances only for playback, flushes and trims:
 * equality with the trim count means no original sample has been taken.
 * Use the untouched first 12 ms only before the first ring wrap. Repeated
 * trims then all crossfade from the same clean onset, never an old blend.
 * The owner has detached the callback. Queue depth remains unchanged. */
static void lan_keep_onset(mixer_source *s,uint64_t old_read,uint64_t written,
                           size_t frames,uint64_t keep) {
    enum { lead=10*48, fade=2*48, prefix=lead+fade };
    if(s->rate!=OUTPUT_RATE || old_read!=s->overflow_frames ||
       written+frames>QUEUE_FRAMES || keep<frames+prefix || s->read<prefix)return;
    int16_t (*dst)[2]=s->queue+s->read;
    memcpy(dst,s->queue,lead*sizeof(*dst));
    for(unsigned i=0;i<fade;i++) {
        double x=(i+1.0)/fade;
        double mix=x*x*(3-2*x);
        for(unsigned c=0;c<2;c++){
            double first=s->queue[lead+i][c];
            dst[lead+i][c]=(int16_t)lrint(first+(dst[lead+i][c]-first)*mix);
        }
    }
}
#endif
void mixer_source_push(mixer_source *s,const int16_t *samples,size_t frames,unsigned channels) {
    if(!s || !samples || channels<1 || channels>2 || !frames)return;
    if(frames>QUEUE_FRAMES) {
        s->dropped_frames+=frames-QUEUE_FRAMES;
        samples+=(frames-QUEUE_FRAMES)*channels;frames=QUEUE_FRAMES;
    }
    uint64_t w=atomic_load_explicit(&s->written,memory_order_relaxed);
    uint64_t r=atomic_load_explicit(&s->read,memory_order_acquire);
    unsigned limit=MAX_BUFFER_MS;
#ifndef MIXER_LAN
    /* A delayed batch may catch up all at once. Allow transient excess
     * after a second rapid starvation at 48 kHz (+15 then +30 ms).
     * Preserve real samples without raising the refill target. */
    if(s->rate==OUTPUT_RATE && s->target_ms>=TARGET_BUFFER_MS+45)
        limit=BT_BURST_LIMIT_MS;
#endif
    int overflow=w-r+frames>s->rate*limit/1000;
    if(overflow) {
        detach(s);
        r=s->read;
        if(w-r+frames>s->rate*limit/1000) {
#ifdef MIXER_LAN
            if(lan_cold_padding(s,r,w,samples,frames,channels)) {
                s->dropped_frames+=frames;
                s->padding_frames+=frames;
                publish(s);
                return;
            }
#endif
            uint64_t keep=s->rate*s->target_ms/1000;
            s->dropped_frames+=w-r+frames-keep;
            s->read=w+frames-keep;
            s->clock=(pacing){0};s->fallback_stable=0;s->phase=0;s->history_start=s->read;
            s->remaining=0;s->slice_budget=0;
            s->bridge.length=0;
#ifdef MIXER_LAN
            lan_keep_onset(s,r,w,frames,keep);
            s->overflow_frames+=w-r+frames-keep;
            s->risk_ms=0;s->goal_ms=0;
#else
            s->fade_pending=0;
#endif
        }
    }
    for(size_t i=0;i<frames;i++) {
        size_t index=(w+i)%QUEUE_FRAMES;
        s->queue[index][0]=samples[i*channels];
        s->queue[index][1]=samples[i*channels+channels-1];
    }
    if(w+frames-r>s->peak_count)s->peak_count=w+frames-r;
    atomic_store_explicit(&s->written,w+frames,memory_order_release);
    if(overflow)publish(s);
}
void mixer_source_get_statistics(mixer_source *s,mixer_source_statistics *stats) {
    memset(stats,0,sizeof(*stats));
    if(!s)return;
    uint64_t r=s->read;
    stats->queued_ms=(s->written-r)*1000.0/s->rate;
    stats->peak_queued_ms=s->peak_count*1000.0/s->rate;
    stats->underruns=s->underruns;stats->dropped_frames=s->dropped_frames;
    stats->target_ms=s->target_ms;
    stats->concealed_frames=s->concealed;
    stats->unfilled_frames=s->exhausted;
}
void mixer_flush(void) {
    for(unsigned i=0;i<SLOTS;i++)if(owned[i]){
        mixer_source *s=owned[i];detach(s);reset(s,0,1);publish(s);
    }
}
void mixer_set_master(unsigned volume,unsigned gain) {
    master=(volume>100?100:volume)*(gain<100?100:gain>400?400:gain);
}

/* One observation per output callback, weighted by frames. Include audio
 * already rendered but still pending in the 480-frame block. The difference
 * between mean and trough is insensitive to a constant queue offset. */
static void observe(mixer_source *s, double depth, unsigned frames) {
    pacing *p=&s->clock;
    if(!p->samples)p->high=p->low=depth;
    p->low=fmin(p->low,depth);
    p->high=fmax(p->high,depth);
    p->sum+=depth*frames;
    p->samples+=frames;
    if(p->samples<OUTPUT_RATE)return;
    double average=p->sum/p->samples;
    p->sum=0;p->samples=0;
    p->seconds++;
    double swing=average-p->low;
    /* Reserve another full block beyond recent fluctuations. */
    double needed=fmax(TARGET_BUFFER_MS-7.0,swing+10.0);
#ifndef MIXER_LAN
    /* Keep up to 2 ms more headroom when the observed Bluetooth swing
     * approaches the steady-state floor. Never increase the startup
     * threshold or the reserve for already large delivery bursts. */
    needed=fmax(needed,fmin(TARGET_BUFFER_MS,swing+12.0));
#else
    /* Large LAN callbacks are drained in short slices, so their measured
     * swing already includes most of the hardware period. Reduce the
     * reserve only when the range fits evenly spaced 10 ms capture bursts. */
    if(lan_large_callback) {
        double period=TARGET_BUFFER_MS-LAN_LARGE_RESERVE_MS;
        if(p->high-p->low<=period+10.5 && swing<=period*0.5+6.0)
            needed=fmax(TARGET_BUFFER_MS-8.0,swing+6.0);
        else
            needed=fmax(needed,18.5+period*0.5);
    }
#endif
    p->alarms=(p->alarms<<1) | (swing>20.0);
    if(p->seconds==1) {
        p->goal=s->target_ms;
#ifdef MIXER_LAN
        p->hold=lan_large_callback && s->target_ms==TARGET_BUFFER_MS ? 3 : 12;
#else
        p->hold=12;
#endif
    }
    /* A single burst is cheaper to recover from than repeated stalls.
     * Retain the larger margin for 50 s after three bad windows in 32 s. */
#ifndef MIXER_LAN
    if(swing>20.0) {
        needed=fmax(needed,TARGET_BUFFER_MS+4.0);
        unsigned hold=__builtin_popcount(p->alarms)>=3 ? 50 : 14;
        if(hold>p->hold)p->hold=hold;
    }
#else
    /* Keep ordinary jitter separate from the short-lived reserve for
     * large bursts. Frequent small gaps must not keep a 100+ ms queue
     * forever. The callback never waits to fill either reserve. */
    unsigned risk=atomic_exchange_explicit(&s->risk_ms,0,memory_order_relaxed);
    if(risk>=24)needed=fmax(needed,risk+(risk<36 ? 10.0 : 20.0));
    if(swing>20.0 || risk>=36) {
        needed=fmax(needed,TARGET_BUFFER_MS+4.0);
        unsigned hold=__builtin_popcount(p->alarms)>=3 ? 50 : 20;
        if(hold>p->hold)p->hold=hold;
    }
    double peak=fmax(swing+10.0,risk+7.0);
    /* A long gap can recur after tens of clean seconds. Only extend
     * protection for an isolated spike, not every busy jitter window. */
    if(risk>=85 && !(p->alarms&254u))p->long_hold=56;
    else if(risk>=60 && !(p->alarms&254u) && p->long_hold<20)p->long_hold=20;
    else if(p->long_hold)p->long_hold--;
    if(p->seconds>8 && !(p->alarms&255u))p->peak_hold=0;
    if(peak>=80.0 && peak>=p->peak-8.0) {
        p->peak=fmin(123.0,fmax(peak,p->peak));
        p->peak_hold=__builtin_popcount(p->alarms)>=3 ? 24 : 14;
    } else if(p->peak_hold)p->peak_hold--;
    else p->peak=fmax(0.0,p->peak-2.0);
    /* Skip the extended reserve only when current real PCM supports
     * prediction. Re-evaluate after a change of content, never rely on
     * a past gap's template. No additional work on a healthy stream. */
    int calm=p->seconds>16 && !(p->alarms&0xffffu) && risk<24;
    if(p->long_hold || (calm && p->goal>40 && p->hold)) {
        if(lan_harmonic(NULL,s->queue,s->read,s->history_start,NULL)) {
            p->long_hold=0;
            if(calm)p->hold=0;
        }
    }
    if(p->long_hold)p->peak=fmax(p->peak,104.0);
    /* During recovery, a single predictable note need not represent
     * the next gap. Retain a smaller reserve for longer after a large
     * delivery delay and a stall with no harmonic continuation. */
    if(risk>=80 && s->target_ms>=64 && !s->bridge.period_q4)
        p->recovery_hold=90;
    if(p->recovery_hold) {
        p->recovery_hold--;
        p->peak=fmax(p->peak,96.0);
    }
    needed=fmin(needed,80.0);
#endif
    if(needed>p->goal) {
        p->goal=needed;
        if(p->hold<10)p->hold=10;
    } else if(p->hold)p->hold--;
#ifdef MIXER_LAN
    else if(p->goal>36.0)p->goal=fmax(needed,p->goal-1.5);
#endif
    else p->goal=fmax(needed,p->goal-0.75);
#ifdef MIXER_LAN
    p->goal=fmax(15.0,fmin(p->goal,80.0));
    /* Leave room for the largest recent positive swing plus a capture
     * batch and scheduling slack before the 160 ms trim boundary. */
    double ceiling=MAX_BUFFER_MS-14.0-(p->high-average);
    double goal=fmax(15.0,fmin(fmax(p->goal,p->peak),ceiling));
    atomic_store_explicit(&s->goal_ms,(unsigned)round(goal),memory_order_relaxed);
#else
    double ceiling=fmin(MAX_TARGET_BUFFER_MS,MAX_BUFFER_MS-20.0-(p->high-average));
    if(s->target_ms>MAX_TARGET_BUFFER_MS)
        ceiling=fmin(BT_BURST_TARGET_MS,BT_BURST_LIMIT_MS-20.0-(p->high-average));
    p->goal=fmax(20.0,fmin(p->goal,ceiling));
    double goal=p->goal;
#endif
    if(p->seconds>=2) {
        /* Playback speed varies by at most 0.3% after warm-up. The
         * refill threshold is separate and never goes below startup. */
        double delta=average-goal;
        p->command=fmax(-0.003,fmin(0.003,delta*0.00025));
        s->target_ms=(unsigned)fmax(TARGET_BUFFER_MS,fmin(s->target_ms,round(p->goal)));
    }
}

#ifndef MIXER_LAN
/* Share the 48 kHz predictor only on the short callback path. Require
 * recent variation and a plausible continuation. Never turn a single
 * impulse, silence or steady DC into a sustained note. */
static void bluetooth_bridge(mixer_source *s,uint64_t end) {
    lan_bridge *b=&s->bridge;
    b->length=0;
    if(s->rate!=OUTPUT_RATE || end-s->history_start<480)return;
    double low=1e30,high=0;
    for(unsigned j=0;j<5;j++) {
        double energy=0;
        for(unsigned c=0;c<2;c++) {
            double sum=0,power=0;
            for(unsigned i=1;i<=96;i++) {
                double v=s->queue[(end-96*j-i)%QUEUE_FRAMES][c];
                sum+=v;power+=v*v;
            }
            energy+=power-sum*sum/96;
        }
        low=fmin(low,energy);high=fmax(high,energy);
    }
    if(low<96*16*16 || low<high*0.015)return;
    lan_bridge_begin(b,s->queue,end,s->history_start);
    if(!b->length || b->limit<=8*48) {b->length=0;return;}
    if(b->limit>42*48)b->limit=42*48;
}

/* Write only into the existing silent portion of this callback. Keep
 * packet timing, real sample consumption and refill checks unchanged. */
static void fill_bluetooth_gap(mixer_source *s,double *out,unsigned frames) {
    lan_bridge *b=&s->bridge;
    unsigned n=0;
    if(b->length) {
        for(;n<frames && b->age<b->limit;n++,b->age++)
            for(unsigned c=0;c<2;c++)
                out[2*n+c]=lan_predict(b,b->age,c);
        if(n)s->concealed+=n;
    }
    if(s->gap_age<OUTPUT_RATE/4) {
        unsigned count=OUTPUT_RATE/4-s->gap_age;
        if(count>frames)count=frames;
        if(count>n)s->exhausted+=count-n;
        s->gap_age+=count;
    }
}

/* Soften an actual Bluetooth starvation boundary inside the valid PCM.
 * No extra output samples, delay, synthesis or change to the refill target.
 * Silence already submitted to the device cannot be edited. */
static void taper_edge(double *out,unsigned valid,int fade_in) {
    unsigned n=valid<48 ? valid : 48;
    for(unsigned i=0;i<n;i++) {
        unsigned at=fade_in ? i : valid-1-i;
        double gain=(i+1.0)/(n+1.0);
        out[2*at]*=gain;
        out[2*at+1]*=gain;
    }
}
#endif
/* Normally render 10 ms as before. When this block could run dry,
 * render one 2.5 ms slice at a time and recheck arrivals at the next
 * callback. Recheck refill on each slice following a real underrun. */
static void prepare_block(mixer_source *s,int fast) {
    double *out=s->block;
    uint64_t r=atomic_load_explicit(&s->read,memory_order_relaxed);
    uint64_t w=atomic_load_explicit(&s->written,memory_order_acquire);
    unsigned ms=s->target_ms;
    unsigned target=s->rate*ms/1000;
#ifdef MIXER_LAN
    /* A burst of late packets can resume at the original threshold.
     * Grow the longer-term reserve gradually, without waiting in silence. */
    unsigned resume=s->rate*TARGET_BUFFER_MS/1000;
    unsigned start=s->rebuffering ? resume : target;
#else
    unsigned start=target;
#endif
    int warmup=!fast || s->clock.seconds<2;
    /* Smooth the correction over about 400 ms. */
    if(!warmup && !s->slice_budget)
        s->clock.drift+=0.025*(s->clock.command-s->clock.drift);
    if(!s->slice_budget && s->primed && w-r<s->rate*11/1000)
        s->slice_budget=MIX_FRAMES;
    unsigned frames=s->slice_budget ? FAST_FRAMES : MIX_FRAMES;
    if(s->slice_budget)s->slice_budget-=frames;
    if(fast && s->rebuffering && w-r<target)frames=FAST_FRAMES;
    s->remaining=s->block_size=frames;
    memset(out,0,2*frames*sizeof(*out));
    if(!s->primed && (w-r<start || (!fast && frames==FAST_FRAMES))) {
#ifndef MIXER_LAN
        if(fast && s->rebuffering)fill_bluetooth_gap(s,out,frames);
#endif
        return;
    }
    s->primed=1;
    s->rebuffering=0;
    double phase=s->phase;
    for(size_t i=0;i<frames;i++) {
        uint64_t count=w-r;
        if(count<2) {
            /* A second failure within five seconds needs more than
             * the normal 15 ms step. */
            unsigned step=fast && ms>TARGET_BUFFER_MS && s->clock.seconds<5 ? 30 : 15;
#ifdef MIXER_LAN
            /* Keep only real, valid samples in the staged block. */
            s->remaining=s->block_size=(unsigned)i;
            lan_bridge_begin(&s->bridge,s->queue,r,s->history_start);
            if(s->bridge.length) {
                s->stalls++;
                step=ms<64 ? 64-ms : ms<80 ? 80-ms : 0;
            } else step=0;
            s->goal_ms=ms+step;
#else
            s->gap_age=0;
            if(fast)bluetooth_bridge(s,r);
            s->fade_pending=fast && !s->bridge.length;
            if(fast) {
                if(s->fade_pending)taper_edge(out,(unsigned)i,0);
                fill_bluetooth_gap(s,out+2*i,frames-(unsigned)i);
            }
#endif
            s->underruns++;s->primed=0;s->rebuffering=1;
            s->history_start=r;phase=0;
#ifdef MIXER_LAN
            /* Keep an active reserve across audible non-periodic gaps.
             * Drop the incomplete measurement and old rate correction. */
            if(s->bridge.length && (!s->bridge.period_q4 || s->clock.recovery_hold))
                s->clock=(pacing){.peak=s->clock.peak,.peak_hold=s->clock.peak_hold,
                    .long_hold=s->clock.long_hold,.recovery_hold=s->clock.recovery_hold,
                    .hold=12,.goal=ms+step,.seconds=2};
            else
#endif
                s->clock=(pacing){0};
            unsigned cap=MAX_TARGET_BUFFER_MS;
#ifndef MIXER_LAN
            if(fast && s->rate==OUTPUT_RATE && ms>=MAX_TARGET_BUFFER_MS)
                cap=BT_BURST_TARGET_MS;
#endif
            s->target_ms=ms+step>cap ? cap : ms+step;
            break;
        }
        if(s->rate<=OUTPUT_RATE && r-s->history_start>=HALF_TAPS-1 &&
           count>HALF_TAPS && phase<1.0) {
            size_t start=(r-(HALF_TAPS-1))%QUEUE_FRAMES;
            if(start+TAPS<=QUEUE_FRAMES) {
                resample_stereo(s->queue+start,phase,out+2*i);
            } else {
                int16_t window[TAPS][2];
                size_t tail=QUEUE_FRAMES-start;
                memcpy(window,s->queue+start,tail*sizeof(*window));
                memcpy(window+tail,s->queue,(TAPS-tail)*sizeof(*window));
                resample_stereo(window,phase,out+2*i);
            }
        } else {
            /* Never wait for filter taps or read across a reset. */
            size_t a=r%QUEUE_FRAMES,b=(r+1)%QUEUE_FRAMES;
            for(unsigned c=0;c<2;c++)
                out[2*i+c]=s->queue[a][c]*(1-phase)+s->queue[b][c]*phase;
        }
        double error=((double)count-target)/target;
        double drift=!warmup ? s->clock.drift : fmax(-0.004,fmin(0.004,error*0.001));
        phase+=(s->rate/(double)OUTPUT_RATE)*(1+drift);
        size_t advance=(size_t)phase;
        if(advance>=count)advance=count-1;
        r+=advance;phase-=advance;
    }
    if(s->primed && s->bridge.length)lan_join(&s->bridge,out,frames);
#ifndef MIXER_LAN
    if(s->primed && s->fade_pending) {
        if(fast)taper_edge(out,frames,1);
        s->fade_pending=0;
    }
#endif
    s->phase=phase;
    /* 480-frame fallback: retain the original slow recovery. */
    if(!fast) {
        if(!s->primed || ms<=TARGET_BUFFER_MS || w-r<s->rate*15/1000)
            s->fallback_stable=0;
        else if((s->fallback_stable+=frames)>=60u*OUTPUT_RATE) {
            s->target_ms=ms-5<TARGET_BUFFER_MS ? TARGET_BUFFER_MS : ms-5;
            s->fallback_stable=0;
        }
    }
    atomic_store_explicit(&s->read,r,memory_order_release);
}
static void mix_block(mixer_source *s,double *out,size_t frames) {
    const double volume=s->level/12700.0;
#ifdef MIXER_LAN
    /* CoreAudio may ask for 128 or 256 frames. The last short slice
     * belongs to the same stream and must not reset the pacing clock. */
    int fast=frames<=FAST_FRAMES;
    unsigned step=(unsigned)frames;
#else
    int fast=frames==FAST_FRAMES;
    unsigned step=FAST_FRAMES;
#endif
    uint64_t queued=atomic_load_explicit(&s->written,memory_order_acquire)
                   -atomic_load_explicit(&s->read,memory_order_relaxed);
    double depth=queued*1000.0/s->rate+s->remaining*1000.0/OUTPUT_RATE;
    if(fast)s->fallback_stable=0;
    else s->clock=(pacing){0};
    while(frames) {
#ifdef MIXER_LAN
        /* Mix only the requested portion of a gap. Recheck incoming
         * packets at the very next slice; never queue predictions. */
        if(!s->remaining && !s->primed && (lan_large_callback || s->rebuffering) &&
           atomic_load_explicit(&s->written,memory_order_acquire)-s->read <
                s->rate*TARGET_BUFFER_MS/1000) {
            lan_bridge *b=&s->bridge;
            if(b->length) {
                size_t generated=0;
                for(;generated<frames && b->age<b->limit;generated++,b->age++)
                    for(unsigned c=0;c<2;c++)
                        out[2*generated+c]+=lan_predict(b,b->age,c)*volume;
                s->concealed+=generated;
                /* Bound accounting after a long break. */
                if(generated<frames && b->age<OUTPUT_RATE/4) {
                    b->age+=(unsigned)(frames-generated);
                    s->exhausted+=frames-generated;
                }
            }
            return;
        }
#endif
        if(!s->remaining)prepare_block(s,fast);
        size_t n=frames<s->remaining ? frames : s->remaining;
        const double *src=&s->block[2*(s->block_size-s->remaining)];
        for(size_t i=0;i<2*n;i++)out[i]+=src[i]*volume;
        s->remaining-=(unsigned)n;
        out+=2*n;
        frames-=n;
    }
    if(fast && s->primed)observe(s,depth,step);
}
void mixer_render(int16_t *output,size_t frames) {
    atomic_store(&rendering,1);
    mixer_source *active[SLOTS];
    unsigned n=0;
    for(unsigned i=0;i<SLOTS;i++) {
        mixer_source *s=atomic_load(&live[i]);
        if(s)active[n++]=s;
    }
    double gain=master/10000.0;
    uint64_t limited=0;
    while(frames) {
        double mix[2*MIX_FRAMES]={0};
        size_t size=frames>MIX_FRAMES?MIX_FRAMES:frames;
        for(unsigned j=0;j<n;j++)mix_block(active[j],mix,size);
        for(size_t k=0;k<size*2;k++) {
            double sample=mix[k]*gain;
            if(sample>32767){sample=32767;limited++;}
            if(sample< -32768){sample=-32768;limited++;}
            *output++=(int16_t)lrint(sample);
        }
        frames-=size;
    }
    atomic_store(&rendering,0);
    atomic_fetch_add_explicit(&clipped,limited,memory_order_relaxed);
}
uint64_t mixer_clipped_samples(void) { return atomic_load_explicit(&clipped, memory_order_relaxed); }
double mixer_audio_latency_ms(void) { return atomic_load_explicit(&output_latency_us, memory_order_relaxed) / 1000.0; }
uint64_t mixer_audio_underruns(void) { return atomic_load_explicit(&output_underruns, memory_order_relaxed); }
uint64_t mixer_audio_contentions(void) { return atomic_load_explicit(&output_contentions, memory_order_relaxed); }

#ifndef MIXER_NO_AUDIO
static PaStream *stream;
static int pa_initialized;
static int output_callback(const void *input, void *output, unsigned long frames,
    const PaStreamCallbackTimeInfo *timing, PaStreamCallbackFlags flags, void *context) {
    (void)input; (void)context;
    double remaining = timing->outputBufferDacTime - timing->currentTime;
    if (remaining >= 0 && remaining < 2)
        atomic_store_explicit(&output_latency_us, (unsigned)llround(remaining * 1000000), memory_order_relaxed);
    if (flags & paOutputUnderflow)
        atomic_fetch_add_explicit(&output_underruns, 1, memory_order_relaxed);
    mixer_render(output, frames); return paContinue;
}

/* Run loop only. Never reopen the stream in the middle of playback. */
static int conservative;
static PaError start_output(const PaStreamParameters *params,unsigned long frames) {
    PaStream *candidate=NULL;
    PaError error=Pa_OpenStream(&candidate,NULL,params,OUTPUT_RATE,frames,
                                paClipOff,output_callback,NULL);
    if(error!=paNoError)return error;
    const PaStreamInfo *info=Pa_GetStreamInfo(candidate);
    if(info)atomic_store(&output_latency_us,(unsigned)llround(info->outputLatency*1000000));
    atomic_store(&output_underruns,0);
    error=Pa_StartStream(candidate);
    if(error!=paNoError){Pa_CloseStream(candidate);return error;}
    stream=candidate;
    return paNoError;
}

int mixer_audio_open(const char *speaker_name) {
    PaError error = Pa_Initialize();
    if (error != paNoError) return error;
    pa_initialized = 1;
    PaDeviceIndex device = paNoDevice;
    for (PaDeviceIndex i = 0; i < Pa_GetDeviceCount(); i++) {
        const PaDeviceInfo *info = Pa_GetDeviceInfo(i);
        if (info && info->maxOutputChannels >= 2 && strcmp(info->name, speaker_name) == 0) { device = i; break; }
    }
    if (device == paNoDevice) { mixer_audio_close(); return paInvalidDevice; }
    const PaDeviceInfo *info = Pa_GetDeviceInfo(device);
    PaStreamParameters params = {.device=device, .channelCount=2, .sampleFormat=paInt16,
        .suggestedLatency=info->defaultLowOutputLatency};
    if(!conservative) {
        error=start_output(&params,FAST_FRAMES);
        if(error==paNoError)return error;
        conservative=1;
    }
    error=start_output(&params,MIX_FRAMES);
    if (error != paNoError) mixer_audio_close();
    return error;
}

void mixer_audio_close(void) {
    if (stream) {
        Pa_StopStream(stream); Pa_CloseStream(stream); stream = NULL;
        /* Repeated output starvation: prefer the old size on the next
         * open in this receiver process. No change to saved preferences. */
        if(mixer_audio_underruns()>=2)conservative=1;
    }
    if (pa_initialized) { Pa_Terminate(); pa_initialized = 0; }
    atomic_store(&output_latency_us, 0);
}
#else
int mixer_audio_open(const char *speaker_name) { (void)speaker_name; return 0; }
void mixer_audio_close(void) {}
#endif
