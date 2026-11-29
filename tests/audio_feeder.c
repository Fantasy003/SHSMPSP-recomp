/* Deterministic backend simulation: no device, scheduler or wall-clock timing. */
#include "../tools/psp-recompilation-project/src/rt/audio.c"
#define CHECK(x) do{if(!(x)){fprintf(stderr,"Audio feeder failed line %d: %s\n",__LINE__,#x);return 1;}}while(0)
static int sample(unsigned n) {return 1000+(n%25000);}
int main(void) {
    s_inited=s_ok=1;InitializeCriticalSection(&s_lock);
    int16_t pcm[512],out[BLOCK_FRAMES*2];unsigned produced=0,consumed=0;
    /* Exercise the full ring wrap, including periodic 46 ms producer stalls
     * resembling a busy render frame. Each sample must survive exactly once. */
    for(unsigned tick=0;tick<2000;tick++) {
        if(tick%64<56) {
            while(sr_audio_queued(8)<=sr_audio_lead_frames(256)) {
                for(unsigned i=0;i<256;i++)pcm[i*2]=pcm[i*2+1]=sample(produced+i);
                sr_audio_push(8,pcm,256,0x8000,0x8000);produced+=256;
            }
        }
        audio_pop(out);
        for(unsigned i=0;i<BLOCK_FRAMES;i++) {
            CHECK(out[i*2]==sample(consumed+i));CHECK(out[i*2+1]==out[i*2]);
        }
        consumed+=BLOCK_FRAMES;
    }
    CHECK(consumed>RING_FRAMES*4);
    CHECK(s_late_frames[8]==0);
    /* Channels mix at the same time with independent left/right gain. */
    memset(s_accL,0,sizeof(s_accL));memset(s_accR,0,sizeof(s_accR));memset(s_chw,0,sizeof(s_chw));s_play=0;
    for(int i=0;i<256;i++){pcm[i*2]=1000;pcm[i*2+1]=-1000;}
    sr_audio_push(0,pcm,256,0x8000,0x4000);sr_audio_push(1,pcm,256,0x4000,0x8000);
    audio_pop(out);for(int i=0;i<256;i++)CHECK(out[i*2]==1500 && out[i*2+1]==-1500);
    DeleteCriticalSection(&s_lock);
    printf("Audio feeder: %u sequential frames, 256-sample grains, ring wrap, 46 ms stalls and stereo mixing: OK\n",consumed);return 0;
}
