#include "hd_textures.h"
#include "texture_pack.h"
#include "video_options.h"

#include <libavutil/mem.h>
#include <libavutil/sha.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static const char *pack_path;
static const char *restored_path;
static ShHdTexture *catalog;
static size_t catalog_size;
static struct AVSHA *sha;
enum { GENERATED_SLOTS = 32768 };
static ShHdTexture *generated;
static unsigned generated_scale, generated_count;

static int compare_digest(const void *key, const void *record) {
    const ShHdTexture *texture = record;
    return memcmp(key, texture->digest, sizeof(texture->digest));
}

static int hex_digit(char digit) {
    return digit <= '9' ? digit - '0' : digit - 'a' + 10;
}

static bool texture_path(const ShHdTexture *texture, bool restored, char *path, size_t capacity) {
    const char *directory = restored ? restored_path : pack_path;
    if (!directory) return false;
    char digest[65];
    if (restored) {
        const char digits[] = "0123456789abcdef";
        for (unsigned i = 0; i < sizeof(texture->digest); i++) {
            digest[2*i] = digits[texture->digest[i] >> 4];
            digest[2*i+1] = digits[texture->digest[i] & 15];
        }
        digest[64] = 0;
    }
    int length = restored ? snprintf(path, capacity, "%s/%s%s.dds", directory, digest,
                                     texture->faithful ? "-safe" : "")
                          : snprintf(path, capacity, "%s/%s", directory, texture->file);
    return length >= 0 && (size_t)length < capacity;
}

static bool read_record(const char *line, ShHdTexture *record) {
    char digest[65], filename[64];
    unsigned w, h, hd_w, hd_h;
    int filename_end = 0;
    if (sscanf(line, "%64[0123456789abcdef] %u %u %u %u %63s%n",
               digest, &w, &h, &hd_w, &hd_h, filename, &filename_end) != 6 || strlen(digest) != 64)
        return false;
    if (!w || !h || w > 512 || h > 512 || hd_w > 2048 || hd_h > 2048 ||
        hd_w * hd_h < 2 * w * h ||
        (hd_w & 3) || (hd_h & 3)) return false;
    size_t stem = strspn(filename, "0123456789abcdef-");
    record->faithful = strcmp(filename, "psp4x") == 0;
    bool upscale = record->faithful || strcmp(filename, "psp2x") == 0;
    if (upscale ? hd_w != 2*w || hd_h != 2*h :
                  !stem || strcmp(filename + stem, ".dds")) return false;
    for (unsigned i = 0; i < sizeof(record->digest); i++)
        record->digest[i] = (uint8_t)(hex_digit(digest[i*2]) * 16 + hex_digit(digest[i*2+1]));
    record->width = hd_w;
    record->height = hd_h;
    record->file_width = hd_w;
    record->file_height = hd_h;
    if (!upscale) strcpy(record->file, filename);
    const char *label = strchr(line + filename_end, '\t');
    const char *color = label ? strchr(label + 1, '\t') : NULL;
    if (color) {
        float gain[3], bias[3];
        int fields = sscanf(color, "%f %f %f %f %f %f %u %u %u %u %u", &gain[0], &gain[1], &gain[2],
                            &bias[0], &bias[1], &bias[2], &record->layout, &record->crop_x, &record->crop_y,
                            &record->file_width, &record->file_height);
        if ((fields != 6 && fields != 7 && fields != 11) || record->layout > 31 ||
            ((record->layout & SH_HD_IMAGE_ALPHA) &&
             (!record->faithful || (record->layout & SH_HD_KEEP_ALPHA))))
            return false;
        for (unsigned i = 0; i < 3; i++) {
            if (!(gain[i] >= 0.5f && gain[i] <= 4.0f && bias[i] >= -3.0f && bias[i] <= 3.0f))
                return false;
            uint32_t scale = (uint32_t)lroundf(gain[i] * 4096.0f);
            uint16_t offset = (uint16_t)lroundf(bias[i] * 4096.0f);
            record->color[i] = scale | (uint32_t)offset << 16;
        }
        if (record->color[0] == 4096 && record->color[1] == 4096 && record->color[2] == 4096)
            memset(record->color, 0, sizeof(record->color));
    }
    unsigned oriented_w = record->layout & SH_HD_TRANSPOSE ? hd_h : hd_w;
    unsigned oriented_h = record->layout & SH_HD_TRANSPOSE ? hd_w : hd_h;
    if (oriented_w < w || oriented_h < h) return false;
    if (record->file_width == hd_w && record->file_height == hd_h &&
        (oriented_w % w || oriented_h % h)) return false;
    if ((record->file_width | record->file_height | record->crop_x | record->crop_y) & 3u) return false;
    if (record->file_width > 2048 || record->file_height > 2048 ||
        record->file_width < hd_w || record->file_height < hd_h ||
        record->crop_x > record->file_width - hd_w || record->crop_y > record->file_height - hd_h)
        return false;
    if (upscale && ((record->layout & ~(SH_HD_KEEP_ALPHA | SH_HD_IMAGE_ALPHA)) ||
                    record->crop_x || record->crop_y ||
                    record->file_width != hd_w || record->file_height != hd_h))
        return false;
    return true;
}

