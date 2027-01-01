/* Shared 48 kHz callback-owned packet-loss concealment. No heap, locks, timers
 * or work on the normal path beyond checking the length. All durations
 * are in 48 kHz frames. Never search across a flush or a route change. */
#define LAN_MAX_LAG 864u
#define LAN_TEXTURE 1536u
#define LAN_EXTENDED_TEXTURE (48u*48u)
#define LAN_OVERLAP 96u

typedef struct {
    int16_t cycle[LAN_EXTENDED_TEXTURE][2];
    int16_t last[2];
    unsigned length, age, sustain, limit, period_q4; /* period in quarter samples */
} lan_bridge;

static double lan_similarity(const int16_t (*q)[2], uint64_t end,
                             unsigned lag, unsigned window, unsigned stride) {
    double power=1.0, diff=0;
    for(unsigned i=1;i<=window;i+=stride) {
        const int16_t *a=q[(end-i)%QUEUE_FRAMES];
        const int16_t *b=q[(end-i-lag)%QUEUE_FRAMES];
        for(unsigned c=0;c<2;c++) {
            double x=a[c], y=b[c];
            power+=x*x+y*y;
            diff+=(x-y)*(x-y);
        }
    }
    return 1.0-diff/power;
}

/* A short loop makes a rough buzz on mixed or changing tones. For a
 * sustained, correlated texture, borrow one longer segment with a similar
 * onset instead. Reject impulse tails, low energy and uncorrelated noise.
 * The segment is never looped, even through a long outage. */
static int lan_try_texture(lan_bridge *b,const int16_t (*q)[2],uint64_t end,
                       uint64_t start,const unsigned peak[2],unsigned length) {
    double recent=0,low=1e30,high=0;
    /* Borrow a longer segment only after checking the entire 56 ms
     * search range for large level changes. Keep the short fallback. */
    unsigned blocks=length==LAN_EXTENDED_TEXTURE ? 14 :
        (end-start>=1920 ? 10 : (unsigned)((end-start)/192));
    for(unsigned block=0;block<blocks;block++) {
        double energy=0;
        for(unsigned i=1;i<=192;i+=2) {
            const int16_t *v=q[(end-192*block-i)%QUEUE_FRAMES];
            energy+=(double)v[0]*v[0]+(double)v[1]*v[1];
        }
        if(!block)recent=energy;
        low=fmin(low,energy);
        high=fmax(high,energy);
    }
    if(recent<96*32*32 || low<recent*0.12 || high>recent*3.0)return 0;
    unsigned maxLag=length+8*48;
    if(end-start<maxLag+192)maxLag=(unsigned)(end-start-192);
    unsigned lag=length;
    double best=-2;
    for(unsigned i=length;i<=maxLag;i+=4) {
        double score=lan_similarity(q,end,i,192,3);
        if(score>best){best=score;lag=i;}
    }
    unsigned center=lag;
    best=-2;
    for(unsigned i=center-3;i<=center+3 && i<=maxLag;i++) {
        if(i<length)continue;
        double score=lan_similarity(q,end,i,192,1);
        if(score>best){best=score;lag=i;}
    }
    if(best<0.22)return 0;
    for(unsigned i=0;i<length;i++)for(unsigned c=0;c<2;c++) {
        int v=q[(end-lag+i)%QUEUE_FRAMES][c];
        int limit=(int)peak[c];
        b->cycle[i][c]=(int16_t)(v>limit ? limit : v< -limit ? -limit : v);
    }
    b->length=b->limit=length;
    b->sustain=length==LAN_TEXTURE ? 6*48 : 12*48;
    return 1;
}

static int lan_texture(lan_bridge *b,const int16_t (*q)[2],uint64_t end,
                       uint64_t start,const unsigned peak[2]) {
    if(end-start<LAN_TEXTURE+192 || lan_similarity(q,end,1,192,1)<0.45)return 0;
    if(end-start>=60*48 && lan_try_texture(b,q,end,start,peak,LAN_EXTENDED_TEXTURE))return 1;
    return lan_try_texture(b,q,end,start,peak,LAN_TEXTURE);
}

/* A close match at one boundary isn't enough to extrapolate music.
 * Estimate the common stereo period over a longer baseline, then check
 * four consecutive repetitions independently. Only the phase-coherent
 * component should survive averaging. No lookahead or callback allocation. */
