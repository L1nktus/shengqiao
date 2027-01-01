/* Standalone offline comparison. No Bluetooth or PortAudio linkage. */
#include "timing.h"
#include "mixer.h"
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/resource.h>
#include <limits.h>
#include <math.h>
#include <string.h>
unsigned replay_target=MIXER_DEFAULT_TARGET_MS;
static Arrival data[CAPACITY];
static int16_t tone[4096];
typedef struct {unsigned start,gaps,maxgap,underruns,dropped;double queue;} Stats;
static Stats trial(unsigned first,unsigned end,unsigned phase,unsigned target){
    replay_target=target;
    mixer_source *s=mixer_source_create(1,data[first].rate);
    if(!s)exit(2);
    mixer_source_playing(s,1);
    unsigned j=first,base=data[first].us,gap=0,n=0;
    Stats a={0};int started=0;
    int16_t out[240];mixer_source_statistics st;
    for(unsigned t=phase;t<=data[end-1].us-base;t+=2500){
        while(j<end&&data[j].us-base<=t){
            mixer_source_push(s,tone,data[j].frames,1);j++;
        }
        mixer_render(out,120);
        for(unsigned k=0;k<120;k++){
            if(out[k*2]){
                if(!started){started=1;a.start=t;}
                gap=0;
            }else if(started){
                a.gaps++;gap++;if(gap>a.maxgap)a.maxgap=gap;
            }
        }
        /* Keep the historical 10 ms queue sampling points. */
        if(started && (t-phase)%10000==0) {
            mixer_source_get_statistics(s,&st);
            a.queue+=st.queued_ms;n++;
        }
    }
    if(!n)exit(3);
    mixer_source_get_statistics(s,&st);
    a.queue/=n;a.underruns=st.underruns;a.dropped=st.dropped_frames;
    mixer_source_destroy(s);return a;
}
int main(int argc,char **argv){
    if(argc!=2)return 1;
    setpriority(PRIO_PROCESS,0,15);
    char input[PATH_MAX],output[PATH_MAX],tmp[PATH_MAX];
    if(strlen(argv[1])>PATH_MAX-40)return 1;
    snprintf(input,sizeof(input),"%s/arrival-v1.bin",argv[1]);
    snprintf(output,sizeof(output),"%s/comparison-v1.csv",argv[1]);
    snprintf(tmp,sizeof(tmp),"%s/.compare.XXXXXX",argv[1]);
    int fd=open(input,O_RDONLY|O_NOFOLLOW|O_NONBLOCK);
    struct stat st;
    if(fd<0||fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_uid!=getuid()||
       st.st_size<=0||st.st_size>(off_t)sizeof(data)||st.st_size%sizeof(Arrival)||
       read(fd,data,st.st_size)!=st.st_size)return 1;
    close(fd);
    unsigned count=st.st_size/sizeof(Arrival);
    for(unsigned i=0;i<count;i++){
        Arrival a=data[i];
        if(a.rate<8000||a.rate>96000||!a.frames||a.frames>4096||a.us>600000000)return 1;
        if(i&&a.segment==data[i-1].segment&&(a.rate!=data[i-1].rate||
           a.us-data[i-1].us>1000000))return 1;
    }
    for(unsigned i=0;i<4096;i++)tone[i]=1000;
    char *report=NULL;size_t size=0;
    FILE *f=open_memstream(&report,&size);if(!f)return 1;
    fprintf(f,"segment,rate,duration_ms,phase_us,target_ms,start_us,queue_ms,underruns,silent_frames,longest_gap_frames,drops,eligible\n");
    unsigned budget=180000000;
    for(unsigned end=count;end&&budget>5000000;){
        unsigned i=end-1;
        while(i&&data[i-1].segment==data[end-1].segment&&
              data[end-1].us-data[i-1].us<=budget)i--;
        unsigned dur=data[end-1].us-data[i].us;
        if(dur>=5000000){
            budget-=dur;
            unsigned targets[]={MIXER_DEFAULT_TARGET_MS,30,35};
            for(unsigned p=0;p<10000;p+=4000){
                Stats b={0};
                for(unsigned k=0;k<3;k++){
                    Stats a=trial(i,end,p,targets[k]);if(!k)b=a;
                    int good=k&&a.start<=b.start&&a.gaps<=b.gaps&&a.maxgap<=b.maxgap&&
                        a.underruns<=b.underruns&&a.dropped<=b.dropped&&a.queue+0.5<b.queue;
                    fprintf(f,"%u,%u,%u,%u,%u,%u,%.3f,%u,%u,%u,%u,%d\n",data[i].segment,
                        data[i].rate,dur/1000,p,targets[k],a.start,a.queue,a.underruns,a.gaps,a.maxgap,a.dropped,good);
                }
            }
        }
        end=i;
    }
    int bad=ferror(f);if(fclose(f)||bad)return 1;
    fd=mkstemp(tmp);if(fd<0)return 1;
    bad=write(fd,report,size)!=(ssize_t)size;
    free(report);
    if(close(fd)||bad||rename(tmp,output)){unlink(tmp);return 1;}
    return 0;
}
