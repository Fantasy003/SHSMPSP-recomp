#include "atrac_codec.h"
#include <libavcodec/avcodec.h>
#include <libavutil/channel_layout.h>
#include <libswresample/swresample.h>
#include <stdlib.h>
#include <string.h>

struct ShAtracCodec {
    AVCodecContext *ctx;
    AVFrame *frame;
    AVPacket *packet;
    SwrContext *swr;
    int output_channels;
};

void sh_atrac_codec_destroy(ShAtracCodec *c) {
    if (!c) return;
    swr_free(&c->swr);
    av_packet_free(&c->packet);
    av_frame_free(&c->frame);
    avcodec_free_context(&c->ctx);
    free(c);
}

ShAtracCodec *sh_atrac_codec_create(int plus, int channels, int rate, int block,
                                   const uint8_t *extra, int extra_size, int output_channels) {
    const AVCodec *codec = avcodec_find_decoder(plus ? AV_CODEC_ID_ATRAC3P : AV_CODEC_ID_ATRAC3);
    ShAtracCodec *c = calloc(1, sizeof(*c));
    if (!c) return NULL;
    c->ctx = avcodec_alloc_context3(codec);
    c->frame = av_frame_alloc();
    c->packet = av_packet_alloc();
    c->output_channels = output_channels;
    if (!codec || !c->ctx || !c->frame || !c->packet) goto fail;
    c->ctx->sample_rate = rate;
    av_channel_layout_default(&c->ctx->ch_layout, channels);
    c->ctx->block_align = block;
    c->ctx->thread_count = 1;
    if (extra_size) {
        c->ctx->extradata = av_mallocz(extra_size + AV_INPUT_BUFFER_PADDING_SIZE);
        if (!c->ctx->extradata) goto fail;
        memcpy(c->ctx->extradata, extra, extra_size);
        c->ctx->extradata_size = extra_size;
    }
    if (avcodec_open2(c->ctx, codec, NULL) < 0) goto fail;
    return c;
fail:
    sh_atrac_codec_destroy(c);
    return NULL;
}

int sh_atrac_codec_decode(ShAtracCodec *c, const uint8_t *data, int size, int16_t *pcm) {
    if (!c || size <= 0) return -1;
    av_packet_unref(c->packet);
    if (av_new_packet(c->packet, size) < 0) return -1;
    memcpy(c->packet->data, data, size);
    int err = avcodec_send_packet(c->ctx, c->packet);
    if (err < 0) return err;
    err = avcodec_receive_frame(c->ctx, c->frame);
    if (err < 0) return err;
    if (c->frame->nb_samples > 2048) return -1;
    if (!c->swr) {
        AVChannelLayout out;
        av_channel_layout_default(&out, c->output_channels);
        err = swr_alloc_set_opts2(&c->swr, &out, AV_SAMPLE_FMT_S16, c->frame->sample_rate,
                                  &c->frame->ch_layout, c->frame->format, c->frame->sample_rate, 0, NULL);
        av_channel_layout_uninit(&out);
        if (err < 0 || swr_init(c->swr) < 0) return -1;
    }
    uint8_t *dest = (uint8_t *)pcm;
    err = swr_convert(c->swr, &dest, 2048, (const uint8_t **)c->frame->extended_data,
                      c->frame->nb_samples);
    av_frame_unref(c->frame);
    return err;
}

void sh_atrac_codec_flush(ShAtracCodec *c) {
    if (!c) return;
    avcodec_flush_buffers(c->ctx);
    if (c->swr) { swr_close(c->swr); swr_init(c->swr); }
}