static int lan_harmonic(lan_bridge *b,const int16_t (*q)[2],uint64_t end,
                        uint64_t start,const unsigned peak[2]) {
    enum { minLag=720, maxLag=1440, window=768, margin=16 };
    _Static_assert(QUEUE_FRAMES > 5*(maxLag+margin/4) + 48000*MAX_BUFFER_MS/1000,
                   "LAN prediction history must be outside the producer window");
    if(end-start<5*(maxLag+margin/4) || lan_similarity(q,end,1,192,1)<0.50)return 0;
    double best=-2;
    unsigned lag=minLag;
    for(unsigned i=minLag;i<=maxLag;i+=4) {
        double score=0.5*(lan_similarity(q,end,i,window,8)+
                          lan_similarity(q,end,4*i,window,8));
        if(score>best){best=score;lag=i;}
    }
    if(best<0.55)return 0;
    /* Estimate quarter-sample periods by matching across four cycles.
     * Average four samples at a time to reduce noise in the estimate. */
    double match=-2;
    unsigned span=4*lag;
    for(unsigned i=4*lag-margin;i<=4*lag+margin;i++) {
        double power=1, diff=0;
        for(unsigned j=4;j<=window;j+=4)for(unsigned c=0;c<2;c++){
            double a=0,d=0;
            for(unsigned k=0;k<4;k++){
                a+=q[(end-j+k)%QUEUE_FRAMES][c];
                d+=q[(end-j+k-i)%QUEUE_FRAMES][c];
            }
            power+=a*a+d*d;
            diff+=(a-d)*(a-d);
        }
        double score=1-diff/power;
        if(score>match){match=score;span=i;}
    }
    if(match<0.8)return 0;
    unsigned length=(span+3)/4;

    /* Reject attacks, decays, DC and channel changes. A silent channel
     * remains silent even when the other channel has strong periodicity. */
    for(unsigned c=0;c<2;c++) {
        if(peak && !peak[c])continue;
        double recent=0;
        for(unsigned block=0;block<4;block++) {
            unsigned distance=(span*(block+1)+2)/4;
            double sum=0,power=0, delta=0, total=1;
            for(unsigned j=1;j<=length;j++) {
                double x=q[(end-block*length-j)%QUEUE_FRAMES][c];
                power+=x*x;sum+=x;
                double a=q[(end-j)%QUEUE_FRAMES][c],other=q[(end-j-distance)%QUEUE_FRAMES][c];
                delta+=(a-other)*(a-other);total+=a*a+other*other;
            }
            if(!block)recent=power;
            if(delta>0.44*total || power<length*32.0*32 || sum*sum>0.2*power*length ||
               power<recent*0.65 || power>recent*1.55)return 0;
        }
    }
    if(!b)return 1; /* The pacing estimator only asks for confidence. */
    for(unsigned i=0;i<length;i++)for(unsigned c=0;c<2;c++) {
        double sum=0;
        for(unsigned n=1;n<=4;n++) {
            unsigned d=(span*n+3)/4;
            unsigned fract=d*4-span*n;
            uint64_t at=end+i-d;
            double x=q[at%QUEUE_FRAMES][c];
            if(fract && at+1<end)x+=0.25*fract*(q[(at+1)%QUEUE_FRAMES][c]-x);
            sum+=x;
        }
        double bound=peak[c];
        b->cycle[i][c]=(int16_t)fmin(bound,fmax(-bound,0.25*sum));
    }
    b->length=length;
    /* Mild smoothing suppresses the residual hiss that would otherwise
     * repeat with the template. Only use it on smooth waveforms. */
    for(unsigned c=0;c<2;c++) {
        double energy=0,diff=0;
        for(unsigned i=1;i<length;i++){
            double x=b->cycle[i][c], delta=x-b->cycle[i-1][c];
            energy+=x*x;diff+=delta*delta;
        }
        if(diff>0.20*energy)continue;
        int prev=b->cycle[length-1][c],first=b->cycle[0][c];
        for(unsigned i=0;i<length;i++) {
            int x=b->cycle[i][c],next=i+1<length?b->cycle[i+1][c]:first;
            b->cycle[i][c]=(int16_t)((prev+2*x+next)/4);
            prev=x;
        }
    }
    b->period_q4=span;
    b->sustain=32*48;
    b->limit=100*48;
    return 1;
}