bool sh_hd_open(bool compressed_supported) {
    pack_path = getenv("SH_HD_TEXTURES");
    struct stat info;
    if (!pack_path || !*pack_path || stat(pack_path, &info) != 0 || !S_ISDIR(info.st_mode))
        pack_path = NULL;
    restored_path = getenv("SH_HD_RESTORED");
    if (!restored_path || !*restored_path || stat(restored_path, &info) != 0 || !S_ISDIR(info.st_mode))
        restored_path = NULL;
    generated_scale = sh_video_pack_scale();
    if (generated_scale) generated = calloc(GENERATED_SLOTS, sizeof(*generated));
    const char *index = getenv("SH_HD_CATALOG");
    FILE *file = compressed_supported && index && *index ? fopen(index, "r") : NULL;
    char line[256];
    size_t capacity = 0, upscaled = 0;
    while (file && fgets(line, sizeof(line), file)) {
        ShHdTexture record = {0};
        if (!read_record(line, &record)) continue;
        // Optional development catalogs are sorted by their original pixel digest.
        if (catalog_size && compare_digest(record.digest, &catalog[catalog_size-1]) <= 0)
            continue;
        if (catalog_size == capacity) {
            size_t next = capacity ? capacity * 2 : 256;
            if (next > 16384) break;
            ShHdTexture *data = realloc(catalog, next * sizeof(*data));
            if (!data) break;
            catalog = data;
            capacity = next;
        }
        catalog[catalog_size++] = record;
        if (!record.file[0]) upscaled++;
    }
    if (file) fclose(file);
    sha = av_sha_alloc();
    if (!sha) {
        sh_hd_close();
        return false;
    }
    if (catalog_size)
        fprintf(stderr, "HD textures: %zu external mappings (%zu DDS, %zu PSP 2x)\n",
                catalog_size, catalog_size - upscaled, upscaled);
    return true;
}

void sh_hd_close(void) {
    av_freep(&sha);
    free(catalog);
    free(generated);
    generated = NULL;
    generated_count = 0;
    catalog = NULL;
    catalog_size = 0;
}

static void texture_digest(unsigned width, unsigned height, const uint32_t *rgba, uint8_t digest[32]) {
    uint32_t dimensions[] = {width, height};
    av_sha_init(sha, 256);
    av_sha_update(sha, (const uint8_t *)dimensions, sizeof(dimensions));
    av_sha_update(sha, (const uint8_t *)rgba, (size_t)width * height * sizeof(*rgba));
    av_sha_final(sha, digest);
}

bool sh_hd_dump(unsigned width, unsigned height, const uint32_t *rgba) {
    if (!sha || width < 8 || height < 8) return true;
    uint8_t digest[32];
    texture_digest(width, height, rgba, digest);
    return sh_pack_dump(width, height, rgba, digest);
}

static ShHdTexture *find_generated(const uint8_t digest[32], unsigned width, unsigned height) {
    if (!generated) return NULL;
    unsigned hash = digest[0] | (unsigned)digest[1] << 8;
    for (unsigned i = 0; i < GENERATED_SLOTS; i++) {
        ShHdTexture *entry = &generated[(hash + i) & (GENERATED_SLOTS - 1)];
        if (!entry->generated_scale) {
            if (generated_count >= GENERATED_SLOTS * 3 / 4) return NULL;
            generated_count++;
            entry->generated_scale = generated_scale;
            memcpy(entry->digest, digest, 32);
            entry->width = width * generated_scale;
            entry->height = height * generated_scale;
            entry->layout = SH_HD_KEEP_ALPHA;
            entry->missing = !sh_pack_contains(generated_scale, digest, entry->width, entry->height);
            return entry->missing ? NULL : entry;
        }
        if (!compare_digest(digest, entry)) return entry->missing ? NULL : entry;
    }
    return NULL;
}

