/* Mock 48 kHz output, no device. Model the packet backlog while opening
 * the output. A 2 ms marker over a lower nonzero signal ensures that
 * packet emission continues beyond the sender's trailing-silence gate. */
#include "lan/audio_darwin.c"
#include <assert.h>
#include <stdio.h>

static int16_t pcm[480],dst[2048];

static void batch(unsigned n,int signal) {
    for(unsigned j=0;j<n;j++){
        for(unsigned i=0;i<240;i++){
            int frame=240*j+i;
            pcm[2*i]=signal==0 ? (frame<96?15000:1000) : frame<600?12000:-12000;
            pcm[2*i+1]=-pcm[2*i]/2;
        }
        lan_push(pcm);
    }
}

static void cold(unsigned packets,int signal) {
    assert(lan_begin(0,100,1,""));
    batch(packets,signal);
    unsigned trims=(packets-4)/29;
    unsigned depth=packets*240-trims*145*48;
    assert(lan_trimmed()==trims*145*48);
    assert(pc->written-pc->read==depth);
    assert(!lan_test_render(dst,512));
    assert(!lan_test_render(dst+1024,512));
    unsigned count=0,step=0;
    for(int i=0;i<1024;i++) {
        if(dst[2*i]>9000)count++;
        if(i && abs(dst[2*i]-dst[2*i-2])>(int)step)step=abs(dst[2*i]-dst[2*i-2]);
        assert(abs(dst[2*i]+2*dst[2*i+1])<=2);
    }
    printf("Queued %u ms: %s, recognized %u frames, max step %u, trim %llu, depth %.2f ms\n",
        packets*5,signal?"transition":"onset",count,step,lan_trimmed()/48,depth/48.);
#ifndef COMPARE_ONLY
    if(signal){
        assert(count>=470 && count<540 && step<450);
        assert(dst[2*720]==-12000);
    }else {
        assert(count>=93 && count<=97);
        assert(dst[2*720]==1000);
    }
#endif
    lan_end();
}

int main(void){
    const unsigned packets[]={41,65,104,112,130};
    for(unsigned i=0;i<sizeof(packets)/sizeof(*packets);i++) {
        cold(packets[i],0);
        cold(packets[i],1);
    }
#ifndef COMPARE_ONLY
    /* Extra digital padding must not erase a notification. Reproduce
     * the old 20/25 ms remainder below the 512-frame callback floor. */
    for(unsigned n=33;n<=40;n++){
        assert(lan_begin(0,100,1,""));
        batch(n-10,0);
        memset(pcm,0,sizeof(pcm));
        for(unsigned j=0;j<10;j++)lan_push(pcm);
        assert(lan_trimmed()==(n-32)*240);
        assert(pc->written-pc->read==160*48);
        unsigned heard=0;
        for(unsigned j=0;j<16;j++){
            assert(!lan_test_render(dst,512));
            if(!j)assert(dst[0]>9000);
            for(unsigned i=0;i<512;i++)heard+=dst[2*i]>500;
        }
        assert(abs((int)heard-((int)n-10)*240)<35);
        lan_end();
    }
#endif
    for(unsigned mode=0;mode<3;mode++){
        assert(lan_begin(0,100,1,""));
        if(mode==0){
            batch(8,1);
            assert(!lan_test_render(dst,120));
        }
        if(mode==1){
            batch(8,1);
            lan_clear();
        }
        batch(mode==2?155:38,1);
        assert(!lan_test_render(dst,120));
        for(unsigned i=0;i<120;i++)assert(dst[2*i]==-12000);
        lan_end();
    }
}
