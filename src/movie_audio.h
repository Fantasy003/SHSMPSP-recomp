#pragma once
#include <stdint.h>
typedef struct ShMovieAudio ShMovieAudio;
ShMovieAudio *sh_movie_audio_create(void);
void sh_movie_audio_destroy(ShMovieAudio *a);
int sh_movie_audio_feed(ShMovieAudio *a,const uint8_t *data,unsigned size);
int sh_movie_audio_ready(ShMovieAudio *a,int channel,int64_t *pts);
int sh_movie_audio_decode(ShMovieAudio *a,int channel,int16_t *pcm);
