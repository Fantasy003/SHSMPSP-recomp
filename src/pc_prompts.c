#include "pc_controls.h"
#include "hd_textures.h"

#include <stdlib.h>
#include <windows.h>
#include <wchar.h>

typedef struct {
    uint8_t x, y, w, h, action;
} PromptCell;

/* Regions of the PSP Font_EUR button atlas. The blue UI arrows stay intact. */
static const PromptCell cells[] = {
    {0,0,29,29,SH_DOWN}, {60,0,29,29,SH_UP},
    {0,30,17,17,SH_CIRCLE}, {18,30,17,17,SH_SQUARE},
    {36,30,17,17,SH_TRIANGLE}, {54,30,17,17,SH_SQUARE},
    {120,3,35,18,SH_START},
    {120,22,17,17,SH_CROSS}, {138,22,17,17,SH_CIRCLE}, {156,25,17,17,SH_CROSS},
    {183,23,20,15,SH_L}, {204,23,20,15,SH_L},
    {234,3,20,15,SH_R}, {234,22,20,15,SH_R},
};

ShPromptTexture sh_prompt_texture(int width, int height, const uint32_t *pixels) {
    if (!sh_prompt_size(width, height)) return SH_PROMPT_NONE;
    const uint8_t *bytes = (const uint8_t *)pixels;
    uint64_t hash = 1469598103934665603ull;
    if (width == SH_PROMPT_WIDTH) {
        for (size_t i = 0; i < SH_PROMPT_WIDTH * SH_PROMPT_HEIGHT * 4; i++)
            hash = (hash ^ bytes[i]) * 1099511628211ull;
        return hash == 0xb286c9823d4c6436ull ? SH_PROMPT_ATLAS : SH_PROMPT_NONE;
    }
    /* UI_TTGrabGestures and UI_PSPGestures use the four 16x16 button images.
     * Some GE draws expose the padding of the CLUT4 source row. */
    for (int y = 0; y < 16; y++) {
        const uint8_t *row = bytes + (size_t)y * width * 4;
        for (int i = 0; i < 16 * 4; i++)
            hash = (hash ^ row[i]) * 1099511628211ull;
    }
    switch (hash) {
    case 0xfd38032a611e11b6ull: return SH_PROMPT_GRAB_X;
    case 0x01b5dac6098288fdull: return SH_PROMPT_GRAB_CIRCLE;
    case 0xef4ea49dbb3d7a61ull: return SH_PROMPT_GRAB_SQUARE;
    case 0xe01f04df256108f6ull: return SH_PROMPT_GRAB_TRIANGLE;
    default: return SH_PROMPT_NONE;
    }
}

static const wchar_t *pad_label(int binding, SDL_GamepadType type) {
    static const wchar_t *const face[] = {L"A",L"B",L"X",L"Y",L"\x00d7",L"\x25cb",L"\x25a1",L"\x25b3"};
    if (binding >= SDL_GAMEPAD_BUTTON_SOUTH && binding <= SDL_GAMEPAD_BUTTON_NORTH) {
        SDL_GamepadButtonLabel label = SDL_GetGamepadButtonLabelForType(type, (SDL_GamepadButton)binding);
        if (label >= SDL_GAMEPAD_BUTTON_LABEL_A && label <= SDL_GAMEPAD_BUTTON_LABEL_TRIANGLE)
            return face[label - SDL_GAMEPAD_BUTTON_LABEL_A];
    }
    bool playstation = type == SDL_GAMEPAD_TYPE_PS3 || type == SDL_GAMEPAD_TYPE_PS4 || type == SDL_GAMEPAD_TYPE_PS5;
    bool switch_pad = type >= SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO && type <= SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR;
    switch (binding) {
    case SDL_GAMEPAD_BUTTON_SOUTH: return L"A";
    case SDL_GAMEPAD_BUTTON_EAST: return L"B";
    case SDL_GAMEPAD_BUTTON_WEST: return L"X";
    case SDL_GAMEPAD_BUTTON_NORTH: return L"Y";
    case SDL_GAMEPAD_BUTTON_START: return L"Start";
    case SDL_GAMEPAD_BUTTON_BACK: return L"Back";
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: return playstation ? L"L1" : switch_pad ? L"L" : L"LB";
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return playstation ? L"R1" : switch_pad ? L"R" : L"RB";
    case SH_PAD_LT: return playstation ? L"L2" : switch_pad ? L"ZL" : L"LT";
    case SH_PAD_RT: return playstation ? L"R2" : switch_pad ? L"ZR" : L"RT";
    case SDL_GAMEPAD_BUTTON_LEFT_STICK: return L"L3";
    case SDL_GAMEPAD_BUTTON_RIGHT_STICK: return L"R3";
    case SDL_GAMEPAD_BUTTON_DPAD_UP: return L"\x2191";
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return L"\x2193";
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return L"\x2190";
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return L"\x2192";
    case SDL_GAMEPAD_BUTTON_TOUCHPAD: return L"Touch";
    default: return NULL;
    }
}

