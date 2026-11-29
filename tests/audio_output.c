#include "recomp.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"Audio output test failed line %d: %s\n",__LINE__,#x);return 1;}}while(0)
static int16_t captured[128];static int frames,channel,left,right;
void __wrap_sr_audio_push(int ch,const int16_t *pcm,int n,int l,int r) {
    channel=ch;frames=n;left=l;right=r;if(n==64)memcpy(captured,pcm,256);
}
int __wrap_sr_audio_queued(int ch) {(void)ch;return -1;}
static uint32_t call(CpuState *s,uint32_t nid,uint32_t a,uint32_t b,uint32_t c,uint32_t d) {
    s->r[4]=a;s->r[5]=b;s->r[6]=c;s->r[7]=d;sr_syscall(s,nid);return s->r[2];
}
int main(void) {
    sr_mem_init();CpuState s={0};uint32_t buf=0x08800000;
    for(int i=0;i<128;i++)MEM_W16(buf+2*i,(uint16_t)(i*173-10000));
    uint32_t ch=call(&s,0x5ec81c55,0xffffffff,64,0x10,0);CHECK(ch<8);
    CHECK(call(&s,0x13f592bc,ch,0x8000,0x4000,buf)==64);
    CHECK(channel==ch && frames==64 && left==0x8000 && right==0x4000);
    for(int i=0;i<64;i++)CHECK(captured[2*i]==(int16_t)MEM_R16(buf+2*i) && captured[2*i+1]==captured[2*i]);
    CHECK(!call(&s,0x95fd0c2d,ch,0,0,0));
    CHECK(call(&s,0x136caf51,ch,0x8000,buf,0)==64);
    for(int i=0;i<128;i++)CHECK(captured[i]==(int16_t)MEM_R16(buf+2*i));
    CHECK(call(&s,0x95fd0c2d,ch,1,0,0)==0x80260007u);
    CHECK(!call(&s,0x6fc46853,ch,0,0,0));
    CHECK(call(&s,0xb011922f,ch,0,0,0)==0x80260008u);
    puts("Audio output: PSP mono 0x10, stereo, panning, format change and release: OK");return 0;
}