ShHdTexture *sh_hd_find(unsigned width, unsigned height, const uint32_t *rgba) {
    if (!sha) return NULL;
    uint8_t digest[32];
    texture_digest(width, height, rgba, digest);
    ShHdTexture *local = find_generated(digest, width, height);
    if (local) return local;
    if (!catalog_size) return NULL;
    ShHdTexture *entry = bsearch(digest, catalog, catalog_size, sizeof(*catalog), compare_digest);
    if (entry && !entry->file[0] && !entry->restoration_checked) {
        char path[2048];
        struct stat info;
        entry->restoration_checked = true;
        if (texture_path(entry, true, path, sizeof(path)) && stat(path, &info) == 0 &&
            !S_ISDIR(info.st_mode) &&
            info.st_size == (long long)(128u + (size_t)entry->width * entry->height * 4u)) {
            entry->restored = true;
            entry->width *= 2;
            entry->height *= 2;
            entry->file_width = entry->width;
            entry->file_height = entry->height;
        }
    }
    return entry && !entry->missing ? entry : NULL;
}

static uint32_t le32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

bool sh_hd_read(ShHdTexture *texture, void *pixels, size_t bytes) {
    if (texture->generated_scale) {
        bool ok = bytes == (size_t)texture->width * texture->height * 4 &&
                  sh_pack_read(texture->generated_scale, texture->digest, texture->width, texture->height, pixels);
        texture->missing = !ok;
        return ok;
    }
    char path[2048];
    FILE *file = texture_path(texture, texture->restored, path, sizeof(path)) ? fopen(path, "rb") : NULL;
    uint8_t header[128];
    bool ok = file && fread(header, 1, sizeof(header), file) == sizeof(header) &&
              !memcmp(header, "DDS ", 4) && le32(header+4) == 124 &&
              le32(header+12) == texture->file_height && le32(header+16) == texture->file_width &&
              le32(header+28) <= 1 && le32(header+76) == 32 && (le32(header+80) & 4) &&
              !memcmp(header+84, "DXT5", 4) && !le32(header+112) &&
              bytes == (size_t)texture->width * texture->height;
    if (ok && texture->width == texture->file_width && texture->height == texture->file_height) {
        ok = fread(pixels, 1, bytes, file) == bytes && fgetc(file) == EOF && !ferror(file);
    } else if (ok) {
        /* BC3 stores sixteen bytes per 4x4 block. Copy whole rows from the atlas. */
        unsigned stride = 4 * texture->file_width;
        unsigned row_bytes = 4 * texture->width;
        unsigned start = 128 + texture->crop_y / 4 * stride + texture->crop_x * 4;
        ok = fseek(file, 0, SEEK_END) == 0 &&
             ftell(file) == (long)(128 + texture->file_width * texture->file_height);
        for (unsigned row = 0; ok && row < texture->height / 4; row++)
            ok = fseek(file, start + row * stride, SEEK_SET) == 0 &&
                 fread((uint8_t *)pixels + row * row_bytes, 1, row_bytes, file) == row_bytes;
    }
    if (file) fclose(file);
    if (!ok && texture->restored) {
        texture->restored = false;
        texture->width /= 2;
        texture->height /= 2;
        texture->file_width = texture->width;
        texture->file_height = texture->height;
    } else {
        texture->missing = !ok;
    }
    return ok;
}

static unsigned texel_at(int index, unsigned size, bool clamp) {
    if (clamp) return index < 0 ? 0 : (unsigned)index >= size ? size - 1 : (unsigned)index;
    /* GE texture dimensions are powers of two. */
    return (unsigned)index & (size - 1);
}

static uint32_t cubic_sample(uint32_t a, uint32_t b, uint32_t c, uint32_t d, bool right) {
    uint32_t out = 0;
    for (unsigned shift = 0; shift < 32; shift += 8) {
        int x = (a >> shift) & 255, y = (b >> shift) & 255;
        int z = (c >> shift) & 255, w = (d >> shift) & 255;
        int value = right ? -9*x + 111*y + 29*z - 3*w : -3*x + 29*y + 111*z - 9*w;
        value = (value + 64) / 128;
        int lo = y < z ? y : z, hi = y > z ? y : z;
        if (value < lo) value = lo;
        if (value > hi) value = hi;
        out |= (uint32_t)value << shift;
    }
    return out;
}

