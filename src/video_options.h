#ifndef SH_VIDEO_OPTIONS_H
#define SH_VIDEO_OPTIONS_H

#include <stdbool.h>
#include <stdint.h>

typedef struct SDL_Window SDL_Window;

void sh_video_options_init(SDL_Window *window);
void sh_video_options_shutdown(void);
bool sh_video_options_poll(void);
void sh_video_render_size(uint32_t *width, uint32_t *height);
unsigned sh_video_fps_limit(void);
bool sh_video_nearest(void);
void sh_video_post_supported(bool supported);
void sh_video_fsr_supported(bool supported);
void sh_video_hdr_supported(bool supported);
bool sh_video_hdr(void);
unsigned sh_video_ao(void);
void sh_video_ao_supported(bool supported);
unsigned sh_video_lod(void);
enum { SH_LOD_ORIGINAL, SH_LOD_LOW, SH_LOD_HIGH };
unsigned sh_video_fov(void);
bool sh_video_ultrawide(void);
unsigned sh_video_antialias(void);
enum { SH_AA_OFF, SH_AA_SPATIAL, SH_AA_FXAA, SH_AA_TAA, SH_AA_MSAA };
void sh_video_msaa_supported(bool supported);
enum { SH_VSYNC_AUTO, SH_VSYNC_ON, SH_VSYNC_OFF };
unsigned sh_video_vsync(void);
bool sh_video_bloom(void);
bool sh_video_fsr(void);
unsigned sh_video_anisotropy(void);
unsigned sh_video_pack_scale(void);
bool sh_video_texture_dump(void);
unsigned sh_video_sharpness(void);
bool sh_video_shadows(void);
bool sh_video_soft_shadows(void);
bool sh_video_tape_grain(void);
bool sh_video_torch_pose(void);
bool sh_video_ground_snow(void);
void sh_video_hd_supported(bool supported);
bool sh_video_hd_textures(void);
enum { SH_TEXTURE_ORIGINAL, SH_TEXTURE_LOW, SH_TEXTURE_HIGH };
unsigned sh_video_texture_quality(void);
bool sh_video_frame_due(uint64_t now, unsigned fps, uint64_t *deadline);

#endif
