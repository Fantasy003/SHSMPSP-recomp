/* Front-end events -> PSP controller samples, with an explicitly focused test window. */
#include "recomp.h"
#include "gpu_sdl3vk/sdl3vk.h"
#include "pc_controls.h"
#include <SDL3/SDL.h>
#include <stdio.h>
#include <string.h>
void sr_ctrl_sample(void);
static uint32_t read_pad(void) {
    CpuState cpu={0};cpu.r[4]=0x08808000;cpu.r[5]=1;
    sr_syscall(&cpu,0x1f803938);
    if(cpu.r[2]!=1)return 0xffffffff;
    return MEM_R32(0x08808004);
}
static uint32_t tap_key(SDL_Scancode key) {
    SDL_Event event = {.key = {.type = SDL_EVENT_KEY_DOWN, .scancode = key}};
    SDL_PushEvent(&event);
    event.type = SDL_EVENT_KEY_UP;
    SDL_PushEvent(&event);
    sr_ctrl_sample();
    return read_pad();
}

static int check_profiles(bool check_input) {
    ShControls edited = *sh_controls();
    if (edited.invert_mouse_y) return 29;
    static uint32_t prompt[SH_PROMPT_WIDTH * SH_PROMPT_HEIGHT * SH_UI_SCALE * SH_UI_SCALE];
    static uint32_t rebound[sizeof(prompt) / sizeof(prompt[0])];
    uint32_t grab[16 * 16 * SH_UI_SCALE * SH_UI_SCALE] = {0};
    uint32_t grab_pad[sizeof(grab) / sizeof(grab[0])] = {0};
    if (!sh_prompt_render(prompt, SH_PROMPT_WIDTH, SH_PROMPT_HEIGHT, SH_UI_SCALE,
                          SH_PROMPT_ATLAS))
        return 12;
    edited.keys[SH_CROSS] = SDL_SCANCODE_G;
    edited.language = SH_ENGLISH;
    edited.hide_cursor = true;
    edited.invert_mouse_y = true;
    if (!sh_controls_apply(&edited)) return 13;
    if (check_input && (tap_key(SDL_SCANCODE_E) || tap_key(SDL_SCANCODE_X) || tap_key(SDL_SCANCODE_G) != 0x4000))
        return 14;
    if (!sh_prompt_render(rebound, SH_PROMPT_WIDTH, SH_PROMPT_HEIGHT, SH_UI_SCALE,
                          SH_PROMPT_ATLAS) ||
        !memcmp(prompt, rebound, sizeof(prompt)) ||
        !sh_prompt_render(grab, 16, 16, SH_UI_SCALE, SH_PROMPT_GRAB_X))
        return 15;
    sh_controls_load();
    if (sh_controls()->keys[SH_CROSS] != SDL_SCANCODE_G || sh_controls()->language != SH_ENGLISH ||
        !sh_controls()->hide_cursor || !sh_controls()->invert_mouse_y)
        return 16;

    edited.device = SH_GAMEPAD;
    edited.pad[SH_CROSS] = SDL_GAMEPAD_BUTTON_EAST;
    edited.pad[SH_CIRCLE] = SDL_GAMEPAD_BUTTON_SOUTH;
    if (!sh_controls_apply(&edited) || (check_input && tap_key(SDL_SCANCODE_G))) return 17;
    memset(prompt, 0, sizeof(prompt));
    if (!sh_prompt_render(prompt, SH_PROMPT_WIDTH, SH_PROMPT_HEIGHT, SH_UI_SCALE,
                          SH_PROMPT_ATLAS) ||
        !memcmp(prompt, rebound, sizeof(prompt)) ||
        !sh_prompt_render(grab_pad, 16, 16, SH_UI_SCALE, SH_PROMPT_GRAB_X) ||
        !memcmp(grab, grab_pad, sizeof(grab)))
        return 18;
    if (!check_input) {
        /* PlayStation keeps the PSP artwork for stock bindings and still
           redraws prompts for buttons the player remapped. */
        edited.pad_layout = SH_LAYOUT_PLAYSTATION;
        if (!sh_controls_apply(&edited)) return 24;
        sh_controls_load();
        if (sh_controls()->pad_layout != SH_LAYOUT_PLAYSTATION) return 25;
        memcpy(grab, grab_pad, sizeof(grab));
        if (!sh_prompt_render(grab, 16, 16, SH_UI_SCALE, SH_PROMPT_GRAB_X) ||
            !memcmp(grab, grab_pad, sizeof(grab))) return 26;
        memcpy(edited.pad, sh_controls_defaults.pad, sizeof(edited.pad));
        if (!sh_controls_apply(&edited)) return 27;
        for (size_t i = 0; i < sizeof(grab) / sizeof(grab[0]); i++) grab[i] = 0x60e6f1c2u;
        memcpy(grab_pad, grab, sizeof(grab));
        if (!sh_prompt_render(grab, 16, 16, SH_UI_SCALE, SH_PROMPT_GRAB_X) ||
            memcmp(grab, grab_pad, sizeof(grab))) return 28;
        edited.hide_cursor = false;
        edited.invert_mouse_y = false;
        if (!sh_controls_apply(&edited)) return 22;
        sh_controls_load();
        return sh_controls()->hide_cursor || sh_controls()->invert_mouse_y ? 23 : 0;
    }
    SDL_VirtualJoystickDesc desc;
    SDL_INIT_INTERFACE(&desc);
    desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    desc.nbuttons = 2;
    desc.button_mask = (1u << SDL_GAMEPAD_BUTTON_SOUTH) | (1u << SDL_GAMEPAD_BUTTON_EAST);
    desc.name = "Shattered controller regression";
    SDL_JoystickID id = SDL_AttachVirtualJoystick(&desc);
    SDL_Joystick *joystick = id ? SDL_OpenJoystick(id) : NULL;
    if (!joystick) return 19;
    sr_ctrl_sample();
    if (!SDL_SetJoystickVirtualButton(joystick, 1, true)) return 20;
    sr_ctrl_sample();
    if (read_pad() != 0x4000) return 21;
    SDL_CloseJoystick(joystick);
    SDL_DetachVirtualJoystick(id);
    return 0;
}
int main(int argc, char **argv) {
    if (argc == 2 && !strcmp(argv[1],"--prompts")) {
        sh_controls_load();
        int result=check_profiles(false);
        if (!result) puts("HD prompts: keyboard rebinding, controller labels and grab prompts: OK");
        return result;
    }
    sr_mem_init();gui_init("Silent Hill - input regression");
    Uint64 deadline=SDL_GetTicks()+20000;
    while(!SDL_GetKeyboardFocus() && SDL_GetTicks()<deadline)gui_present(0x04000000,3,512);
    if(!SDL_GetKeyboardFocus()) { fputs("Input test needs its window activated\n",stderr);return 2; }
    struct { SDL_Scancode key;uint32_t mask; } cases[]={
        {SDL_SCANCODE_RETURN,8},{SDL_SCANCODE_TAB,1},{SDL_SCANCODE_E,0x4000},
        {SDL_SCANCODE_X,0x4000},{SDL_SCANCODE_Q,0x2000},{SDL_SCANCODE_Z,0x2000},
        {SDL_SCANCODE_SPACE,0x8000},{SDL_SCANCODE_LSHIFT,0x8000},{SDL_SCANCODE_F,0x1000},
        {SDL_SCANCODE_LCTRL,0x100},{SDL_SCANCODE_R,0x200},{SDL_SCANCODE_UP,0x10},
        {SDL_SCANCODE_RIGHT,0x20},{SDL_SCANCODE_DOWN,0x40},{SDL_SCANCODE_LEFT,0x80}};
    sr_ctrl_sample();read_pad();
    /* Input must work even when the game stops presenting frames. */
    SDL_Event idle;memset(&idle,0,sizeof(idle));idle.type=SDL_EVENT_KEY_DOWN;idle.key.scancode=SDL_SCANCODE_RETURN;
    SDL_PushEvent(&idle);idle.type=SDL_EVENT_KEY_UP;SDL_PushEvent(&idle);
    sr_ctrl_sample();if(read_pad()!=8)return 10;
    sr_ctrl_sample();if(read_pad()!=0)return 11;
    for(unsigned i=0;i<sizeof(cases)/sizeof(cases[0]);++i) {
        SDL_Event e;memset(&e,0,sizeof(e));e.type=SDL_EVENT_KEY_DOWN;e.key.scancode=cases[i].key;
        SDL_PushEvent(&e);e.type=SDL_EVENT_KEY_UP;SDL_PushEvent(&e);
        gui_present(0x04000000,3,512);sr_ctrl_sample();
        uint32_t got=read_pad();
        if(got!=cases[i].mask) { fprintf(stderr,"key %d mask=%x expected=%x\n",cases[i].key,got,cases[i].mask);return 3; }
        sr_ctrl_sample();if(read_pad()!=0) { fputs("Button remained pressed after release\n",stderr);return 4; }
    }
    SDL_Event e;memset(&e,0,sizeof(e));e.type=SDL_EVENT_MOUSE_BUTTON_DOWN;e.button.button=SDL_BUTTON_LEFT;
    SDL_PushEvent(&e);e.type=SDL_EVENT_MOUSE_BUTTON_UP;SDL_PushEvent(&e);
    gui_present(0x04000000,3,512);sr_ctrl_sample();
    if(read_pad()!=0x4000)return 5;
    sr_ctrl_sample();if(read_pad()!=0)return 6;
    /* Right-button capture and relative motion must produce R plus analog look. */
    CpuState cpu={0};cpu.r[4]=1;sr_syscall(&cpu,0x1f4011e6);
    memset(&e,0,sizeof(e));e.type=SDL_EVENT_MOUSE_BUTTON_DOWN;e.button.button=SDL_BUTTON_RIGHT;
    SDL_PushEvent(&e);gui_present(0x04000000,3,512);sr_ctrl_sample();
    if(read_pad()!=0x200)return 7;
    memset(&e,0,sizeof(e));e.type=SDL_EVENT_MOUSE_MOTION;e.motion.xrel=5;e.motion.yrel=-3;
    SDL_PushEvent(&e);gui_present(0x04000000,3,512);sr_ctrl_sample();
    if(read_pad()!=0x200 || MEM_R8(0x08808008)!=158 || MEM_R8(0x08808009)!=110)return 8;
    memset(&e,0,sizeof(e));e.type=SDL_EVENT_MOUSE_BUTTON_UP;e.button.button=SDL_BUTTON_RIGHT;
    SDL_PushEvent(&e);gui_present(0x04000000,3,512);sr_ctrl_sample();
    if(read_pad()!=0 || MEM_R8(0x08808008)!=128 || MEM_R8(0x08808009)!=128)return 9;
    puts("Default keyboard mappings, mouse tap and R+analog look/release: OK");
    int profiles = check_profiles(true);
    sdl3vk_shutdown();
    if (profiles) return profiles;
    puts("Rebinding, persistence, device selection, controller input and button glyphs: OK");
    return 0;
}
