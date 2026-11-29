#include "recomp.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do {if(!(x)){fprintf(stderr,"MPEG audio failed line %d: %s\n",__LINE__,#x);return 1;}}while(0)
extern uint32_t mpeg_ringbuffer_construct(uint32_t,uint32_t,uint32_t,uint32_t,uint32_t,uint32_t);
extern uint32_t mpeg_create(uint32_t,uint32_t,uint32_t,uint32_t,uint32_t,uint32_t,uint32_t);
extern uint32_t mpeg_query_stream_offset(uint32_t,uint32_t,uint32_t);
extern uint32_t mpeg_ringbuffer_put(CpuState *,uint32_t,uint32_t,uint32_t);
extern uint32_t mpeg_regist_stream(uint32_t,uint32_t,uint32_t);
extern uint32_t mpeg_get_atrac_au(uint32_t,uint32_t,uint32_t,uint32_t);
extern uint32_t mpeg_get_avc_au(uint32_t,uint32_t,uint32_t,uint32_t);
extern uint32_t mpeg_atrac_decode(uint32_t,uint32_t,uint32_t,uint32_t);
extern uint32_t mpeg_avc_decode(uint32_t,uint32_t,uint32_t,uint32_t,uint32_t);
extern uint32_t mpeg_delete(uint32_t);
extern uint32_t mpeg_ringbuffer_available_size(uint32_t);
int main(int argc,char **argv) {
    CHECK(argc==3);sr_mem_init();CpuState s={0};
    uint32_t file=0x09000000,ring=0x08800000,handle=ring+0x100,info=ring+0x200;
    uint32_t au=ring+0x300,out=ring+0x10000;
    FILE *f=fopen(argv[1],"rb");CHECK(f);fseek(f,0,SEEK_END);int size=ftell(f);rewind(f);
    CHECK(fread(SR_HOST(file),1,size,f)==size);fclose(f);
    unsigned packets=(size-2048)/2048;
    CHECK(!mpeg_ringbuffer_construct(ring,packets,file+2048,packets*2152,0,0));
    CHECK(!mpeg_create(handle,ring+0x20000,0x10000,ring,512,0,0));
    CHECK(!mpeg_query_stream_offset(handle,file,info));CHECK(MEM_R32(info)==2048);
    unsigned audio=mpeg_regist_stream(handle,1,0),video=mpeg_regist_stream(handle,0,0);
    CHECK(mpeg_ringbuffer_put(&s,ring,packets,packets)==packets);
    CHECK(!mpeg_get_avc_au(handle,video,au,0));
    f=fopen(argv[2],"wb");CHECK(f);int frames=0;uint64_t prev=0;
    while(!mpeg_get_atrac_au(handle,audio,au,0)) {
        uint64_t pts=((uint64_t)MEM_R32(au)<<32)|MEM_R32(au+4);
        CHECK(frames || pts==90000);
        CHECK(!frames || pts>prev);prev=pts;
        CHECK(!mpeg_atrac_decode(handle,au,out,0));
        CHECK(fwrite(SR_HOST(out),1,8192,f)==8192);CHECK(++frames<2000);
    }
    fclose(f);CHECK(frames==158);
    int video_frames=0;MEM_W32(info+4,0x08a00000);
    while(!mpeg_get_avc_au(handle,video,au,0)) {
        CHECK(!mpeg_avc_decode(handle,au,512,info+4,info+8));
        CHECK(MEM_R32(info+8)==1);
        CHECK(++video_frames<1000);
    }
    CHECK(video_frames==216);
    CHECK(!mpeg_delete(handle));
    printf("MPEG video: %d decoded images, EOF based on images rather than PS packets OK\n",video_frames);
    /* A small real ring must release consumed PS packets even when one image spans
       several PES packets, and must not produce held duplicates at movie EOF. */
    const uint32_t ring_data=0x09800000,capacity=32;
    CHECK(!mpeg_ringbuffer_construct(ring,capacity,ring_data,capacity*2152,0,0));
    CHECK(!mpeg_create(handle,ring+0x20000,0x10000,ring,512,0,0));
    CHECK(!mpeg_query_stream_offset(handle,file,info));
    audio=mpeg_regist_stream(handle,1,0);video=mpeg_regist_stream(handle,0,0);
    unsigned fed=0,decoded=0,audio_frames=0,guard=0;
    for(;;) {
        CHECK(++guard<5000);
        unsigned available=mpeg_ringbuffer_available_size(ring);
        unsigned put=packets-fed;if(put>available)put=available;
        unsigned write=MEM_R32(ring+8)%capacity;
        for(unsigned i=0;i<put;i++)memcpy(SR_HOST(ring_data+((write+i)%capacity)*2048),SR_HOST(file+2048+(fed+i)*2048),2048);
        if(put) {CHECK(mpeg_ringbuffer_put(&s,ring,put,available)==put);fed+=put;}
        while(!mpeg_get_atrac_au(handle,audio,au,0)) {
            CHECK(!mpeg_atrac_decode(handle,au,out,0));CHECK(++audio_frames<1000);
        }
        if(!mpeg_get_avc_au(handle,video,au,0)) {
            CHECK(!mpeg_avc_decode(handle,au,512,info+4,info+8));
            CHECK(MEM_R32(info+8)==1);decoded++;
        } else if(fed==packets)break;
        else CHECK(put || mpeg_ringbuffer_available_size(ring));
    }
    CHECK(decoded==216 && audio_frames==158);CHECK(!mpeg_delete(handle));
    puts("MPEG streaming: 32-packet ring wraps, releases buffers and reaches video/audio EOF correctly");
    printf("MPEG HLE: ring buffer -> %d real audio frames, increasing timestamps, EOF OK\n",frames);return 0;
}
