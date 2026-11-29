#include "movie_audio.h"
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
int main(int argc,char **argv) {
    if(argc!=4)return 1;
    FILE *in=fopen(argv[1],"rb"),*out=fopen(argv[2],"wb");if(!in || !out)return 2;
    int chunk=atoi(argv[3]);if(chunk<1 || chunk>65536)return 3;
    uint8_t *buf=malloc(chunk);ShMovieAudio *a=sh_movie_audio_create();
    int16_t pcm[4096];int n,frames=0;int64_t pts=-1;
    while((n=fread(buf,1,chunk,in))>0) {
        if(sh_movie_audio_feed(a,buf,n)<0)return 4;
        while(sh_movie_audio_ready(a,0,&pts)) {
            int got=sh_movie_audio_decode(a,0,pcm);if(got!=2048){fprintf(stderr,"decode %d\n",got);return 5;}
            fwrite(pcm,4,got,out);++frames;
        }
    }
    sh_movie_audio_destroy(a);free(buf);fclose(in);fclose(out);
    printf("Movie audio: %d ATRAC3+ frames (%d-byte input chunks)\n",frames,chunk);return frames?0:6;
}
