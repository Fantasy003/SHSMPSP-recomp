#include "recomp.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do {if(!(x)){fprintf(stderr,"ATRAC test failed line %d: %s\n",__LINE__,#x);return 1;}}while(0)
static uint32_t call(CpuState *s,uint32_t nid,uint32_t a,uint32_t b,uint32_t c,uint32_t d) {
    s->r[4]=a;s->r[5]=b;s->r[6]=c;s->r[7]=d;sr_syscall(s,nid);return s->r[2];
}
int main(int argc,char **argv) {
    CHECK(argc==4);sr_mem_init();CpuState s={0};s.r[29]=0x09ff0000;
    uint32_t buf=0x08800000,out=0x08e00000,info=out+0x4000;
    FILE *f=fopen(argv[1],"rb");CHECK(f);fseek(f,0,SEEK_END);int size=ftell(f);rewind(f);
    CHECK(fread(SR_HOST(buf),1,size,f)==size);fclose(f);
    int mode=atoi(argv[3]),streaming=mode==1 || mode==3;
    uint32_t id=call(&s,0x7a20e7af,buf,mode==3?4096:size,0,0);CHECK(id<8);
    CHECK(!call(&s,0x31668baa,id,info,0,0));CHECK(MEM_R32(info)==2);
    CHECK(!call(&s,0xa554a158,id,info,0,0));CHECK(MEM_R32(info)==128);
    CHECK(!call(&s,0xd6a5f2f7,id,info,0,0));CHECK(MEM_R32(info)==2048);
    MEM_W32(s.r[29]+16,info+12);
    CHECK(!call(&s,0x6a8c3cd5,id,0,info,info+4));CHECK(MEM_R32(info)==1680);
    CHECK(!call(&s,0xe23e3a35,id,info+8,0,0));CHECK(MEM_R32(info+8)==1680);
    CHECK(!call(&s,0x644e5607,id,0,0,0));
    if(mode==1) {
        /* Force mono half-way streaming through a buffer smaller than the file. */
        CHECK(!call(&s,0x5cf9d852,id,buf,4096,4096));
        CHECK(!call(&s,0x31668baa,id,info,0,0));CHECK(MEM_R32(info)==2);
    }
    if(mode==3) {
        /* Reproduce streamed dialogue initialized with only 4KB in memory.
         * Running out of input is recoverable and must not finish/skip the line. */
        MEM_W32(s.r[29]+16,info+12);
        for(int i=0;i<4;i++)CHECK(!call(&s,0x6a8c3cd5,id,out,info,info+4));
        CHECK(!call(&s,0xe23e3a35,id,info+8,0,0));unsigned position=MEM_R32(info+8);
        MEM_W32(info+12,0x0badf00d);
        CHECK(call(&s,0x6a8c3cd5,id,out,info,info+4)==0x80630023u);
        CHECK(MEM_R32(info)==0 && MEM_R32(info+4)==0);
        CHECK(MEM_R32(info+12)==0x0badf00d);
        CHECK(!call(&s,0xe23e3a35,id,info+8,0,0));CHECK(MEM_R32(info+8)==position);
        CHECK(!call(&s,0x644e5607,id,0,0,0));
    }
    CHECK(!call(&s,0xa2bba8be,id,info,info+4,info+8));int expected=MEM_R32(info)+1;
    if(mode==2) {
        CHECK(MEM_R32(info+4)==44100 && MEM_R32(info+8)==88200);
        expected+=44101;
        CHECK(!call(&s,0x868120b5,id,1,0,0));
        CHECK(!call(&s,0xfaa4f89b,id,info+16,info+20,0));
        CHECK(MEM_R32(info+16)==1 && MEM_R32(info+20)==1);
    }
    CHECK(!call(&s,0x2dd3e298,id,0,info+32,0));
    if(!streaming)CHECK(MEM_R32(info+36)==0 && MEM_R32(info+40)==0);
    f=fopen(argv[2],"wb");CHECK(f);FILE *source=fopen(argv[1],"rb");CHECK(source);
    int count=0,calls=0,channels=mode==1?1:2;
    for(;;) {
        if(streaming) {
            CHECK(!call(&s,0x5d268707,id,info+16,info+20,info+24));
            unsigned ptr=MEM_R32(info+16),n=MEM_R32(info+20),off=MEM_R32(info+24);
            CHECK(off<=size && n<=4096 && off+n<=size);
            if(n) { fseek(source,off,SEEK_SET);CHECK(fread(SR_HOST(ptr),1,n,source)==n);
                CHECK(!call(&s,0x7db31251,id,n,0,0)); }
        }
        MEM_W32(s.r[29]+16,info+12);
        CHECK(!call(&s,0x6a8c3cd5,id,out,info,info+4));
        unsigned n=MEM_R32(info);CHECK(n>0 && n<=2048);count+=n;
        CHECK(fwrite(SR_HOST(out),channels*2,n,f)==n);
        CHECK(++calls<10000);
        if(MEM_R32(info+4))break;
    }
    fclose(source);fclose(f);CHECK(count==expected);
    CHECK(call(&s,0xe23e3a35,id,info,0,0)==0x80630024u);
    /* A seek must restore decoder history and return actual samples. */
    CHECK(!call(&s,0x644e5607,id,44100,0,0));
    CHECK(!call(&s,0xe23e3a35,id,info,0,0));CHECK(MEM_R32(info)==44100);
    CHECK(!call(&s,0x6a8c3cd5,id,out,info,info+4));
    char path[1024];snprintf(path,sizeof(path),"%s.seek",argv[2]);f=fopen(path,"wb");CHECK(f);
    fwrite(SR_HOST(out),channels*2,MEM_R32(info),f);fclose(f);
    CHECK(!call(&s,0x61eb33f5,id,0,0,0));
    CHECK(call(&s,0x31668baa,id,info,0,0)==0x80630005u);
    printf("ATRAC metadata, %s decode, discard, EOF, reset and release: %d real PCM samples OK\n",mode==1?"mono stream":streaming?"stereo stream":"stereo memory",count);return 0;
}
