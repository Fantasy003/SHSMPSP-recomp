/* The game still decodes its original PSMF stream. The renderer uses these
 * independently encoded HD pictures for the corresponding guest video frames. */
#include "movie_hd.h"

#include <libavcodec/avcodec.h>
#include <libavutil/intreadwrite.h>
#include <libswscale/swscale.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { MAX_FRAMES = 4096, MAX_PACKET = 2 * 1024 * 1024 };

struct ShHdMovie {
    const char *name;
    bool loop;
    FILE *file;
    uint64_t source;
    unsigned count;
    long offsets[MAX_FRAMES + 1];
};

static ShHdMovie movies[] = {
    {.name = "PUBDEV"},
    {.name = "INTRO"},
    {.name = "LOOP", .loop = true},
    {.name = "IGC_1"},
};
static AVCodecContext *decoder;
static AVPacket *packet;
static AVFrame *picture;
static struct SwsContext *conversion;
static bool trace;
static bool available;

enum { PSP_MOVIE_BYTES = SH_MOVIE_STRIDE * SH_MOVIE_HEIGHT * 4 };
typedef struct {
    ShHdMovieFrame frame;
    uint32_t address, context;
} FrameSlot;
static FrameSlot slots[16];

static FrameSlot *find_slot(uint32_t address) {
    for (unsigned i = 0; i < sizeof(slots) / sizeof(slots[0]); i++)
        if (slots[i].address == address && slots[i].frame.clip) return &slots[i];
    return NULL;
}

void sh_movie_hd_note(uint32_t address, uint32_t context, ShHdMovie *clip, unsigned index) {
    if (!clip || !clip->file) return;
    FrameSlot *slot = find_slot(address);
    if (!slot) {
        for (unsigned i = 0; i < sizeof(slots) / sizeof(slots[0]); i++) {
            if (!slots[i].frame.clip) {
                slot = &slots[i];
                break;
            }
        }
    }
    if (slot) *slot = (FrameSlot){.frame = {clip, index}, .address = address, .context = context};
}

void sh_movie_hd_transfer(uint32_t source, uint32_t destination) {
    if (!available) return;
    const FrameSlot *slot = find_slot(source);
    if (slot) sh_movie_hd_note(destination, slot->context, slot->frame.clip, slot->frame.index);
}

void sh_movie_hd_dirty(uint32_t address, uint32_t bytes) {
    if (!available || !bytes) return;
    for (unsigned i = 0; i < sizeof(slots) / sizeof(slots[0]); i++) {
        FrameSlot *slot = &slots[i];
        if (slot->frame.clip && (uint64_t)address + bytes > slot->address &&
            address < slot->address + PSP_MOVIE_BYTES)
            slot->frame.clip = NULL;
    }
}

void sh_movie_hd_forget(uint32_t context) {
    if (!available) return;
    for (unsigned i = 0; i < sizeof(slots) / sizeof(slots[0]); i++)
        if (slots[i].context == context) slots[i].frame.clip = NULL;
}

ShHdMovieFrame sh_movie_hd_frame(uint32_t address) {
    const FrameSlot *slot = available ? find_slot(address) : NULL;
    return slot ? slot->frame : (ShHdMovieFrame){0};
}

static bool read_index(ShHdMovie *movie, FILE *file) {
    uint8_t header[28];
    if (fread(header, 1, sizeof(header), file) != sizeof(header) ||
        memcmp(header, "SHMOVIE1", 8) != 0 ||
        AV_RL32(header + 16) != SH_MOVIE_HD_WIDTH || AV_RL32(header + 20) != SH_MOVIE_HD_HEIGHT)
        return false;
    unsigned count = AV_RL32(header + 24);
    if (!count || count > MAX_FRAMES) return false;
    movie->offsets[0] = (long)(sizeof(header) + 4 * count);
    for (unsigned i = 0; i < count; i++) {
        uint8_t encoded[4];
        if (fread(encoded, 1, sizeof(encoded), file) != sizeof(encoded)) return false;
        unsigned size = AV_RL32(encoded);
        if (size < 64 || size > MAX_PACKET || movie->offsets[i] > INT32_MAX - (long)size)
            return false;
        movie->offsets[i + 1] = movie->offsets[i] + (long)size;
    }
    if (fseek(file, 0, SEEK_END) != 0 || ftell(file) != movie->offsets[count]) return false;
    movie->source = AV_RL64(header + 8);
    movie->count = count;
    return true;
}