static void prompt_label(wchar_t label[32], unsigned action) {
    const ShControls *settings = sh_controls();
    if (settings->device == SH_GAMEPAD) {
        int binding = settings->pad[action];
        SDL_GamepadType type = settings->pad_layout == SH_LAYOUT_PLAYSTATION ?
                               SDL_GAMEPAD_TYPE_PS5 : SDL_GAMEPAD_TYPE_XBOXONE;
        const wchar_t *name = pad_label(binding, type);
        if (name) {
            wcscpy(label, name);
            return;
        }
        MultiByteToWideChar(CP_UTF8, 0, sh_binding_name(true, binding), -1, label, 32);
        return;
    }
    int binding = settings->keys[action];
    switch (binding) {
    case SDL_SCANCODE_UP: wcscpy(label,L"\x2191"); return;
    case SDL_SCANCODE_DOWN: wcscpy(label,L"\x2193"); return;
    case SDL_SCANCODE_LEFT: wcscpy(label,L"\x2190"); return;
    case SDL_SCANCODE_RIGHT: wcscpy(label,L"\x2192"); return;
    case SDL_SCANCODE_SPACE: wcscpy(label,L"Space"); return;
    case SDL_SCANCODE_RETURN: wcscpy(label,L"Enter"); return;
    case SDL_SCANCODE_LSHIFT: case SDL_SCANCODE_RSHIFT: wcscpy(label,L"Shift"); return;
    case SDL_SCANCODE_LCTRL: case SDL_SCANCODE_RCTRL: wcscpy(label,L"Ctrl"); return;
    case SDL_SCANCODE_LALT: case SDL_SCANCODE_RALT: wcscpy(label,L"Alt"); return;
    default: break;
    }
    if (binding > SH_MOUSE_BIND) {
        label[0] = L'M';
        label[1] = L'0' + binding - SH_MOUSE_BIND;
        label[2] = 0;
        return;
    }
    MultiByteToWideChar(CP_UTF8, 0, sh_binding_name(false, binding), -1, label, 32);
}

static RECT prompt_rect(const PromptCell *cell, int scale) {
    return (RECT){cell->x * scale, cell->y * scale,
                  (cell->x + cell->w) * scale, (cell->y + cell->h) * scale};
}

static void draw_label(HDC dc, RECT rect, int scale, const wchar_t *label) {
    FillRect(dc, &rect, GetStockObject(BLACK_BRUSH));
    int length = (int)wcslen(label);
    for (int height = length <= 2 ? 15 : 12; height >= 7; height--) {
        HFONT font = CreateFontW(-height * scale, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                 OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
                                 DEFAULT_PITCH, L"Segoe UI");
        if (!font) return;
        HGDIOBJ old = SelectObject(dc, font);
        SIZE size;
        bool fits = GetTextExtentPoint32W(dc, label, length, &size) &&
                    size.cx <= rect.right - rect.left - 2 * scale;
        if (fits || height == 7)
            DrawTextW(dc, label, length, &rect, DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_NOPREFIX);
        SelectObject(dc, old);
        DeleteObject(font);
        if (fits) break;
    }
}

