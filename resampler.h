#ifndef SHENGQIAO_RESAMPLER_H
#define SHENGQIAO_RESAMPLER_H
#include <math.h>
#include <stdint.h>

/* 32-tap Blackman-windowed sinc. The producer builds this shared table
 * before publishing the first source. No initialization on the audio thread. */
enum { HALF_TAPS=16, TAPS=2*HALF_TAPS, PHASES=256 };
static double kernel[PHASES+1][TAPS];
static void init_resampler(void) {
    static int ready;
    if(ready)return;
    const double pi=3.14159265358979323846;
    for(unsigned p=0;p<=PHASES;p++) {
        double sum=0;
        for(int j=0;j<TAPS;j++) {
            double x=pi*(j-(HALF_TAPS-1)-(double)p/PHASES);
            double window=0.42+0.5*cos(x/HALF_TAPS)+0.08*cos(2*x/HALF_TAPS);
            kernel[p][j]=(x==0 ? 1 : sin(x)/x)*window;
            sum+=kernel[p][j];
        }
        for(int j=0;j<TAPS;j++)kernel[p][j]/=sum;
    }
    ready=1;
}

/* Interpolate adjacent phases to avoid quantizing the playback clock.
 * Input points to a contiguous stereo window, center at HALF_TAPS-1. */
static inline void resample_stereo(const int16_t (*input)[2],double phase,double *out) {
    double position=phase*PHASES;
    unsigned p=(unsigned)position;
    double frac=position-p;
    double l=0,r=0;
    /* SIMD on Apple silicon. Permit reassociation only for the two
     * independent dot products, leaving clock arithmetic unchanged. */
#if defined(__clang__) && defined(__aarch64__)
#pragma clang loop vectorize(enable)
#endif
    for(int j=0;j<TAPS;j++) {
        double weight=kernel[p][j]+frac*(kernel[p+1][j]-kernel[p][j]);
        l+=weight*input[j][0];
        r+=weight*input[j][1];
    }
    out[0]=l;out[1]=r;
}
#endif
