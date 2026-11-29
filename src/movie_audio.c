/* PSP MPEG-PS private stream 1 -> complete ATRAC3+ frames -> stereo PCM.
 * PSP subheaders and frame framing follow PPSSPP MpegDemux (GPL-2.0+).
 */
#include "movie_audio.h"
#include "atrac_codec.h"
#include <stdlib.h>
#include <string.h>
typedef struct { uint8_t *p;unsigned n,cap; } Bytes;
typedef struct { unsigned offset;int64_t pts; } Mark;
struct ShMovieAudio {
    Bytes ps,es;
    Mark *marks;unsigned count,mark_cap;
    int channel,requested,block,channels,failed;
    ShAtracCodec *codec;
};
static int append(Bytes *b,const uint8_t *p,unsigned n) {
    if(n>64*1024*1024 || b->n>64*1024*1024-n)return 0;
    if(b->n+n>b->cap) {
        unsigned cap=(b->n+n)*2+4096;uint8_t *v=realloc(b->p,cap);
        if(!v)return 0;b->p=v;b->cap=cap;
    }
    memcpy(b->p+b->n,p,n);b->n+=n;return 1;
}
static void consume(Bytes *b,unsigned n) { memmove(b->p,b->p+n,b->n-n);b->n-=n; }
ShMovieAudio *sh_movie_audio_create(void) {
    ShMovieAudio *a=calloc(1,sizeof(*a));if(a){a->channel=-1;a->requested=0;}return a;
}
void sh_movie_audio_destroy(ShMovieAudio *a) {
    if(!a)return;sh_atrac_codec_destroy(a->codec);free(a->ps.p);free(a->es.p);free(a->marks);free(a);
}
static int mark(ShMovieAudio *a,int64_t pts) {
    if(a->count==a->mark_cap) {
        unsigned cap=a->mark_cap*2+64;Mark *p=realloc(a->marks,cap*sizeof(*p));
        if(!p)return 0;a->marks=p;a->mark_cap=cap;
    }
    a->marks[a->count++]=(Mark){a->es.n,pts};return 1;
}
int sh_movie_audio_feed(ShMovieAudio *a,const uint8_t *data,unsigned size) {
    if(!a || a->failed || !append(&a->ps,data,size))return -1;
    unsigned off=0;
    while(a->ps.n-off>=4) {
        const uint8_t *p=a->ps.p+off;unsigned n=a->ps.n-off;
        if(p[0] || p[1] || p[2]!=1){++off;continue;}
        int code=p[3];unsigned len;
        if(code==0xba) {if(n<14)break;len=14+(p[13]&7);}
        else if(code==0xb9 || code<0xbb)len=4;
        else {if(n<6)break;len=6+((unsigned)p[4]<<8)+p[5];}
        if(n<len)break;
        if(code==0xbd && len>=13 && (p[6]&0xc0)==0x80) {
            unsigned h=9+p[8];
            if(h+4<=len) {
                int ch=p[h];unsigned payload=h+4;
                if(ch>=0xb0 && ch<=0xbf)++payload;
                if(a->channel<0 && (ch&0x1f)==a->requested)a->channel=ch;
                if(ch==a->channel && payload<len) {
                    int64_t pts=-1;
                    if((p[7]&0x80) && p[8]>=5)
                        pts=((int64_t)((p[9]>>1)&7)<<30)|((int64_t)p[10]<<22)|
                            ((int64_t)(p[11]>>1)<<15)|((int64_t)p[12]<<7)|(p[13]>>1);
                    if(pts>=0 && !mark(a,pts))return a->failed=1,-1;
                    if(!append(&a->es,p+payload,len-payload))return a->failed=1,-1;
                }
            }
        }
        off+=len;
    }
    if(off)consume(&a->ps,off);return 0;
}
static void es_consume(ShMovieAudio *a,unsigned n) {
    consume(&a->es,n);
    unsigned out=0;
    for(unsigned i=0;i<a->count;i++) {
        if(a->marks[i].offset==0)continue;
        a->marks[out]=a->marks[i];
        a->marks[out++].offset=a->marks[i].offset<n?0:a->marks[i].offset-n;
    }
    a->count=out;
}
int sh_movie_audio_ready(ShMovieAudio *a,int channel,int64_t *pts) {
    if(!a || a->failed)return 0;
    a->requested=channel;
    unsigned off=0;
    while(off+1<a->es.n && (a->es.p[off]!=0x0f || a->es.p[off+1]!=0xd0))++off;
    if(off)es_consume(a,off);
    if(a->es.n<8)return 0;
    unsigned frame=(((a->es.p[2]&3)<<8)|(a->es.p[3]*8))+16;
    if(frame>a->es.n)return 0;
    if(pts) {
        *pts=-1;
        /* A PES timestamp applies to the first AU beginning in that payload. */
        for(unsigned i=0;i<a->count;i++)if(a->marks[i].offset==0)*pts=a->marks[i].pts;
    }
    return frame;
}
int sh_movie_audio_decode(ShMovieAudio *a,int channel,int16_t *pcm) {
    int size=sh_movie_audio_ready(a,channel,NULL);if(!size)return 0;
    int channels=a->es.p[2]==0x24?1:2;
    if(!a->codec || a->block!=size-8 || a->channels!=channels) {
        sh_atrac_codec_destroy(a->codec);a->block=size-8;a->channels=channels;
        a->codec=sh_atrac_codec_create(1,channels,44100,a->block,NULL,0,2);
    }
    int n=sh_atrac_codec_decode(a->codec,a->es.p+8,size-8,pcm);
    es_consume(a,size);return n;
}