bool sh_prompt_render(uint32_t *pixels, int width, int height, int scale,
                      ShPromptTexture texture) {
    bool atlas = texture == SH_PROMPT_ATLAS;
    if (!sh_prompt_size(width, height) || atlas != (width == SH_PROMPT_WIDTH) ||
        texture < SH_PROMPT_ATLAS || texture > SH_PROMPT_GRAB_TRIANGLE ||
        (scale != 1 && scale != SH_UI_SCALE)) return false;
    PromptCell grab = {0, 0, 16, 16, atlas ? SH_CROSS : SH_CROSS + texture - SH_PROMPT_GRAB_X};
    const PromptCell *regions = atlas ? cells : &grab;
    unsigned count = atlas ? sizeof(cells) / sizeof(cells[0]) : 1;
    int stride = width * scale;
    BITMAPINFO info = {.bmiHeader = {.biSize = sizeof(BITMAPINFOHEADER), .biWidth = stride,
                        .biHeight = -height * scale, .biPlanes = 1, .biBitCount = 32}};
    HDC dc = CreateCompatibleDC(NULL);
    if (!dc) return false;
    uint32_t *ink;
    HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, (void **)&ink, NULL, 0);
    if (!bitmap) { DeleteDC(dc); return false; }
    HGDIOBJ previous = SelectObject(dc, bitmap);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255,255,255));
    bool drawn[sizeof(cells) / sizeof(cells[0])] = {0};
    for (unsigned i = 0; i < count; i++) {
        wchar_t label[32] = {0};
        unsigned action = regions[i].action;
        const ShControls *settings = sh_controls();
        if (settings->device == SH_GAMEPAD && settings->pad_layout == SH_LAYOUT_PLAYSTATION &&
            settings->pad[action] == sh_controls_defaults.pad[action])
            continue; /* Keep the original PSP artwork for unchanged bindings. */
        prompt_label(label, action);
        if (label[0]) {
            draw_label(dc, prompt_rect(&regions[i], scale), scale, label);
            drawn[i] = true;
        }
    }
    GdiFlush();
    for (unsigned i = 0; i < count; i++) {
        if (!drawn[i]) continue;
        RECT rect = prompt_rect(&regions[i], scale);
        for (int y = rect.top; y < rect.bottom; y++) {
            for (int x = rect.left; x < rect.right; x++) {
                size_t offset = (size_t)y * stride + x;
                uint32_t coverage = ink[offset] & 255u;
                pixels[offset] = coverage ? 0x00ffffffu | (coverage << 24) : 0;
            }
        }
    }
    SelectObject(dc, previous);
    DeleteObject(bitmap);
    DeleteDC(dc);
    return true;
}

bool sh_prompt_upscale(const uint32_t *source, int width, int height, uint32_t *output) {
    uint32_t *middle = malloc((size_t)width * height * 4 * sizeof(*middle));
    if (!middle) return false;
    bool ok = sh_hd_upscale(source, width, height, true, true, middle) &&
              sh_hd_upscale(middle, 2 * width, 2 * height, true, true, output);
    free(middle);
    return ok;
}

static int bounded_index(int index, int length) {
    return index < 0 ? 0 : index >= length ? length - 1 : index;
}

/* Monotone cubic reconstruction of the PSP font's alpha only. The decoded
 * palette is white ink, so keep white RGB all the way to transparent edges. */
static unsigned glyph_alpha(int a, int b, int c, int d, unsigned phase) {
    static const int weights[4][4] = {
        {-49,987,93,-7}, {-75,745,399,-45}, {-45,399,745,-75}, {-7,93,987,-49},
    };
    const int *k = weights[phase];
    int value = (a*k[0] + b*k[1] + c*k[2] + d*k[3] + 512) / 1024;
    int lo = b < c ? b : c, hi = b < c ? c : b;
    return value < lo ? lo : value > hi ? hi : value;
}

bool sh_glyph_upscale(const uint32_t *source, int width, int height, uint32_t *output) {
    int stride = width * SH_UI_SCALE;
    uint8_t *rows = malloc((size_t)stride * height);
    if (!rows) return false;
    for (int y = 0; y < height; y++) {
        const uint32_t *in = source + (size_t)y * width;
        uint8_t *out = rows + (size_t)y * stride;
        for (int x = 0; x < stride; x++) {
            int base = (x + 2) / 4 - 1;
            unsigned phase = (x + 2) & 3;
            out[x] = glyph_alpha(in[bounded_index(base - 1, width)] >> 24,
                                 in[bounded_index(base,     width)] >> 24,
                                 in[bounded_index(base + 1, width)] >> 24,
                                 in[bounded_index(base + 2, width)] >> 24, phase);
        }
    }
    for (int y = 0; y < height * SH_UI_SCALE; y++) {
        int base = (y + 2) / 4 - 1;
        unsigned phase = (y + 2) & 3;
        const uint8_t *a = rows + (size_t)bounded_index(base - 1, height) * stride;
        const uint8_t *b = rows + (size_t)bounded_index(base,     height) * stride;
        const uint8_t *c = rows + (size_t)bounded_index(base + 1, height) * stride;
        const uint8_t *d = rows + (size_t)bounded_index(base + 2, height) * stride;
        uint32_t *out = output + (size_t)y * stride;
        for (int x = 0; x < stride; x++)
            out[x] = 0x00ffffffu | (glyph_alpha(a[x], b[x], c[x], d[x], phase) << 24);
    }
    free(rows);
    return true;
}
