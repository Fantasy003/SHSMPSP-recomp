#ifndef SH_PC_CONTROLS_H
#define SH_PC_CONTROLS_H

#include <SDL3/SDL.h>

enum ShAction {
    SH_CROSS, SH_CIRCLE, SH_SQUARE, SH_TRIANGLE, SH_L, SH_R,
    SH_START, SH_SELECT, SH_UP, SH_DOWN, SH_LEFT, SH_RIGHT,
    SH_WALK_UP, SH_WALK_DOWN, SH_WALK_LEFT, SH_WALK_RIGHT, SH_MOUSE_LOOK,
    SH_ACTION_COUNT
};
enum { SH_PAD_ACTIONS = SH_WALK_UP };
enum { SH_MOUSE_BIND = SDL_SCANCODE_COUNT, SH_MOUSE_LAST = SH_MOUSE_BIND + SDL_BUTTON_X2 };
enum { SH_PAD_LT = SDL_GAMEPAD_BUTTON_COUNT, SH_PAD_RT };
enum { SH_KEYBOARD, SH_GAMEPAD };
enum { SH_SPANISH, SH_ENGLISH };
enum { SH_LAYOUT_XBOX, SH_LAYOUT_PLAYSTATION };
typedef enum { SH_HAND_HIDDEN, SH_HAND_POINTING, SH_HAND_PINNED } ShHandMode;

typedef struct {
    unsigned device, language, pad_layout;
    bool hide_cursor, invert_mouse_y;
    int keys[SH_ACTION_COUNT];
    int pad[SH_PAD_ACTIONS];
} ShControls;

extern const ShControls sh_controls_defaults;
extern const uint32_t sh_action_bits[SH_PAD_ACTIONS];

void sh_controls_load(void);
bool sh_controls_apply(const ShControls *edited);
const ShControls *sh_controls(void);
uint32_t sh_controls_revision(void);
const wchar_t *sh_language(const wchar_t *spanish, const wchar_t *english);
bool sh_bind_valid(bool gamepad, int binding);
bool sh_controls_valid(const ShControls *options);
int sh_binding_action(bool gamepad, int binding);
ShHandMode sh_pc_hand_mode(void);
const char *sh_binding_name(bool gamepad, int binding);

enum { SH_PROMPT_WIDTH = 256, SH_PROMPT_HEIGHT = 64, SH_UI_SCALE = 4 };
typedef enum {
    SH_PROMPT_NONE, SH_PROMPT_ATLAS, SH_PROMPT_GRAB_X, SH_PROMPT_GRAB_CIRCLE,
    SH_PROMPT_GRAB_SQUARE, SH_PROMPT_GRAB_TRIANGLE
} ShPromptTexture;

static inline bool sh_prompt_size(int w, int h) {
    return (w == SH_PROMPT_WIDTH && h == SH_PROMPT_HEIGHT) || ((w == 16 || w == 32) && h == 16);
}
ShPromptTexture sh_prompt_texture(int width, int height, const uint32_t *pixels);
bool sh_prompt_render(uint32_t *pixels, int width, int height, int scale,
                      ShPromptTexture texture);
bool sh_prompt_upscale(const uint32_t *source, int width, int height, uint32_t *output);
bool sh_glyph_upscale(const uint32_t *source, int width, int height, uint32_t *output);

#endif