bool sh_hd_upscale(const uint32_t *source, unsigned w, unsigned h,
                   bool clamp_u, bool clamp_v, uint32_t *output) {
    if (!w || !h || w > 512 || h > 512 || (w & (w - 1)) || (h & (h - 1))) return false;
    unsigned width = 2*w;
    uint32_t *rows = malloc((size_t)width * h * sizeof(*rows));
    if (!rows) return false;
    for (unsigned y = 0; y < h; y++) {
        const uint32_t *in = source + (size_t)y*w;
        uint32_t *out = rows + (size_t)y*width;
        for (unsigned x = 0; x < w; x++) {
            uint32_t b = in[texel_at((int)x-1,w,clamp_u)], c = in[x];
            uint32_t d = in[texel_at((int)x+1,w,clamp_u)];
            out[2*x] = cubic_sample(in[texel_at((int)x-2,w,clamp_u)],b,c,d,false);
            out[2*x+1] = cubic_sample(b,c,d,in[texel_at((int)x+2,w,clamp_u)],true);
        }
    }
    for (unsigned y = 0; y < h; y++) {
        const uint32_t *a = rows + (size_t)texel_at((int)y-2,h,clamp_v)*width;
        const uint32_t *b = rows + (size_t)texel_at((int)y-1,h,clamp_v)*width;
        const uint32_t *c = rows + (size_t)y*width;
        const uint32_t *d = rows + (size_t)texel_at((int)y+1,h,clamp_v)*width;
        const uint32_t *e = rows + (size_t)texel_at((int)y+2,h,clamp_v)*width;
        uint32_t *out = output + (size_t)(2*y)*width;
        for (unsigned x = 0; x < width; x++) {
            out[x] = cubic_sample(a[x],b[x],c[x],d[x],false);
            out[x+width] = cubic_sample(b[x],c[x],d[x],e[x],true);
        }
    }
    free(rows);
    return true;
}

static uint32_t sample_scaled(const uint32_t *source, unsigned size, unsigned stride,
                              unsigned out, unsigned scale, const int weights[4], bool clamp) {
    int base = (int)(out / scale) - (2*(out % scale) + 1 < scale);
    uint32_t samples[4];
    for (unsigned i = 0; i < 4; i++) samples[i] = source[texel_at(base - 1 + (int)i, size, clamp) * stride];
    uint32_t rgba = 0;
    for (unsigned shift = 0; shift < 32; shift += 8) {
        int a = (samples[0] >> shift) & 255, b = (samples[1] >> shift) & 255;
        int c = (samples[2] >> shift) & 255, d = (samples[3] >> shift) & 255;
        int value = (a*weights[0] + b*weights[1] + c*weights[2] + d*weights[3] + 2048) / 4096;
        int low = b < c ? b : c, high = b > c ? b : c;
        rgba |= (uint32_t)(value < low ? low : value > high ? high : value) << shift;
    }
    return rgba;
}

bool sh_hd_scale(const uint32_t *source, unsigned w, unsigned h, unsigned scale,
                 bool clamp_u, bool clamp_v, uint32_t *output) {
    if (scale == 2) return sh_hd_upscale(source, w, h, clamp_u, clamp_v, output);
    if ((scale != 3 && scale != 4) || !w || !h || w > 512 || h > 512 ||
        (w & (w - 1)) || (h & (h - 1))) return false;
    int weights[4][4];
    for (unsigned phase = 0; phase < scale; phase++) {
        float t = (phase + 0.5f) / scale - 0.5f;
        if (t < 0.0f) t += 1.0f;
        float tt = t*t, ttt = tt*t;
        weights[phase][0] = lroundf(4096.0f * (-0.5f*t + tt - 0.5f*ttt));
        weights[phase][2] = lroundf(4096.0f * (0.5f*t + 2.0f*tt - 1.5f*ttt));
        weights[phase][3] = lroundf(4096.0f * (-0.5f*tt + 0.5f*ttt));
        weights[phase][1] = 4096 - weights[phase][0] - weights[phase][2] - weights[phase][3];
    }
    unsigned width = w * scale;
    uint32_t *rows = malloc((size_t)width * h * sizeof(*rows));
    if (!rows) return false;
    for (unsigned y = 0; y < h; y++)
        for (unsigned x = 0; x < width; x++)
            rows[(size_t)y*width+x] = sample_scaled(source + (size_t)y*w, w, 1, x, scale, weights[x % scale], clamp_u);
    for (unsigned y = 0; y < h*scale; y++)
        for (unsigned x = 0; x < width; x++)
            output[(size_t)y*width+x] = sample_scaled(rows + x, h, width, y, scale, weights[y % scale], clamp_v);
    free(rows);
    return true;
}
