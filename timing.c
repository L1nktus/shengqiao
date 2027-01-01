#include "timing.h"
#include <time.h>
#include <stdio.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <stdlib.h>
#include <limits.h>
/* BTstack run loop only. No access to samples or addresses. */
static Arrival ring[CAPACITY];
static unsigned cursor,used,segment;
static uint64_t origin,last;
void timing_break(void){origin=0;}
void timing_note(unsigned rate,unsigned frames){
    if(!frames||frames>4096||rate<8000||rate>96000)return;
    uint64_t now=clock_gettime_nsec_np(CLOCK_UPTIME_RAW)/1000;
    if(!origin||now-last>1000000||now-origin>600000000||
       ring[(cursor+CAPACITY-1)%CAPACITY].rate!=rate){
        origin=now;segment++;
    }
    last=now;
    ring[cursor]=(Arrival){(uint32_t)(now-origin),rate,segment,frames};
    cursor=(cursor+1)%CAPACITY;
    if(used<CAPACITY)used++;
}
int timing_save(const char *dir){
    if(!used)return 0;
    char tmp[PATH_MAX],path[PATH_MAX];
    if(snprintf(tmp,sizeof(tmp),"%s/.arrival.XXXXXX",dir)>=(int)sizeof(tmp)||
       snprintf(path,sizeof(path),"%s/arrival-v1.bin",dir)>=(int)sizeof(path))return 0;
    int fd=mkstemp(tmp);if(fd<0)return 0;
    unsigned tail=used-cursor;
    int ok=(!tail||write(fd,ring+cursor,tail*sizeof(Arrival))==(ssize_t)(tail*sizeof(Arrival)))&&
        write(fd,ring,cursor*sizeof(Arrival))==(ssize_t)(cursor*sizeof(Arrival));
    if(close(fd)||!ok||rename(tmp,path)){unlink(tmp);return 0;}
    return 1;
}
