#define _CRT_SECURE_NO_WARNINGS
#include "pc_controls.h"

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>

#define DEFAULT_BINDINGS { SH_KEYBOARD, SH_SPANISH, SH_LAYOUT_XBOX, false, false, { \
    SDL_SCANCODE_E, SDL_SCANCODE_Q, SDL_SCANCODE_SPACE, SDL_SCANCODE_F, \
    SDL_SCANCODE_LCTRL, SDL_SCANCODE_R, SDL_SCANCODE_RETURN, SDL_SCANCODE_TAB, \
    SDL_SCANCODE_UP, SDL_SCANCODE_DOWN, SDL_SCANCODE_LEFT, SDL_SCANCODE_RIGHT, \
    SDL_SCANCODE_W, SDL_SCANCODE_S, SDL_SCANCODE_A, SDL_SCANCODE_D, \
    SH_MOUSE_BIND + SDL_BUTTON_RIGHT }, { \
    SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_WEST, \
    SDL_GAMEPAD_BUTTON_NORTH, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, \
    SDL_GAMEPAD_BUTTON_START, SDL_GAMEPAD_BUTTON_BACK, SDL_GAMEPAD_BUTTON_DPAD_UP, \
    SDL_GAMEPAD_BUTTON_DPAD_DOWN, SDL_GAMEPAD_BUTTON_DPAD_LEFT, SDL_GAMEPAD_BUTTON_DPAD_RIGHT } }

const ShControls sh_controls_defaults = DEFAULT_BINDINGS;
static ShControls current = DEFAULT_BINDINGS;
const uint32_t sh_action_bits[SH_PAD_ACTIONS] = {
    0x4000, 0x2000, 0x8000, 0x1000, 0x0100, 0x0200,
    0x0008, 0x0001, 0x0010, 0x0040, 0x0080, 0x0020
};
static const char *path;
static int key_actions[SH_MOUSE_LAST + 1], pad_actions[SH_PAD_RT + 1];
static uint32_t revision = 1;

const ShControls *sh_controls(void) { return &current; }
uint32_t sh_controls_revision(void) { return revision; }

const wchar_t *sh_language(const wchar_t *spanish, const wchar_t *english) {
    return current.language == SH_ENGLISH ? english : spanish;
}

const char *sh_binding_name(bool gamepad, int binding) {
    if (gamepad) {
        static const char *const face[] = {"A / Cross", "B / Circle", "X / Square", "Y / Triangle"};
        if (binding >= 0 && binding < 4) return face[binding];
        if (binding == SH_PAD_LT) return "LT / L2";
        if (binding == SH_PAD_RT) return "RT / R2";
        if (binding == SDL_GAMEPAD_BUTTON_LEFT_SHOULDER) return "LB / L1";
        if (binding == SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER) return "RB / R1";
        if (binding == SDL_GAMEPAD_BUTTON_GUIDE) return NULL;
        return SDL_GetGamepadStringForButton((SDL_GamepadButton)binding);
    }
    static const char *const mouse_es[] = {"Clic izq.", "Clic central", "Clic der.", "Mouse 4", "Mouse 5"};
    static const char *const mouse_en[] = {"Left click", "Middle click", "Right click", "Mouse 4", "Mouse 5"};
    if (binding > SH_MOUSE_BIND && binding <= SH_MOUSE_LAST)
        return (current.language == SH_ENGLISH ? mouse_en : mouse_es)[binding - SH_MOUSE_BIND - 1];
    if (binding <= SDL_SCANCODE_UNKNOWN || binding >= SDL_SCANCODE_COUNT ||
        binding == SDL_SCANCODE_ESCAPE || binding == SDL_SCANCODE_F9 ||
        binding == SDL_SCANCODE_F10 || binding == SDL_SCANCODE_F11) return NULL;
    return SDL_GetKeyName(SDL_GetKeyFromScancode((SDL_Scancode)binding, SDL_KMOD_NONE, false));
}

bool sh_bind_valid(bool gamepad, int binding) {
    if (binding < 0 || binding > (gamepad ? SH_PAD_RT : SH_MOUSE_LAST)) return false;
    const char *name = sh_binding_name(gamepad, binding);
    return name && *name;
}

bool sh_controls_valid(const ShControls *options) {
    if (options->device > SH_GAMEPAD || options->language > SH_ENGLISH ||
        options->pad_layout > SH_LAYOUT_PLAYSTATION)
        return false;
    for (int profile = SH_KEYBOARD; profile <= SH_GAMEPAD; profile++) {
        const int *bindings = profile == SH_GAMEPAD ? options->pad : options->keys;
        int count = profile == SH_GAMEPAD ? SH_PAD_ACTIONS : SH_ACTION_COUNT;
        for (int i = 0; i < count; i++) {
            if (!sh_bind_valid(profile == SH_GAMEPAD, bindings[i])) return false;
            for (int j = 0; j < i; j++)
                if (bindings[i] == bindings[j]) return false;
        }
    }
    return true;
}