bool sh_movie_hd_open(void) {
    const char *path = getenv("SH_HD_MOVIES");
    if (!path || !*path || strcmp(path, "0") == 0) return false;
    trace = getenv("SH_MOVIE_TRACE") != NULL;
    unsigned loaded = 0;
    for (unsigned i = 0; i < sizeof(movies) / sizeof(movies[0]); i++) {
        ShHdMovie *movie = &movies[i];
        char name[2048];
        int length = snprintf(name, sizeof(name), "%s/%s.shv", path, movie->name);
        if (length < 0 || (size_t)length >= sizeof(name)) continue;
        FILE *file = fopen(name, "rb");
        if (!file) continue;
        if (read_index(movie, file)) {
            movie->file = file;
            loaded++;
        } else {
            fprintf(stderr, "HD movie: invalid index for %s\n", name);
            fclose(file);
        }
    }
    if (loaded) fprintf(stderr, "HD movie: %u clips available\n", loaded);
    available = loaded != 0;
    return available;
}

void sh_movie_hd_close(void) {
    available = false;
    memset(slots, 0, sizeof(slots));
    for (unsigned i = 0; i < sizeof(movies) / sizeof(movies[0]); i++) {
        if (movies[i].file) fclose(movies[i].file);
        movies[i].file = NULL;
    }
    avcodec_free_context(&decoder);
    av_packet_free(&packet);
    av_frame_free(&picture);
    sws_freeContext(conversion);
    conversion = NULL;
}

ShHdMovie *sh_movie_hd_find(const uint8_t header[2048]) {
    if (!available) return NULL;
    uint64_t digest = UINT64_C(14695981039346656037);
    for (unsigned i = 0; i < 2048; i++)
        digest = (digest ^ header[i]) * UINT64_C(1099511628211);
    for (unsigned i = 0; i < sizeof(movies) / sizeof(movies[0]); i++) {
        if (movies[i].file && movies[i].source == digest) return &movies[i];
    }
    return NULL;
}

static bool open_decoder(void) {
    if (decoder) return true;
    const AVCodec *codec = avcodec_find_decoder(AV_CODEC_ID_MJPEG);
    if (!codec) return false;
    decoder = avcodec_alloc_context3(codec);
    if (!decoder) return false;
    decoder->max_pixels = SH_MOVIE_HD_WIDTH * SH_MOVIE_HD_HEIGHT;
    packet = av_packet_alloc();
    picture = av_frame_alloc();
    if (packet && picture && avcodec_open2(decoder, codec, NULL) == 0) return true;
    avcodec_free_context(&decoder);
    av_packet_free(&packet);
    av_frame_free(&picture);
    return false;
}

static bool convert_picture(uint8_t *rgba) {
    if (picture->width != SH_MOVIE_HD_WIDTH || picture->height != SH_MOVIE_HD_HEIGHT ||
        (picture->format != AV_PIX_FMT_YUV444P && picture->format != AV_PIX_FMT_YUVJ444P))
        return false;
    if (!conversion) {
        conversion = sws_getContext(SH_MOVIE_HD_WIDTH, SH_MOVIE_HD_HEIGHT, AV_PIX_FMT_YUV444P,
                                    SH_MOVIE_HD_WIDTH, SH_MOVIE_HD_HEIGHT, AV_PIX_FMT_RGBA,
                                    SWS_BILINEAR, NULL, NULL, NULL);
        const int *bt601 = sws_getCoefficients(SWS_CS_ITU601);
        if (!conversion || sws_setColorspaceDetails(conversion, bt601, 1, bt601, 1,
                                                    0, 1 << 16, 1 << 16) < 0) {
            sws_freeContext(conversion);
            conversion = NULL;
            return false;
        }
    }
    uint8_t *output[4] = {rgba};
    int stride[4] = {4 * SH_MOVIE_HD_WIDTH};
    return sws_scale(conversion, (const uint8_t *const *)picture->data, picture->linesize,
                     0, SH_MOVIE_HD_HEIGHT, output, stride) == SH_MOVIE_HD_HEIGHT;
}

bool sh_movie_hd_decode(ShHdMovieFrame frame, uint8_t *rgba) {
    ShHdMovie *movie = frame.clip;
    if (!movie || !movie->file) return false;
    unsigned index = frame.index;
    if (movie->loop) index %= movie->count;
    if (index >= movie->count || !open_decoder()) return false;
    long offset = movie->offsets[index];
    int size = (int)(movie->offsets[index + 1] - offset);
    if (fseek(movie->file, offset, SEEK_SET) != 0 || av_new_packet(packet, size) < 0) return false;
    bool ok = fread(packet->data, 1, (size_t)size, movie->file) == (size_t)size &&
              avcodec_send_packet(decoder, packet) == 0 &&
              avcodec_receive_frame(decoder, picture) == 0 && convert_picture(rgba);
    av_packet_unref(packet);
    av_frame_unref(picture);
    if (!ok) {
        fprintf(stderr, "HD movie: failed to decode %s frame %u\n", movie->name, index);
        fclose(movie->file);
        movie->file = NULL;
        avcodec_flush_buffers(decoder);
    } else if (trace && (frame.index < 3 || frame.index % 120 == 0)) {
        fprintf(stderr, "HD movie: %s frame %u (source index %u)\n", movie->name, frame.index, index);
    }
    return ok;
}
