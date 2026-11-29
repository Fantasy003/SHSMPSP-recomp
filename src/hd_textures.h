#ifndef SH_HD_TEXTURES_H
#define SH_HD_TEXTURES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    SH_HD_FLIP_U = 1, SH_HD_FLIP_V = 2, SH_HD_TRANSPOSE = 4, SH_HD_KEEP_ALPHA = 8,
    SH_HD_IMAGE_ALPHA = 16
};

typedef struct {
    uint8_t digest[32];
    uint32_t width, height;
    uint32_t file_width, file_height, crop_x, crop_y;
    uint32_t color[3];
    unsigned layout;
    char file[64];
    bool missing, restoration_checked, restored, faithful;
    unsigned generated_scale;
} ShHdTexture;

bool sh_hd_open(bool compressed_supported);
void sh_hd_close(void);
ShHdTexture *sh_hd_find(unsigned width, unsigned height, const uint32_t *rgba);
bool sh_hd_dump(unsigned width, unsigned height, const uint32_t *rgba);
bool sh_hd_read(ShHdTexture *texture, void *pixels, size_t bytes);
bool sh_hd_upscale(const uint32_t *source, unsigned w, unsigned h,
                   bool clamp_u, bool clamp_v, uint32_t *output);
bool sh_hd_scale(const uint32_t *source, unsigned w, unsigned h, unsigned scale,
                 bool clamp_u, bool clamp_v, uint32_t *output);

#endif