static void add_alias(int *actions, const int *bindings, const int *defaults, int binding, int action) {
    if (actions[binding] < 0 && bindings[action] == defaults[action]) actions[binding] = action;
}

static void update_actions(void) {
    for (int i = 0; i <= SH_MOUSE_LAST; i++) key_actions[i] = -1;
    for (int i = 0; i <= SH_PAD_RT; i++) pad_actions[i] = -1;
    for (int i = 0; i < SH_ACTION_COUNT; i++) key_actions[current.keys[i]] = i;
    for (int i = 0; i < SH_PAD_ACTIONS; i++) pad_actions[current.pad[i]] = i;
    add_alias(key_actions, current.keys, sh_controls_defaults.keys, SDL_SCANCODE_X, SH_CROSS);
    add_alias(key_actions, current.keys, sh_controls_defaults.keys, SH_MOUSE_BIND + SDL_BUTTON_LEFT, SH_CROSS);
    add_alias(key_actions, current.keys, sh_controls_defaults.keys, SDL_SCANCODE_Z, SH_CIRCLE);
    add_alias(key_actions, current.keys, sh_controls_defaults.keys, SDL_SCANCODE_LSHIFT, SH_SQUARE);
    add_alias(pad_actions, current.pad, sh_controls_defaults.pad, SH_PAD_LT, SH_L);
    add_alias(pad_actions, current.pad, sh_controls_defaults.pad, SH_PAD_RT, SH_R);
}

int sh_binding_action(bool gamepad, int binding) {
    if (binding < 0 || binding > (gamepad ? SH_PAD_RT : SH_MOUSE_LAST)) return -1;
    return gamepad ? pad_actions[binding] : key_actions[binding];
}

void sh_controls_load(void) {
    path = getenv("SH_CONTROLS_CONFIG");
    if (!path || !*path) path = "controls.ini";
    current = sh_controls_defaults;
    FILE *file = fopen(path, "r");
    if (file) {
        ShControls edited = sh_controls_defaults;
        unsigned version;
        bool valid = fscanf(file, "SHCONTROLS %u\ndevice=%u\nlanguage=%u\nkeys=",
                            &version, &edited.device, &edited.language) == 3 && version == 1;
        for (int i = 0; valid && i < SH_ACTION_COUNT; i++)
            valid = fscanf(file, "%d", &edited.keys[i]) == 1;
        if (valid) valid = fscanf(file, " pad=%d", &edited.pad[0]) == 1;
        for (int i = 1; valid && i < SH_PAD_ACTIONS; i++)
            valid = fscanf(file, "%d", &edited.pad[i]) == 1;
        unsigned hide_cursor;
        if (valid && fscanf(file, " hide_cursor=%u", &hide_cursor) == 1)
            edited.hide_cursor = hide_cursor == 1;
        unsigned layout;
        if (valid && fscanf(file, " pad_layout=%u", &layout) == 1 && layout <= SH_LAYOUT_PLAYSTATION)
            edited.pad_layout = layout;
        unsigned invert_mouse_y;
        if (valid && fscanf(file, " invert_mouse_y=%u", &invert_mouse_y) == 1)
            edited.invert_mouse_y = invert_mouse_y == 1;
        fclose(file);
        if (valid && sh_controls_valid(&edited)) current = edited;
    }
    update_actions();
    revision++;
}

bool sh_controls_apply(const ShControls *edited) {
    if (!path || !sh_controls_valid(edited)) return false;
    char temp[MAX_PATH * 4];
    int n = snprintf(temp, sizeof(temp), "%s.tmp", path);
    if (n < 0 || (size_t)n >= sizeof(temp)) return false;
    FILE *file = fopen(temp, "w");
    if (!file) return false;
    fprintf(file, "SHCONTROLS 1\ndevice=%u\nlanguage=%u\nkeys=", edited->device, edited->language);
    for (int i = 0; i < SH_ACTION_COUNT; i++) fprintf(file, " %d", edited->keys[i]);
    fputs("\npad=", file);
    for (int i = 0; i < SH_PAD_ACTIONS; i++) fprintf(file, " %d", edited->pad[i]);
    fprintf(file, "\nhide_cursor=%u\npad_layout=%u\ninvert_mouse_y=%u\n",
            (unsigned)edited->hide_cursor, edited->pad_layout, (unsigned)edited->invert_mouse_y);
    bool saved = !ferror(file);
    saved = fclose(file) == 0 && saved;
    if (!saved || !MoveFileExA(temp, path, MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileA(temp);
        return false;
    }
    current = *edited;
    update_actions();
    revision++;
    return true;
}
