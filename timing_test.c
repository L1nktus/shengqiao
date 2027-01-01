#include "timing.h"
#include <time.h>
#include <stdio.h>
#include <assert.h>
#include <unistd.h>
int main(int argc,char **argv){
    assert(argc==2);
    assert(!timing_save(argv[1]));
    uint64_t start=clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
    for(unsigned i=0;i<3000000;i++)timing_note(48000,128);
    printf("ns per note %.2f\n",(clock_gettime_nsec_np(CLOCK_UPTIME_RAW)-start)/3000000.);
    timing_break();timing_note(44100,128);timing_note(48000,128);
    start=clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
    assert(timing_save(argv[1]));
    printf("full ring save %.3f ms\n",(clock_gettime_nsec_np(CLOCK_UPTIME_RAW)-start)/1e6);
}