static void lan_bridge_begin(lan_bridge *b, const int16_t (*q)[2],
                             uint64_t end, uint64_t start) {
    b->length=b->period_q4=0;
    if(end<start+192)return;
    unsigned peak[2]={0};
    for(unsigned i=1;i<=96;i++)for(unsigned c=0;c<2;c++){
        unsigned v=(unsigned)abs(q[(end-i)%QUEUE_FRAMES][c]);
        if(v>peak[c])peak[c]=v;
    }
    /* The Windows sender deliberately sends a silent tail before idle. */
    if(peak[0]<8 && peak[1]<8)return;
    b->age=0;
    for(unsigned c=0;c<2;c++)b->last[c]=q[(end-1)%QUEUE_FRAMES][c];
    if(lan_harmonic(b,q,end,start,peak))return;
    unsigned window=end-start>=384 ? 192 : 96;
    unsigned maxLag=end-start-window<LAN_MAX_LAG ?
        (unsigned)(end-start-window) : LAN_MAX_LAG;
    double best=-2;
    unsigned lag=96;
    /* Shared stereo lag preserves the image. Refine at full resolution
     * around the best coarse match, rather than searching every sample. */
    for(unsigned i=96;i<=maxLag;i+=4) {
        double score=lan_similarity(q,end,i,window,3);
        if(score>best){best=score;lag=i;}
    }
    unsigned center=lag;
    best=-2;
    for(unsigned i=center-3;i<=center+3 && i<=maxLag;i++) {
        if(i<96)continue;
        double score=lan_similarity(q,end,i,window,1);
        if(score>best){best=score;lag=i;}
    }
    b->length=lag;
    /* Never sustain a transient like a pitched sound. For noisy input
     * use a very short taper, then silence. */
    b->sustain=best>0.92 ? 12*48 : best>0.70 ? 4*48 : 0;
    b->limit=best>0.92 ? 42*48 : best>0.70 ? 24*48 : 8*48;
    if(best<=0.92 && lan_texture(b,q,end,start,peak))return;
    for(unsigned i=0;i<lag;i++) {
        double blend=i+48>lag ? (i+48-lag)/48.0 : 0.0;
        for(unsigned c=0;c<2;c++) {
            double v=q[(end-lag+i)%QUEUE_FRAMES][c];
            if(blend>0)v+=blend*(q[(end-2*lag+i)%QUEUE_FRAMES][c]-v);
            /* Never reintroduce a louder transient from an older period,
             * or bring back a channel that has already gone silent. */
            double bound=(double)peak[c];
            b->cycle[i][c]=(int16_t)fmin(bound,fmax(-bound,v));
        }
    }
}

static double lan_predict(const lan_bridge *b,unsigned age,unsigned c) {
    if(age>=b->limit)return 0;
    double v;
    if(b->period_q4) {
        unsigned pos=(4*age)%b->period_q4;
        unsigned i=pos/4;
        v=b->cycle[i][c];
        unsigned next=i+1==b->length ? 0 : i+1;
        unsigned width=next ? 4 : b->period_q4-4*i;
        v+=(b->cycle[next][c]-v)*(double)(pos%4)/width;
    } else v=b->cycle[age%b->length][c];
    if(age<16)v=b->last[c]+(v-b->last[c])*(age+1)/16.0;
    if(age<=b->sustain)return v;
    double x=(double)(age-b->sustain)/(b->limit-b->sustain);
    return v*(1-x*x*(3-2*x));
}

static void lan_join(lan_bridge *b,double *out,unsigned frames) {
    if(!b->length)return;
    unsigned n=frames<LAN_OVERLAP?frames:LAN_OVERLAP;
    for(unsigned i=0;i<n;i++) {
        double x=(i+1)/(double)n;
        double mix=x*x*(3-2*x);
        for(unsigned c=0;c<2;c++){
            double pred=lan_predict(b,b->age+i,c);
            out[2*i+c]=pred+(out[2*i+c]-pred)*mix;
        }
    }
    b->length=0;
}
