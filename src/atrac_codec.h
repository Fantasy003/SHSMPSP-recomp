/* Native FFmpeg bridge. Input packets must contain complete ATRAC frames. */
#pragma once
#include <stdint.h>
typedef struct ShAtracCodec ShAtracCodec;
ShAtracCodec *sh_atrac_codec_create(int plus, int channels, int rate, int block,
                                   const uint8_t *extra, int extra_size, int output_channels);
void sh_atrac_codec_destroy(ShAtracCodec *c);
int sh_atrac_codec_decode(ShAtracCodec *c, const uint8_t *data, int size, int16_t *pcm);
void sh_atrac_codec_flush(ShAtracCodec *c);
