/* sceAtrac managed playback with native ATRAC3/ATRAC3+ decoding.
 * RIFF delay, loop and reset semantics follow PPSSPP's AtracTrack/AtracCtx (GPL-2.0+).
 * Streamed compressed bytes are retained on the host so a loop can reuse earlier data.
 */
#include "recomp.h"
#include "atrac_codec.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>

#define BAD_ID 0x80630005u
#define BAD_FORMAT 0x80630006u
#define NO_DATA 0x80630010u
#define ALL_DECODED 0x80630024u
#define API_FAIL 0x80630002u
#define BAD_SAMPLE 0x80630015u
#define BAD_ADDR 0x800200d3u
#define ARG(n) (s->r[4+(n)])
typedef struct {
    int used, plus, channels, output, rate, block, samples;
    int total, delay, loop_start, loop_end, loop_num, pos;
    uint32_t guest, capacity, size, loaded, data, data_size, packet;
    uint8_t *bytes;
    ShAtracCodec *codec;
    int16_t pcm[2048*2];
    int pcm_at, pcm_count, skip;
    unsigned empty_events;
} Atrac;
static Atrac tracks[8];
static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24; }
static unsigned rd16(const uint8_t *p) { return p[0]|(unsigned)p[1]<<8; }
static int range(uint32_t a, uint32_t n) {
    return n && a+n>=a && sr_inrange(a) && sr_inrange(a+n-1) &&
           (uint8_t *)SR_HOST(a+n-1)==(uint8_t *)SR_HOST(a)+n-1;
}
static void put(uint32_t a, uint32_t v) { if (range(a,4)) MEM_W32(a,v); }
static Atrac *get(uint32_t id) { return id<8 && tracks[id].used ? &tracks[id] : NULL; }
static void release(Atrac *a) {
    if (!a) return;
    sh_atrac_codec_destroy(a->codec); free(a->bytes); memset(a,0,sizeof(*a));
}
static int remain(Atrac *a) {
    if (a->loaded>=a->size) return a->capacity>=a->size ? -1 : -2;
    return a->loaded>a->packet ? (int)((a->loaded-a->packet)/a->block) : 0;
}
static uint32_t setup(Atrac *a, uint32_t guest, uint32_t read, uint32_t cap, int output) {
    if (read>cap) return 0x80630013u;
    if (!range(guest,read) || read<44) return BAD_FORMAT;
    const uint8_t *b=SR_HOST(guest);
    if (memcmp(b,"RIFF",4) || memcmp(b+8,"WAVE",4)) return BAD_FORMAT;
    Atrac next={0};
    next.size=rd32(b+4)+8u;
    if (next.size<read) read=next.size;
    if (next.size<44 || next.size>64*1024*1024) return BAD_FORMAT;
    next.loop_start=next.loop_end=-1;
    uint32_t fmt=0, fmt_size=0; int first=0, adjust=0;
    for (uint32_t p=12;p+8<=read;) {
        uint32_t n=rd32(b+p+4), v=p+8;
        if (!memcmp(b+p,"data",4)) {
            if (n>next.size-v) return BAD_FORMAT;
            next.data=v; next.data_size=n; break;
        }
        if (n>read-v) return BAD_FORMAT;
        if (!memcmp(b+p,"fmt ",4)) { fmt=v; fmt_size=n; }
        if (!memcmp(b+p,"fact",4) && n>=4) {
            next.total=rd32(b+v);
            if(n>=8) first=rd32(b+v+4);
            if(n>=12) adjust=first-(int)rd32(b+v+8);
        }
        if (!memcmp(b+p,"smpl",4) && n>=60 && rd32(b+v+28)) {
            next.loop_start=rd32(b+v+44); next.loop_end=rd32(b+v+48);
        }
        if (n>UINT32_MAX-v-1) return BAD_FORMAT;
        p=v+((n+1)&~1u);
    }
    if (!fmt || fmt_size<18 || !next.data) return BAD_FORMAT;
    int tag=rd16(b+fmt);
    next.plus=tag==0xfffe;
    if (tag!=0x270 && !next.plus) return BAD_FORMAT;
    next.channels=rd16(b+fmt+2); next.rate=rd32(b+fmt+4); next.block=rd16(b+fmt+12);
    if (next.channels<1 || next.channels>2 || next.rate!=44100 || !next.block) return BAD_FORMAT;
    next.samples=next.plus?2048:1024; next.output=output;
    next.delay=first+(next.plus?368:69);
    if (first<0 || next.delay<0 || next.delay>next.samples*8) return BAD_FORMAT;
    if (next.total<=0) next.total=(next.data_size/next.block)*next.samples-next.delay;
    if (next.total<=0) return BAD_FORMAT;
    if (next.loop_start>=0) {
        next.loop_start+=adjust-first; next.loop_end+=adjust-first;
        if (next.loop_start<0 || next.loop_end<next.loop_start || next.loop_end>=next.total)
            next.loop_start=next.loop_end=-1;
    }
    const uint8_t *extra=b+fmt+18; int extra_size=rd16(b+fmt+16);
    if (extra_size>(int)fmt_size-18) return BAD_FORMAT;
    /* WAVEFORMATEXTENSIBLE has 22 bytes before the ATRAC3+ codec extra data. */
    if (next.plus) { if (extra_size<22) return BAD_FORMAT; extra+=22; extra_size-=22; }
    next.codec=sh_atrac_codec_create(next.plus,next.channels,next.rate,next.block,extra,extra_size,output);
    if (!next.codec) return API_FAIL;
    next.bytes=malloc(next.size);
    if (!next.bytes) { sh_atrac_codec_destroy(next.codec); return API_FAIL; }
    memcpy(next.bytes,b,read);
    next.used=1; next.guest=guest; next.capacity=cap; next.loaded=read;
    next.packet=next.data; next.skip=next.delay;
    release(a); *a=next;
    fprintf(stderr,"atrac: native %s channels=%d output=%d block=%d samples=%d delay=%d loaded=%u/%u\n",
            a->plus?"ATRAC3+":"ATRAC3",a->channels,output,a->block,a->total,a->delay,read,a->size);
    return 0;
}
static uint32_t set_new(CpuState *s) {
    for (int i=0;i<8;i++) if (!tracks[i].used) {
        uint32_t err=setup(&tracks[i],ARG(0),ARG(1),ARG(1),2); return err?err:(uint32_t)i;
    }
    return 0x80630003u;
}
static uint32_t set_data(CpuState *s) {
    Atrac *a=get(ARG(0)); return a?setup(a,ARG(1),ARG(2),ARG(2),2):BAD_ID;
}
static uint32_t set_mono(CpuState *s) {
    Atrac *a=get(ARG(0)); return a?setup(a,ARG(1),ARG(2),ARG(3),1):BAD_ID;
}
static uint32_t free_id(CpuState *s) {
    Atrac *a=get(ARG(0));if(!a)return BAD_ID;
    fprintf(stderr,"atrac: release id=%u sample=%d/%d loaded=%u/%u empty_events=%u\n",
            ARG(0),a->pos,a->total,a->loaded,a->size,a->empty_events);
    release(a);return 0;
}
static uint32_t channel(CpuState *s) { Atrac *a=get(ARG(0));if(!a)return BAD_ID;put(ARG(1),a->channels);return 0; }
static uint32_t max_sample(CpuState *s) { Atrac *a=get(ARG(0));if(!a)return BAD_ID;put(ARG(1),a->samples);return 0; }
static uint32_t bitrate(CpuState *s) {
    Atrac *a=get(ARG(0));if(!a)return BAD_ID;
    int rate=a->block*352800/1000;
    put(ARG(1),a->plus?((rate>>11)+8)&~15:(rate+511)>>10);return 0;
}
static uint32_t sound_sample(CpuState *s) {
    Atrac *a=get(ARG(0));if(!a)return BAD_ID;
    put(ARG(1),a->total-1);put(ARG(2),a->loop_start);put(ARG(3),a->loop_end);return 0;
}
static uint32_t remaining(CpuState *s) { Atrac *a=get(ARG(0));if(!a)return BAD_ID;put(ARG(1),remain(a));return 0; }
static uint32_t next_position(CpuState *s) {
    Atrac *a=get(ARG(0));if(!a)return BAD_ID;if(a->pos>=a->total)return ALL_DECODED;put(ARG(1),a->pos);return 0;
}
static uint32_t loop_status(CpuState *s) {
    Atrac *a=get(ARG(0));if(!a)return BAD_ID;put(ARG(1),a->loop_num);put(ARG(2),a->loop_start>=0);return 0;
}
static uint32_t set_loop(CpuState *s) {
    Atrac *a=get(ARG(0));if(!a)return BAD_ID;
    if(a->loop_start<0) return (int)ARG(1)<=0?0:0x80630021u;
    a->loop_num=(int)ARG(1);return 0;
}
static void write_info(Atrac *a,uint32_t *ptr,uint32_t *bytes,uint32_t *offset) {
    *offset=a->loaded; *bytes=0; *ptr=a->guest;
    if(a->loaded>=a->size){*offset=0;return;}
    if(a->capacity>=a->size) { *ptr+=a->loaded;*bytes=a->size-a->loaded; }
    else {
        /* Keep PSP-sized flow control: only replace compressed bytes already consumed. */
        uint32_t valid=a->loaded>a->packet?a->loaded-a->packet:0;
        *bytes=a->capacity>valid?a->capacity-valid:0;
        if(*bytes>a->size-a->loaded)*bytes=a->size-a->loaded;
    }
}
static uint32_t stream_info(CpuState *s) {
    Atrac *a=get(ARG(0));if(!a)return BAD_ID;uint32_t p,n,o;write_info(a,&p,&n,&o);
    put(ARG(1),p);put(ARG(2),n);put(ARG(3),o);return 0;
}
static uint32_t add_data(CpuState *s) {
    Atrac *a=get(ARG(0));if(!a)return BAD_ID;uint32_t p,n,o;write_info(a,&p,&n,&o);
    if(ARG(1)>n)return 0x80630018u;
    if(ARG(1) && !range(p,ARG(1)))return BAD_ADDR;
    if(ARG(1))memcpy(a->bytes+a->loaded,SR_HOST(p),ARG(1));a->loaded+=ARG(1);return 0;
}
static uint32_t reset_info(CpuState *s) {
    Atrac *a=get(ARG(0));if(!a)return BAD_ID;
    if(ARG(1)>=(uint32_t)a->total)return BAD_SAMPLE;
    if(!range(ARG(2),32))return BAD_ADDR;
    uint32_t p,n,o;write_info(a,&p,&n,&o);
    uint32_t needed=a->data+((ARG(1)+a->delay)/a->samples+1)*a->block;
    uint32_t minimum=needed>a->loaded?needed-a->loaded:0;
    if(minimum>n)minimum=n;
    put(ARG(2),p);put(ARG(2)+4,n);put(ARG(2)+8,minimum);put(ARG(2)+12,o);
    put(ARG(2)+16,a->guest);put(ARG(2)+20,0);put(ARG(2)+24,0);put(ARG(2)+28,0);return 0;
}
static void seek(Atrac *a,int sample) {
    sh_atrac_codec_flush(a->codec);
    /* Start two complete packets before the target to restore transform history. */
    unsigned raw=sample+a->delay, frame=raw/a->samples;
    unsigned first=frame>2?frame-2:0;
    a->packet=a->data+first*a->block;a->skip=raw-first*a->samples;
    a->pos=sample;a->pcm_at=a->pcm_count=0;
}
static uint32_t reset(CpuState *s) {
    Atrac *a=get(ARG(0));if(!a)return BAD_ID;
    if(ARG(1)>=(uint32_t)a->total)return BAD_SAMPLE;
    if(ARG(2)) {
        uint32_t p,n,o;write_info(a,&p,&n,&o);
        if(ARG(2)>n || !range(p,ARG(2)))return BAD_ADDR;
        memcpy(a->bytes+a->loaded,SR_HOST(p),ARG(2));a->loaded+=ARG(2);
    }
    seek(a,ARG(1));return 0;
}
static uint32_t decode(CpuState *s) {
    Atrac *a=get(ARG(0));if(!a)return BAD_ID;
    uint32_t rem=MEM_R32(s->r[29]+16);
    if(a->pos==0 && !a->empty_events)fprintf(stderr,"atrac: decode start id=%u output=%08x channels=%d\n",ARG(0),ARG(1),a->output);
    put(ARG(2),0);put(ARG(3),a->pos>=a->total);
    if(a->pos>=a->total)return ALL_DECODED;
    if(ARG(1)&1)return 0x80630014u;
    /* PSP allows a NULL output pointer to decode/discard while advancing state. */
    if(ARG(1) && !range(ARG(1),a->samples*a->output*2))return BAD_ADDR;
    while(a->pcm_at>=a->pcm_count) {
        if(a->packet+a->block>a->loaded || a->packet+a->block>a->data+a->data_size) {
            if(a->empty_events++<8)fprintf(stderr,"atrac: buffer empty id=%u sample=%d packet=%u loaded=%u/%u\n",
                    ARG(0),a->pos,a->packet,a->loaded,a->size);
            return 0x80630023u;
        }
        int n=sh_atrac_codec_decode(a->codec,a->bytes+a->packet,a->block,a->pcm);
        if(n<0) { fprintf(stderr,"atrac: decode error %d at %u\n",n,a->packet);return API_FAIL; }
        a->packet+=a->block;a->pcm_count=n;a->pcm_at=a->skip<n?a->skip:n;
        a->skip-=a->pcm_at;
    }
    int n=a->pcm_count-a->pcm_at;
    int end=(a->loop_num && a->loop_end>=a->pos)?a->loop_end+1:a->total;
    if(n>end-a->pos)n=end-a->pos;
    if(ARG(1))memcpy(SR_HOST(ARG(1)),a->pcm+a->pcm_at*a->output,n*a->output*2);
    a->pcm_at+=n;a->pos+=n;
    if(a->loop_num && a->pos==a->loop_end+1) {
        if(a->loop_num>0)--a->loop_num;seek(a,a->loop_start);
    }
    put(ARG(2),n);put(ARG(3),a->pos>=a->total);put(rem,remain(a));return 0;
}
void sh_atrac_register(void) {
    sr_hle_register(0x7a20e7af,"sceAtracSetDataAndGetID",set_new);
    sr_hle_register(0x0e2a73ab,"sceAtracSetData",set_data);
    sr_hle_register(0x5cf9d852,"sceAtracSetMOutHalfwayBuffer",set_mono);
    sr_hle_register(0x61eb33f5,"sceAtracReleaseAtracID",free_id);
    sr_hle_register(0x31668baa,"sceAtracGetChannel",channel);
    sr_hle_register(0xa554a158,"sceAtracGetBitrate",bitrate);
    sr_hle_register(0xd6a5f2f7,"sceAtracGetMaxSample",max_sample);
    sr_hle_register(0x6a8c3cd5,"sceAtracDecodeData",decode);
    sr_hle_register(0x9ae849a7,"sceAtracGetRemainFrame",remaining);
    sr_hle_register(0x5d268707,"sceAtracGetStreamDataInfo",stream_info);
    sr_hle_register(0x7db31251,"sceAtracAddStreamData",add_data);
    sr_hle_register(0xe23e3a35,"sceAtracGetNextDecodePosition",next_position);
    sr_hle_register(0xa2bba8be,"sceAtracGetSoundSample",sound_sample);
    sr_hle_register(0xfaa4f89b,"sceAtracGetLoopStatus",loop_status);
    sr_hle_register(0x868120b5,"sceAtracSetLoopNum",set_loop);
    sr_hle_register(0x644e5607,"sceAtracResetPlayPosition",reset);
    sr_hle_register(0x2dd3e298,"sceAtracGetBufferInfoForResetting",reset_info);
}
