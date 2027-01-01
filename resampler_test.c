/* Compare all output samples against the original serial dot product.
 * The input and fractional clock are deterministic. No audio device. */
#include "resampler.h"
#include <stdio.h>
#include <assert.h>
#include <stdlib.h>

/* Keep this independent of the optimized reduction order. */
static void reference(const int16_t (*input)[2], double phase, double *out) {
    double position=phase*PHASES;
    unsigned p=(unsigned)position;
    double frac=position-p;
    double l=0,r=0;
#if defined(__clang__)
#pragma clang loop vectorize(disable) interleave(disable)
#endif
    for(int j=0;j<TAPS;j++) {
        double weight=kernel[p][j]+frac*(kernel[p+1][j]-kernel[p][j]);
        l+=weight*input[j][0];
        r+=weight*input[j][1];
    }
    out[0]=l;out[1]=r;
}
int main(void) {
    static int16_t input[16384+TAPS][2];
    uint32_t seed=0x2dd087;
    init_resampler();
    for(unsigned i=0;i<16384+TAPS;i++)
        for(unsigned c=0;c<2;c++){
            seed=1664525u*seed+1013904223u;
            input[i][c]=(int16_t)(seed>>16);
        }
    unsigned different=0;
    double peak=0;
    for(unsigned i=0;i<1000000;i++){
        double a[2],b[2];
        seed=1664525u*seed+1013904223u;
        double phase=i<PHASES ? (double)i/PHASES : seed*0x1p-32;
        const int16_t (*samples)[2]=&input[i%16384];
        reference(samples,phase,a);
        resample_stereo(samples,phase,b);
        for(unsigned c=0;c<2;c++){
            double error=fabs(a[c]-b[c]);
            assert(error<1e-8);
            peak=fmax(peak,error);
            long delta=labs(lrint(a[c])-lrint(b[c]));
            assert(delta<=1);
            if(delta)different++;
        }
    }
    printf("2,000,000 sinc samples: max error %.3g PCM, differing rounded samples %u\n",
           peak,different);
}
