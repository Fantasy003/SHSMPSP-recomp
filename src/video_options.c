#define _CRT_SECURE_NO_WARNINGS
#include "video_options.h"
#include "pc_controls.h"
#include "texture_pack.h"

#include <SDL3/SDL.h>
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { unsigned width, height; const wchar_t *label; } Resolution;
static const Resolution output_sizes[] = {
    {960,540,L"960 x 540"}, {1280,720,L"1280 x 720"}, {1600,900,L"1600 x 900"},
    {1920,1080,L"1920 x 1080"}, {2560,1440,L"2560 x 1440"}, {3840,2160,L"3840 x 2160"},
    {2560,1080,L"2560 x 1080"}, {3440,1440,L"3440 x 1440"}, {3840,1600,L"3840 x 1600"},
    {5120,1440,L"5120 x 1440"}, {5120,2160,L"5120 x 2160"}, {7680,2160,L"7680 x 2160"},
};
static const Resolution render_sizes[] = {
    {480,272,L"480 x 272 (PSP)"}, {960,540,L"960 x 540"}, {1280,720,L"1280 x 720"},
    {1600,900,L"1600 x 900"}, {1920,1080,L"1920 x 1080"}, {2560,1440,L"2560 x 1440"},
    {3840,2160,L"3840 x 2160 (4K)"},
};
enum { WINDOWED, BORDERLESS, EXCLUSIVE };
static const wchar_t *const modes[][2] = {
    {L"Ventana",L"Windowed"}, {L"Pantalla completa sin bordes",L"Borderless fullscreen"}, {L"Pantalla completa exclusiva",L"Exclusive fullscreen"},
};
static const unsigned fps_limits[] = {30,60,120};
static const wchar_t *const fps_labels[] = {L"30 FPS",L"60 FPS",L"120 FPS"};
static const wchar_t *const filters[][2] = {{L"Lineal",L"Linear"},{L"P\x00edxel n\x00edtido",L"Sharp pixels"}};
static const wchar_t *const aa_labels[][2] = {
    {L"Desactivado",L"Off"},{L"Espacial",L"Spatial"},{L"FXAA",L"FXAA"},{L"TAA",L"TAA"},{L"MSAA 4x",L"MSAA 4x"},
};
static const wchar_t *const sharpness_labels[][2] = {{L"Desactivada",L"Off"},{L"Baja",L"Low"},{L"Media",L"Medium"},{L"Alta",L"High"}};
static const wchar_t *const texture_labels[][2] = {{L"Original",L"Original"},{L"Baja (texturas 3D opacas)",L"Low (opaque 3D textures)"},{L"Alta (filtrado 3D)",L"High (3D filtering)"}};
static const wchar_t *const toggle_labels[][2] = {{L"Desactivado",L"Off"}, {L"Activado",L"On"}};
static const wchar_t *const vsync_labels[][2] = {{L"Autom\x00e1tico",L"Automatic"},{L"Activado",L"On"},{L"Desactivado",L"Off"}};
static const unsigned aniso_values[] = {1,2,4,8,16};

typedef struct {
    unsigned mode, output, render, fps, filter, antialias, sharpness, textures;
    unsigned shadows, tape_grain, soft_shadows, hd_textures, torch_pose, ground_snow;
    unsigned pack_scale, texture_dump, vsync, bloom, aniso, fsr, hdr, fov, ultrawide, ao, lod;
} VideoOptions;
static const VideoOptions defaults = {WINDOWED,3,4,1,0,0,0,SH_TEXTURE_ORIGINAL,1,1,0,0,0,0};
static VideoOptions current = {WINDOWED,3,4,1,0,0,0,SH_TEXTURE_ORIGINAL,1,1,0,0,0,0};
static unsigned active_render = 4;
static unsigned active_textures;
static unsigned active_pack_scale, active_aniso;
static const char *config_path;
static SDL_Window *game_window;
static HWND game_hwnd;
static WNDPROC previous_proc;
static HMENU options_bar;
static HMENU options_menu;
static unsigned open_requested;
static bool post_supported;
static bool fsr_supported;
static bool hdr_supported;
static bool msaa_supported;
static bool ao_supported;
static bool hd_supported;

#define COUNT(array) (sizeof(array) / sizeof((array)[0]))
enum { ID_VIDEO_MENU = 4100, ID_CONTROLS_MENU, ID_LANGUAGE_MENU,
       ID_MODE = 4200, ID_OUTPUT, ID_RENDER, ID_FPS, ID_FILTER, ID_AA,
       ID_SHARP, ID_TEXTURES, ID_SHADOWS, ID_TAPE_GRAIN, ID_SOFT_SHADOWS, ID_HD_TEXTURES, ID_TORCH_POSE, ID_GROUND_SNOW,
       ID_UPSCALER, ID_VSYNC, ID_BLOOM, ID_ANISO, ID_FSR, ID_ADVANCED, ID_HDR, ID_FOV, ID_ULTRAWIDE, ID_AO, ID_LOD,
       ID_PACK_FIRST = 4250, ID_PACK_DUMP = 4254, ID_PACK_STATUS };

static bool valid(VideoOptions v) {
    return v.mode < COUNT(modes) && v.output < COUNT(output_sizes) &&
           v.render < COUNT(render_sizes) && v.fps < COUNT(fps_limits) && v.filter < COUNT(filters) &&
           v.antialias < COUNT(aa_labels) && v.sharpness < COUNT(sharpness_labels) &&
           v.textures < COUNT(texture_labels) && v.shadows < COUNT(toggle_labels) &&
           v.tape_grain < COUNT(toggle_labels) && v.soft_shadows < COUNT(toggle_labels) &&
           v.hd_textures < COUNT(toggle_labels) && v.torch_pose < COUNT(toggle_labels) &&
           v.ground_snow < COUNT(toggle_labels) && (v.pack_scale == 0 || (v.pack_scale >= 2 && v.pack_scale <= 4)) &&
           v.texture_dump < 2 && v.vsync < COUNT(vsync_labels) && v.bloom < 2 &&
           v.aniso < COUNT(aniso_values) && v.fsr < 2 && v.hdr < 2 && v.fov <= 100 &&
           v.ultrawide < 2 && v.ao <= 2 && v.lod <= SH_LOD_HIGH;
}

static VideoOptions load_options(void) {
    FILE *file = fopen(config_path, "r");
    if (!file) return defaults;
    VideoOptions v = defaults;
    unsigned version = 0;
    int fields = fscanf(file, "SHVIDEO %u\nmode=%u\noutput=%u\nrender=%u\nfps=%u\nfilter=%u\naa=%u\nsharpness=%u\ntextures=%u",
                       &version, &v.mode, &v.output, &v.render, &v.fps, &v.filter,
                       &v.antialias, &v.sharpness, &v.textures);
    if (fields == 9 && version == 1) {
        const struct { const char *name; unsigned *setting, max; } optional[] = {
            {"shadows", &v.shadows, 1}, {"tape_grain", &v.tape_grain, 1},
            {"soft_shadows", &v.soft_shadows, 1}, {"hd_textures", &v.hd_textures, 1},
            {"torch_pose", &v.torch_pose, 1}, {"ground_snow", &v.ground_snow, 1},
            {"texture_dump", &v.texture_dump, 1}, {"vsync", &v.vsync, COUNT(vsync_labels) - 1},
            {"bloom", &v.bloom, 1}, {"aniso", &v.aniso, COUNT(aniso_values) - 1},
            {"fsr", &v.fsr, 1}, {"hdr", &v.hdr, 1}, {"fov", &v.fov, 100},
            {"ultrawide", &v.ultrawide, 1},
            {"ao", &v.ao, 2},
            {"lod", &v.lod, SH_LOD_HIGH},
        };
        char line[128];
        while (fgets(line, sizeof(line), file)) {
            char key[32], trailing;
            unsigned value;
            if (sscanf(line, " %31[a-z_]=%u %c", key, &value, &trailing) != 2) continue;
            if (strcmp(key, "pack_scale") == 0 && (value == 0 || (value >= 2 && value <= 4)))
                v.pack_scale = value;
            for (unsigned i = 0; i < COUNT(optional); ++i)
                if (strcmp(key, optional[i].name) == 0 && value <= optional[i].max)
                    *optional[i].setting = value;
        }
    }
    fclose(file);
    return fields == 9 && version == 1 && valid(v) ? v : defaults;
}

static bool save_options(VideoOptions v) {
    char temporary[MAX_PATH * 4];
    int length = snprintf(temporary, sizeof(temporary), "%s.tmp", config_path);
    if (length < 0 || (size_t)length >= sizeof(temporary)) return false;
    FILE *file = fopen(temporary, "w");
    if (!file) return false;
    int written = fprintf(file, "SHVIDEO 1\nmode=%u\noutput=%u\nrender=%u\nfps=%u\nfilter=%u\naa=%u\nsharpness=%u\ntextures=%u\nshadows=%u\ntape_grain=%u\nsoft_shadows=%u\nhd_textures=%u\ntorch_pose=%u\nground_snow=%u\npack_scale=%u\ntexture_dump=%u\nvsync=%u\nbloom=%u\naniso=%u\nfsr=%u\nhdr=%u\nfov=%u\nultrawide=%u\nao=%u\nlod=%u\n",
                          v.mode, v.output, v.render, v.fps, v.filter, v.antialias, v.sharpness,
                          v.textures, v.shadows, v.tape_grain, v.soft_shadows, v.hd_textures, v.torch_pose, v.ground_snow,
                          v.pack_scale, v.texture_dump, v.vsync, v.bloom, v.aniso, v.fsr, v.hdr, v.fov, v.ultrawide, v.ao, v.lod);
    int closed = fclose(file);
    if (written >= 0 && closed == 0 && MoveFileExA(temporary, config_path, MOVEFILE_REPLACE_EXISTING))
        return true;
    DeleteFileA(temporary);
    return false;
}

static void attach_bar(bool windowed) {
    if (options_bar) {
        SetMenu(game_hwnd, windowed ? options_bar : NULL);
        DrawMenuBar(game_hwnd);
    }
}

static bool leave_fullscreen(void) {
    return SDL_SetWindowFullscreen(game_window, false) && SDL_SyncWindow(game_window);
}

static bool apply_display(VideoOptions v) {
    const Resolution *size = &output_sizes[v.output];
    SDL_DisplayMode exclusive;
    const SDL_DisplayMode *mode = NULL;
    if (v.mode == EXCLUSIVE) {
        SDL_DisplayID display = SDL_GetDisplayForWindow(game_window);
        float refresh = fps_limits[v.fps] == 120 ? 120.0f : 0.0f;
        if (!SDL_GetClosestFullscreenDisplayMode(display, size->width, size->height, refresh, false, &exclusive) ||
            exclusive.w != (int)size->width || exclusive.h != (int)size->height)
            return false;
        mode = &exclusive;
    }
    if (!leave_fullscreen()) return false;
    attach_bar(v.mode == WINDOWED);
    if (!SDL_SetWindowFullscreenMode(game_window, mode)) return false;
    if (v.mode != WINDOWED)
        return SDL_SetWindowFullscreen(game_window, true) && SDL_SyncWindow(game_window);
    return SDL_SetWindowSize(game_window, size->width, size->height) && SDL_SyncWindow(game_window);
}

static void restore_display(void) {
    if (apply_display(current)) return;
    VideoOptions fallback = current;
    fallback.mode = WINDOWED;
    if (apply_display(fallback)) current = fallback;
    fprintf(stderr, "video: could not restore the previous display mode\n");
}

static LRESULT CALLBACK window_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    unsigned command = LOWORD(wparam);
    if (msg == WM_COMMAND && command >= ID_VIDEO_MENU && command <= ID_LANGUAGE_MENU) {
        open_requested = command;
        return 0;
    }
    if (wparam >= VK_F9 && wparam <= VK_F11) {
        /* Windows treats F10 as a system-menu key even in exclusive mode. */
        if (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN) {
            if (!(lparam & (1L << 30))) {
                open_requested = wparam == VK_F9 ? ID_LANGUAGE_MENU :
                                 wparam == VK_F10 ? ID_VIDEO_MENU : ID_CONTROLS_MENU;
            }
            return 0;
        }
        if (msg == WM_KEYUP || msg == WM_SYSKEYUP) return 0;
    }
    return CallWindowProcW(previous_proc, hwnd, msg, wparam, lparam);
}

static HWND control(HWND dialog, const wchar_t *kind, const wchar_t *text, DWORD style,
                    int id, int x, int y, int w, int h) {
    RECT r = {x, y, x + w, y + h};
    MapDialogRect(dialog, &r);
    HWND child = CreateWindowW(kind, text, WS_CHILD | WS_VISIBLE | style,
                              r.left, r.top, r.right-r.left, r.bottom-r.top,
                              dialog, (HMENU)(INT_PTR)id, GetModuleHandleW(NULL), NULL);
    if (child) SendMessageW(child, WM_SETFONT, (WPARAM)GetStockObject(DEFAULT_GUI_FONT), TRUE);
    return child;
}

static HWND row(HWND dialog, const wchar_t *label, int id, int y) {
    control(dialog,L"STATIC",label,0,0,10,y+2,92,12);
    return control(dialog,L"COMBOBOX",L"",CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP,
                   id,104,y,149,100);
}

static void option(HWND combo, const wchar_t *label) {
    SendMessageW(combo, CB_ADDSTRING, 0, (LPARAM)label);
}

static const wchar_t *controls_title(void) { return sh_language(L"Controles", L"Controls"); }
static const wchar_t *language_title(void) { return sh_language(L"Lenguaje", L"Language"); }

static void update_menu_labels(void) {
    if (!options_bar) return;
    ModifyMenuW(options_menu, ID_VIDEO_MENU, MF_BYCOMMAND | MF_STRING, ID_VIDEO_MENU, L"Video (PC)...\tF10");
    ModifyMenuW(options_menu, ID_CONTROLS_MENU, MF_BYCOMMAND | MF_STRING, ID_CONTROLS_MENU,
                sh_language(L"Controles...\tF11", L"Controls...\tF11"));
    ModifyMenuW(options_menu, ID_LANGUAGE_MENU, MF_BYCOMMAND | MF_STRING, ID_LANGUAGE_MENU,
                sh_language(L"Lenguaje...\tF9", L"Language...\tF9"));
    ModifyMenuW(options_bar, 0, MF_BYPOSITION | MF_POPUP, (UINT_PTR)options_menu,
                sh_language(L"&Opciones", L"&Options"));
    DrawMenuBar(game_hwnd);
}

static INT_PTR owned_settings_dialog(HWND owner, int width, int height, DLGPROC proc, void *edited) {
    const struct {
        DLGTEMPLATE dialog;
        WORD menu, window_class, empty_title;
    } __attribute__((aligned(4))) template = {
        .dialog = {.style = WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME | DS_CENTER,
                   .cx = width, .cy = height},
    };
    return DialogBoxIndirectParamW(GetModuleHandleW(NULL), &template.dialog, owner,
                                   proc, (LPARAM)edited);
}

static INT_PTR settings_dialog(int width, int height, DLGPROC proc, void *edited) {
    return owned_settings_dialog(game_hwnd, width, height, proc, edited);
}

enum { ID_DEVICE = 4300, ID_LANGUAGE, ID_RESET, ID_HIDE_CURSOR, ID_PAD_LAYOUT, ID_INVERT_MOUSE_Y,
       ID_KEY_BIND = 4400, ID_PAD_BIND = 4500 };

static void settings_buttons(HWND dialog, int x, int y) {
    control(dialog,L"BUTTON",sh_language(L"Aplicar",L"Apply"),BS_DEFPUSHBUTTON|WS_TABSTOP,IDOK,x,y,55,15);
    control(dialog,L"BUTTON",sh_language(L"Cancelar",L"Cancel"),BS_PUSHBUTTON|WS_TABSTOP,IDCANCEL,x+61,y,55,15);
}

static HWND bindings_combo(HWND dialog, int id, int x, int y, bool gamepad) {
    HWND combo = control(dialog,L"COMBOBOX",L"",CBS_DROPDOWNLIST|WS_VSCROLL|WS_TABSTOP,
                         id,x,y,92,110);
    for (int binding = 0; binding <= (gamepad ? SH_PAD_RT : SH_MOUSE_LAST); binding++) {
        if (!sh_bind_valid(gamepad, binding)) continue;
        wchar_t name[80];
        if (!MultiByteToWideChar(CP_UTF8, 0, sh_binding_name(gamepad, binding), -1, name, COUNT(name)))
            continue;
        LRESULT item = SendMessageW(combo, CB_ADDSTRING, 0, (LPARAM)name);
        if (item >= 0) SendMessageW(combo, CB_SETITEMDATA, item, binding);
    }
    return combo;
}

static void select_binding(HWND combo, int binding) {
    LRESULT count = SendMessageW(combo, CB_GETCOUNT, 0, 0);
    for (LRESULT item = 0; item < count; item++) {
        if (SendMessageW(combo, CB_GETITEMDATA, item, 0) == binding) {
            SendMessageW(combo, CB_SETCURSEL, item, 0);
            return;
        }
    }
}

static void show_bindings(HWND dialog, const ShControls *edited) {
    for (int i = 0; i < SH_ACTION_COUNT; i++) select_binding(GetDlgItem(dialog, ID_KEY_BIND+i), edited->keys[i]);
    for (int i = 0; i < SH_PAD_ACTIONS; i++) select_binding(GetDlgItem(dialog, ID_PAD_BIND+i), edited->pad[i]);
}

static void change_binding(HWND dialog, int id, ShControls *edited, bool gamepad) {
    HWND combo = GetDlgItem(dialog, id);
    LRESULT item = SendMessageW(combo, CB_GETCURSEL, 0, 0);
    if (item < 0) return;
    int binding = (int)SendMessageW(combo, CB_GETITEMDATA, item, 0);
    int base = gamepad ? ID_PAD_BIND : ID_KEY_BIND;
    int *bindings = gamepad ? edited->pad : edited->keys;
    int action = id - base;
    int count = gamepad ? SH_PAD_ACTIONS : SH_ACTION_COUNT;
    for (int i = 0; i < count; i++) {
        if (i != action && bindings[i] == binding) {
            bindings[i] = bindings[action];
            select_binding(GetDlgItem(dialog, base+i), bindings[i]);
            break;
        }
    }
    bindings[action] = binding;
}

static INT_PTR CALLBACK controls_proc(HWND dialog, UINT msg, WPARAM wparam, LPARAM lparam) {
    if (msg == WM_INITDIALOG) {
        static const wchar_t *const actions[SH_ACTION_COUNT][2] = {
            {L"Interactuar / aceptar",L"Interact / confirm"},
            {L"Cancelar",L"Cancel"},
            {L"Cuadrado",L"Square"},
            {L"Tri\x00e1ngulo",L"Triangle"},
            {L"Gatillo L",L"L shoulder"},
            {L"Gatillo R",L"R shoulder"},
            {L"Pausa",L"Pause"},
            {L"Select",L"Select"},
            {L"Cruceta arriba",L"D-pad up"},
            {L"Cruceta abajo",L"D-pad down"},
            {L"Cruceta izquierda",L"D-pad left"},
            {L"Cruceta derecha",L"D-pad right"},
            {L"Mover adelante",L"Move forward"},
            {L"Mover atr\x00e1s",L"Move back"},
            {L"Mover a la izquierda",L"Move left"},
            {L"Mover a la derecha",L"Move right"},
            {L"Enfocar",L"Focus"},
        };
        const ShControls *edited = (const ShControls *)lparam;
        SetWindowLongPtrW(dialog, DWLP_USER, lparam);
        SetWindowTextW(dialog, controls_title());
        HWND device = row(dialog,sh_language(L"Dispositivo activo",L"Active device"),ID_DEVICE,8);
        option(device,sh_language(L"Teclado y mouse",L"Keyboard and mouse"));
        option(device,sh_language(L"Mando",L"Controller"));
        SendMessageW(device, CB_SETCURSEL, edited->device, 0);
        HWND layout = row(dialog,sh_language(L"Iconos del mando",L"Controller layout"),ID_PAD_LAYOUT,26);
        option(layout,L"Xbox");
        option(layout,L"PlayStation (PSP)");
        SendMessageW(layout, CB_SETCURSEL, edited->pad_layout, 0);
        EnableWindow(layout, edited->device == SH_GAMEPAD);
        control(dialog,L"STATIC",sh_language(L"Acci\x00f3n",L"Action"),0,0,10,47,99,10);
        control(dialog,L"STATIC",sh_language(L"Teclado y mouse",L"Keyboard and mouse"),0,0,111,47,92,10);
        control(dialog,L"STATIC",sh_language(L"Mando",L"Controller"),0,0,210,47,92,10);
        for (int i = 0; i < SH_ACTION_COUNT; i++) {
            int y = 60+17*i;
            control(dialog,L"STATIC",actions[i][edited->language],0,0,10,y+2,99,12);
            bindings_combo(dialog,ID_KEY_BIND+i,111,y,false);
            if (i < SH_PAD_ACTIONS) bindings_combo(dialog,ID_PAD_BIND+i,210,y,true);
        }
        control(dialog,L"BUTTON",sh_language(L"Ocultar cursor de Windows",L"Hide Windows cursor"),
                BS_AUTOCHECKBOX|WS_TABSTOP,ID_HIDE_CURSOR,10,351,220,12);
        CheckDlgButton(dialog, ID_HIDE_CURSOR, edited->hide_cursor ? BST_CHECKED : BST_UNCHECKED);
        control(dialog,L"BUTTON",sh_language(L"Invertir eje vertical del mouse",L"Invert vertical mouse look"),
                BS_AUTOCHECKBOX|WS_TABSTOP,ID_INVERT_MOUSE_Y,10,368,292,12);
        CheckDlgButton(dialog, ID_INVERT_MOUSE_Y, edited->invert_mouse_y ? BST_CHECKED : BST_UNCHECKED);
        control(dialog,L"STATIC",sh_language(L"El mando usa el stick izquierdo para moverse.",
                                             L"The controller uses the left stick for movement."),0,0,10,385,292,10);
        control(dialog,L"BUTTON",sh_language(L"Restaurar valores",L"Restore defaults"),BS_PUSHBUTTON|WS_TABSTOP,
                ID_RESET,10,402,91,15);
        settings_buttons(dialog,186,402);
        show_bindings(dialog, edited);
        return TRUE;
    }
    if (msg == WM_CLOSE) { EndDialog(dialog, IDCANCEL); return TRUE; }
    if (msg != WM_COMMAND) return FALSE;
    ShControls *edited = (ShControls *)GetWindowLongPtrW(dialog, DWLP_USER);
    unsigned id = LOWORD(wparam);
    if (HIWORD(wparam) == CBN_SELCHANGE) {
        if (id == ID_DEVICE)
            EnableWindow(GetDlgItem(dialog, ID_PAD_LAYOUT),
                         SendDlgItemMessageW(dialog, ID_DEVICE, CB_GETCURSEL, 0, 0) == SH_GAMEPAD);
        if (id >= ID_KEY_BIND && id < ID_KEY_BIND+SH_ACTION_COUNT) change_binding(dialog,id,edited,false);
        if (id >= ID_PAD_BIND && id < ID_PAD_BIND+SH_PAD_ACTIONS) change_binding(dialog,id,edited,true);
        return TRUE;
    }
    switch (id) {
    case ID_RESET:
        memcpy(edited->keys, sh_controls_defaults.keys, sizeof(edited->keys));
        memcpy(edited->pad, sh_controls_defaults.pad, sizeof(edited->pad));
        CheckDlgButton(dialog, ID_HIDE_CURSOR, sh_controls_defaults.hide_cursor ? BST_CHECKED : BST_UNCHECKED);
        CheckDlgButton(dialog, ID_INVERT_MOUSE_Y,
                       sh_controls_defaults.invert_mouse_y ? BST_CHECKED : BST_UNCHECKED);
        show_bindings(dialog, edited);
        return TRUE;
    case IDOK:
        edited->device = (unsigned)SendDlgItemMessageW(dialog, ID_DEVICE, CB_GETCURSEL, 0, 0);
        edited->hide_cursor = IsDlgButtonChecked(dialog, ID_HIDE_CURSOR) == BST_CHECKED;
        edited->pad_layout = (unsigned)SendDlgItemMessageW(dialog, ID_PAD_LAYOUT, CB_GETCURSEL, 0, 0);
        edited->invert_mouse_y = IsDlgButtonChecked(dialog, ID_INVERT_MOUSE_Y) == BST_CHECKED;
        EndDialog(dialog, IDOK);
        return TRUE;
    case IDCANCEL:
        EndDialog(dialog, IDCANCEL);
        return TRUE;
    default:
        return FALSE;
    }
}

static INT_PTR CALLBACK language_proc(HWND dialog, UINT msg, WPARAM wparam, LPARAM lparam) {
    if (msg == WM_INITDIALOG) {
        SetWindowLongPtrW(dialog, DWLP_USER, lparam);
        SetWindowTextW(dialog, language_title());
        HWND language = row(dialog,language_title(),ID_LANGUAGE,10);
        option(language,L"Espa\x00f1ol");
        option(language,L"English");
        SendMessageW(language, CB_SETCURSEL, sh_controls()->language, 0);
        settings_buttons(dialog,137,35);
        return TRUE;
    }
    if (msg == WM_CLOSE) { EndDialog(dialog, IDCANCEL); return TRUE; }
    if (msg != WM_COMMAND) return FALSE;
    switch (LOWORD(wparam)) {
    case IDOK: {
        ShControls *edited = (ShControls *)GetWindowLongPtrW(dialog, DWLP_USER);
        edited->language = (unsigned)SendDlgItemMessageW(dialog, ID_LANGUAGE, CB_GETCURSEL, 0, 0);
        EndDialog(dialog, IDOK);
        return TRUE;
    }
    case IDCANCEL:
        EndDialog(dialog, IDCANCEL);
        return TRUE;
    default:
        return FALSE;
    }
}

static void edit_controls(unsigned command) {
    ShControls edited = *sh_controls();
    bool language = command == ID_LANGUAGE_MENU;
    INT_PTR result = language ? settings_dialog(263, 60, language_proc, &edited)
                              : settings_dialog(312, 426, controls_proc, &edited);
    if (result == -1) fprintf(stderr, "options: could not open settings dialog (%lu)\n", GetLastError());
    if (result != IDOK) return;
    if (!sh_controls_apply(&edited)) {
        MessageBoxW(game_hwnd, sh_language(L"No se pudo guardar la configuraci\x00f3n.",
                                          L"Could not save the settings."),
                    language ? language_title() : controls_title(), MB_OK|MB_ICONWARNING);
        return;
    }
    if (language) update_menu_labels();
}

static void refresh_dialog(HWND dialog) {
    LRESULT mode = SendDlgItemMessageW(dialog, ID_MODE, CB_GETCURSEL, 0, 0);
    LRESULT shadows = SendDlgItemMessageW(dialog, ID_SHADOWS, CB_GETCURSEL, 0, 0);
    EnableWindow(GetDlgItem(dialog, ID_OUTPUT), mode != BORDERLESS);
    EnableWindow(GetDlgItem(dialog, ID_SOFT_SHADOWS), shadows == 1);
}

static INT_PTR CALLBACK texture_pack_proc(HWND dialog, UINT msg, WPARAM wparam, LPARAM lparam) {
    if (msg == WM_INITDIALOG) {
        VideoOptions *v = (VideoOptions *)lparam;
        SetWindowTextW(dialog, L"Texture Upscaler");
        SetWindowLongPtrW(dialog, DWLP_USER, lparam);
        static const wchar_t *const labels[] = {L"x2", L"x3", L"x4"};
        for (unsigned i = 0; i < COUNT(labels); i++)
            control(dialog,L"BUTTON",labels[i],BS_AUTORADIOBUTTON | (i == 0 ? WS_GROUP | WS_TABSTOP : 0),
                    ID_PACK_FIRST + i,10 + i*40,12,36,12);
        CheckRadioButton(dialog, ID_PACK_FIRST, ID_PACK_FIRST+2, ID_PACK_FIRST+(v->pack_scale ? v->pack_scale-2 : 0));
        control(dialog,L"BUTTON",sh_language(L"Volcar texturas nuevas mientras jug\x00e1s",L"Dump new textures while playing"),
                BS_AUTOCHECKBOX | WS_GROUP | WS_TABSTOP,ID_PACK_DUMP,10,33,243,12);
        CheckDlgButton(dialog, ID_PACK_DUMP, v->texture_dump || !v->pack_scale ? BST_CHECKED : BST_UNCHECKED);
        control(dialog,L"STATIC",sh_language(L"Aplic\x00e1 tambi\x00e9n en Video (PC). Reinici\x00e1 para cargar el paquete.",
                                             L"Apply in Video (PC) as well. Restart to load the pack."),0,0,10,52,244,13);
        control(dialog,L"STATIC",L"",0,ID_PACK_STATUS,10,70,244,13);
        settings_buttons(dialog,137,91);
        SetTimer(dialog, 1, 250, NULL);
        SendMessageW(dialog, WM_TIMER, 1, 0);
        return TRUE;
    }
    if (msg == WM_TIMER) {
        unsigned dumped, built, errors;
        bool busy;
        wchar_t status[180];
        sh_pack_status(&dumped,&built,&errors,&busy);
        swprintf(status, COUNT(status), sh_language(L"%ls | Volcadas %u | Generadas %u | Errores %u",
                                                    L"%ls | Dumped %u | Built %u | Errors %u"),
                 busy ? sh_language(L"Procesando",L"Working") : sh_language(L"En espera",L"Idle"), dumped, built, errors);
        SetDlgItemTextW(dialog, ID_PACK_STATUS, status);
        return TRUE;
    }
    if (msg == WM_CLOSE || (msg == WM_COMMAND && LOWORD(wparam) == IDCANCEL)) {
        EndDialog(dialog, IDCANCEL);
        return TRUE;
    }
    if (msg == WM_COMMAND && LOWORD(wparam) == IDOK) {
        VideoOptions *v = (VideoOptions *)GetWindowLongPtrW(dialog, DWLP_USER);
        v->texture_dump = IsDlgButtonChecked(dialog, ID_PACK_DUMP) == BST_CHECKED;
        for (unsigned scale = 2; scale <= 4; scale++)
            if (IsDlgButtonChecked(dialog, ID_PACK_FIRST + scale - 2) == BST_CHECKED) v->pack_scale = scale;
        EndDialog(dialog, IDOK);
        return TRUE;
    }
    return FALSE;
}

static INT_PTR CALLBACK advanced_proc(HWND dialog, UINT msg, WPARAM wparam, LPARAM lparam) {
    if (msg == WM_INITDIALOG) {
        VideoOptions *v = (VideoOptions *)lparam;
        SetWindowTextW(dialog, sh_language(L"Gr\x00e1" L"ficos avanzados", L"Advanced graphics"));
        SetWindowLongPtrW(dialog, DWLP_USER, lparam);
        HWND hdr = row(dialog, L"HDR10", ID_HDR, 10);
        HWND fov = row(dialog, sh_language(L"Campo de visi\x00f3n (FOV)", L"Field of view (FOV)"), ID_FOV, 28);
        HWND wide = row(dialog, L"Ultrawide", ID_ULTRAWIDE, 46);
        HWND ao = row(dialog, sh_language(L"Oclusi\x00f3n ambiental", L"Ambient occlusion"), ID_AO, 64);
        HWND lod = row(dialog, sh_language(L"Distancia de dibujado", L"Draw distance"), ID_LOD, 82);
        option(lod, L"Original");
        option(lod, sh_language(L"Corta", L"Near"));
        option(lod, sh_language(L"Larga", L"Far"));
        option(ao, sh_language(L"Desactivada", L"Off"));
        option(ao, L"SSAO");
        option(ao, L"SSAO+");
        EnableWindow(ao, ao_supported);
        for (unsigned i = 0; i < COUNT(toggle_labels); ++i) {
            option(hdr, toggle_labels[i][sh_controls()->language]);
            option(wide, toggle_labels[i][sh_controls()->language]);
        }
        for (unsigned i = 0; i <= 100; ++i) {
            wchar_t label[12];
            swprintf(label, COUNT(label), L"%u%%", i);
            option(fov, label);
        }
        SendMessageW(hdr, CB_SETCURSEL, v->hdr, 0);
        SendMessageW(fov, CB_SETCURSEL, v->fov, 0);
        SendMessageW(wide, CB_SETCURSEL, v->ultrawide, 0);
        SendMessageW(ao, CB_SETCURSEL, v->ao, 0);
        SendMessageW(lod, CB_SETCURSEL, v->lod, 0);
        EnableWindow(hdr, hdr_supported);
        if (!hdr_supported)
            control(dialog, L"STATIC", sh_language(L"HDR10 no disponible en esta pantalla.", L"HDR10 unavailable on this display."),
                    0, 0, 10, 102, 243, 12);
        control(dialog, L"STATIC", sh_language(L"FOV y Ultrawide se aplican a la c\x00e1mara jugable.",
                                               L"FOV and Ultrawide apply to the gameplay camera."),
                0, 0, 10, 118, 243, 12);
        settings_buttons(dialog, 137, 139);
        return TRUE;
    }
    if (msg == WM_COMMAND && LOWORD(wparam) == IDOK) {
        VideoOptions *v = (VideoOptions *)GetWindowLongPtrW(dialog, DWLP_USER);
        v->hdr = (unsigned)SendDlgItemMessageW(dialog, ID_HDR, CB_GETCURSEL, 0, 0);
        v->fov = (unsigned)SendDlgItemMessageW(dialog, ID_FOV, CB_GETCURSEL, 0, 0);
        v->ultrawide = (unsigned)SendDlgItemMessageW(dialog, ID_ULTRAWIDE, CB_GETCURSEL, 0, 0);
        v->ao = (unsigned)SendDlgItemMessageW(dialog, ID_AO, CB_GETCURSEL, 0, 0);
        v->lod = (unsigned)SendDlgItemMessageW(dialog, ID_LOD, CB_GETCURSEL, 0, 0);
        EndDialog(dialog, IDOK);
        return TRUE;
    }
    if (msg == WM_CLOSE || (msg == WM_COMMAND && LOWORD(wparam) == IDCANCEL)) {
        EndDialog(dialog, IDCANCEL);
        return TRUE;
    }
    return FALSE;
}

static INT_PTR CALLBACK options_proc(HWND dialog, UINT msg, WPARAM wparam, LPARAM lparam) {
    if (msg == WM_INITDIALOG) {
        VideoOptions *v = (VideoOptions *)lparam;
        SetWindowTextW(dialog, L"Video (PC)");
        SetWindowLongPtrW(dialog, DWLP_USER, lparam);
        HWND mode = row(dialog,sh_language(L"Modo de pantalla",L"Display mode"),ID_MODE,10);
        HWND output = row(dialog,sh_language(L"Resoluci\x00f3n de salida",L"Output resolution"),ID_OUTPUT,28);
        HWND render = row(dialog,sh_language(L"Resoluci\x00f3n interna",L"Internal resolution"),ID_RENDER,46);
        HWND fps = row(dialog,sh_language(L"L\x00edmite de FPS",L"FPS limit"),ID_FPS,64);
        HWND filter = row(dialog,sh_language(L"Filtro de imagen",L"Image filter"),ID_FILTER,82);
        HWND aa = row(dialog,L"Antialiasing",ID_AA,100);
        HWND sharpness = row(dialog,sh_language(L"Nitidez",L"Sharpness"),ID_SHARP,118);
        HWND textures = row(dialog,sh_language(L"Calidad de texturas",L"Texture quality"),ID_TEXTURES,136);
        HWND hd = row(dialog,sh_language(L"Texturas HD",L"HD textures"),ID_HD_TEXTURES,154);
        HWND shadows = row(dialog,sh_language(L"Sombras",L"Shadows"),ID_SHADOWS,172);
        HWND soft_shadows = row(dialog,sh_language(L"Suavizar sombras",L"Soft shadows"),ID_SOFT_SHADOWS,190);
        HWND grain = row(dialog,sh_language(L"Granulado de cinta",L"Tape grain"),ID_TAPE_GRAIN,208);
        HWND torch_pose = row(dialog,sh_language(L"Postura con linterna",L"Flashlight pose"),ID_TORCH_POSE,226);
        HWND ground_snow = row(dialog,sh_language(L"Copos en el suelo",L"Ground snowflakes"),ID_GROUND_SNOW,244);
        HWND vsync = row(dialog,L"VSync",ID_VSYNC,262);
        HWND bloom = row(dialog,L"Bloom",ID_BLOOM,280);
        HWND aniso = row(dialog,sh_language(L"Filtrado anisotr\x00f3pico",L"Anisotropic filtering"),ID_ANISO,298);
        HWND fsr = row(dialog,L"FSR Upscaler",ID_FSR,316);
        for (unsigned i=0; i<COUNT(modes); i++) option(mode,modes[i][sh_controls()->language]);
        for (unsigned i=0; i<COUNT(output_sizes); i++) option(output,output_sizes[i].label);
        for (unsigned i=0; i<COUNT(render_sizes); i++) option(render,render_sizes[i].label);
        for (unsigned i=0; i<COUNT(fps_labels); i++) option(fps,fps_labels[i]);
        for (unsigned i=0; i<COUNT(filters); i++) option(filter,filters[i][sh_controls()->language]);
        for (unsigned i=0; i<COUNT(aa_labels); i++)
            if (i != SH_AA_MSAA || msaa_supported) option(aa,aa_labels[i][sh_controls()->language]);
        for (unsigned i=0; i<COUNT(vsync_labels); i++) option(vsync,vsync_labels[i][sh_controls()->language]);
        option(aniso,sh_language(L"Desactivado",L"Off"));
        option(fsr,sh_language(L"Desactivado",L"Off"));
        option(fsr,L"FSR 1 (EASU)");
        for (unsigned i=1; i<COUNT(aniso_values); i++) {
            wchar_t label[8];
            swprintf(label, COUNT(label), L"x%u", aniso_values[i]);
            option(aniso,label);
        }
        for (unsigned i=0; i<COUNT(sharpness_labels); i++) option(sharpness,sharpness_labels[i][sh_controls()->language]);
        for (unsigned i=0; i<COUNT(texture_labels); i++) option(textures,texture_labels[i][sh_controls()->language]);
        option(shadows, sh_language(L"Desactivadas",L"Off"));
        option(shadows, sh_language(L"Activadas",L"On"));
        for (unsigned i=0; i<COUNT(toggle_labels); i++) {
            option(soft_shadows,toggle_labels[i][sh_controls()->language]);
            option(grain,toggle_labels[i][sh_controls()->language]);
            option(hd,toggle_labels[i][sh_controls()->language]);
            option(torch_pose,toggle_labels[i][sh_controls()->language]);
            option(ground_snow,toggle_labels[i][sh_controls()->language]);
            option(bloom,toggle_labels[i][sh_controls()->language]);
        }
        SendMessageW(mode, CB_SETCURSEL, v->mode, 0);
        SendMessageW(output, CB_SETCURSEL, v->output, 0);
        SendMessageW(render, CB_SETCURSEL, v->render, 0);
        SendMessageW(fps, CB_SETCURSEL, v->fps, 0);
        SendMessageW(filter, CB_SETCURSEL, v->filter, 0);
        SendMessageW(aa, CB_SETCURSEL, v->antialias == SH_AA_MSAA && !msaa_supported ? SH_AA_OFF : v->antialias, 0);
        SendMessageW(sharpness, CB_SETCURSEL, v->sharpness, 0);
        SendMessageW(textures, CB_SETCURSEL, v->textures, 0);
        SendMessageW(shadows, CB_SETCURSEL, v->shadows, 0);
        SendMessageW(soft_shadows, CB_SETCURSEL, v->soft_shadows, 0);
        SendMessageW(grain, CB_SETCURSEL, v->tape_grain, 0);
        SendMessageW(hd, CB_SETCURSEL, v->hd_textures, 0);
        SendMessageW(torch_pose, CB_SETCURSEL, v->torch_pose, 0);
        SendMessageW(ground_snow, CB_SETCURSEL, v->ground_snow, 0);
        SendMessageW(vsync, CB_SETCURSEL, v->vsync, 0);
        SendMessageW(bloom, CB_SETCURSEL, v->bloom, 0);
        SendMessageW(aniso, CB_SETCURSEL, v->aniso, 0);
        SendMessageW(fsr, CB_SETCURSEL, v->fsr, 0);
        EnableWindow(hd, hd_supported);
        EnableWindow(aa, post_supported || msaa_supported);
        EnableWindow(sharpness, post_supported);
        EnableWindow(bloom, post_supported);
        EnableWindow(fsr, fsr_supported);
        control(dialog,L"BUTTON",L"Texture Upscaler",BS_PUSHBUTTON|WS_TABSTOP,ID_UPSCALER,10,340,96,16);
        control(dialog,L"BUTTON",sh_language(L"Gr\x00e1" L"ficos avanzados",L"Advanced graphics"),
                BS_PUSHBUTTON|WS_TABSTOP,ID_ADVANCED,110,340,106,16);
        control(dialog,L"STATIC",sh_language(L"Reinici\x00e1 para aplicar la resoluci\x00f3n interna y los ajustes de texturas.",L"Restart to apply internal resolution and texture settings."),0,0,10,363,244,12);
        settings_buttons(dialog,137,383);
        refresh_dialog(dialog);
        if (mode) {
            SetFocus(mode);
            return FALSE;
        }
        return TRUE;
    }
    if (msg == WM_CLOSE) {
        EndDialog(dialog, IDCANCEL);
        return TRUE;
    }
    if (msg != WM_COMMAND) return FALSE;
    switch (LOWORD(wparam)) {
    case ID_ADVANCED: {
        VideoOptions *v = (VideoOptions *)GetWindowLongPtrW(dialog, DWLP_USER);
        owned_settings_dialog(dialog, 263, 164, advanced_proc, v);
        return TRUE;
    }
    case ID_UPSCALER: {
        VideoOptions *v = (VideoOptions *)GetWindowLongPtrW(dialog, DWLP_USER);
        if (owned_settings_dialog(dialog, 263, 115, texture_pack_proc, v) == IDOK && v->pack_scale)
            SendDlgItemMessageW(dialog, ID_HD_TEXTURES, CB_SETCURSEL, 1, 0);
        return TRUE;
    }
    case ID_MODE:
    case ID_SHADOWS:
        refresh_dialog(dialog);
        return TRUE;
    case IDOK: {
        VideoOptions *v = (VideoOptions *)GetWindowLongPtrW(dialog, DWLP_USER);
        *v = (VideoOptions){
            (unsigned)SendDlgItemMessageW(dialog, ID_MODE, CB_GETCURSEL, 0, 0),
            (unsigned)SendDlgItemMessageW(dialog, ID_OUTPUT, CB_GETCURSEL, 0, 0),
            (unsigned)SendDlgItemMessageW(dialog, ID_RENDER, CB_GETCURSEL, 0, 0),
            (unsigned)SendDlgItemMessageW(dialog, ID_FPS, CB_GETCURSEL, 0, 0),
            (unsigned)SendDlgItemMessageW(dialog, ID_FILTER, CB_GETCURSEL, 0, 0),
            (unsigned)SendDlgItemMessageW(dialog, ID_AA, CB_GETCURSEL, 0, 0),
            (unsigned)SendDlgItemMessageW(dialog, ID_SHARP, CB_GETCURSEL, 0, 0),
            (unsigned)SendDlgItemMessageW(dialog, ID_TEXTURES, CB_GETCURSEL, 0, 0),
            (unsigned)SendDlgItemMessageW(dialog, ID_SHADOWS, CB_GETCURSEL, 0, 0),
            (unsigned)SendDlgItemMessageW(dialog, ID_TAPE_GRAIN, CB_GETCURSEL, 0, 0),
            (unsigned)SendDlgItemMessageW(dialog, ID_SOFT_SHADOWS, CB_GETCURSEL, 0, 0),
            (unsigned)SendDlgItemMessageW(dialog, ID_HD_TEXTURES, CB_GETCURSEL, 0, 0),
            (unsigned)SendDlgItemMessageW(dialog, ID_TORCH_POSE, CB_GETCURSEL, 0, 0),
            (unsigned)SendDlgItemMessageW(dialog, ID_GROUND_SNOW, CB_GETCURSEL, 0, 0),
            v->pack_scale, v->texture_dump,
            (unsigned)SendDlgItemMessageW(dialog, ID_VSYNC, CB_GETCURSEL, 0, 0),
            (unsigned)SendDlgItemMessageW(dialog, ID_BLOOM, CB_GETCURSEL, 0, 0),
            (unsigned)SendDlgItemMessageW(dialog, ID_ANISO, CB_GETCURSEL, 0, 0),
            (unsigned)SendDlgItemMessageW(dialog, ID_FSR, CB_GETCURSEL, 0, 0),
            v->hdr, v->fov, v->ultrawide, v->ao, v->lod,
        };
        EndDialog(dialog, valid(*v) ? IDOK : IDCANCEL);
        return TRUE;
    }
    case IDCANCEL:
        EndDialog(dialog, IDCANCEL);
        return TRUE;
    default:
        return FALSE;
    }
}

void sh_video_options_init(SDL_Window *window) {
    game_window = window;
    sh_controls_load();
    config_path = getenv("SH_VIDEO_CONFIG");
    if (!config_path || !*config_path) config_path = "video.ini";
    current = load_options();
    active_render = current.render;
    active_textures = current.textures;
    active_pack_scale = current.pack_scale;
    active_aniso = current.aniso;
    sh_pack_configure(current.pack_scale, current.texture_dump != 0);
    if (SDL_GetWindowFlags(window) & SDL_WINDOW_HIDDEN) {
        const Resolution *size = &output_sizes[current.output];
        SDL_SetWindowSize(window, size->width, size->height);
        return;
    }
    game_hwnd = SDL_GetPointerProperty(SDL_GetWindowProperties(window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, NULL);
    if (game_hwnd) {
        previous_proc = (WNDPROC)SetWindowLongPtrW(game_hwnd, GWLP_WNDPROC, (LONG_PTR)window_proc);
        if (previous_proc) {
            options_bar = CreateMenu();
            options_menu = CreatePopupMenu();
            AppendMenuW(options_menu, MF_STRING, ID_VIDEO_MENU, L"");
            AppendMenuW(options_menu, MF_STRING, ID_CONTROLS_MENU, L"");
            AppendMenuW(options_menu, MF_STRING, ID_LANGUAGE_MENU, L"");
            AppendMenuW(options_bar, MF_POPUP, (UINT_PTR)options_menu, L"");
            update_menu_labels();
        }
    }
    if (!apply_display(current)) {
        fprintf(stderr,"video: saved display mode is unavailable, using windowed mode\n");
        current.mode = WINDOWED;
        current.output = defaults.output;
        apply_display(current);
    }
}

bool sh_video_options_poll(void) {
    if (!open_requested || !game_hwnd) return false;
    unsigned command = open_requested;
    open_requested = 0;
    SDL_SetWindowRelativeMouseMode(game_window, false);
    SDL_ShowCursor();
    /* SDL minimizes an exclusive window on focus loss. Release exclusive
     * ownership before Windows transfers focus to the owned modal dialog. */
    bool suspended = current.mode == EXCLUSIVE &&
                     (SDL_GetWindowFlags(game_window) & SDL_WINDOW_FULLSCREEN);
    if (suspended && !leave_fullscreen()) {
        fprintf(stderr, "video: could not suspend exclusive fullscreen for settings (%s)\n", SDL_GetError());
        restore_display();
        return true;
    }
    if (command != ID_VIDEO_MENU) {
        edit_controls(command);
        if (suspended) restore_display();
        return true;
    }
    VideoOptions edited = current;
    INT_PTR result = settings_dialog(263, 408, options_proc, &edited);
    if (result == -1) fprintf(stderr, "video: could not open settings dialog (%lu)\n", GetLastError());
    if (result != IDOK) {
        if (suspended) restore_display();
        return true;
    }

    bool display_changed = edited.mode != current.mode || edited.output != current.output;
    bool apply_mode = display_changed || suspended;
    const wchar_t *error = NULL;
    if (apply_mode && !apply_display(edited)) {
        error = sh_language(L"El monitor no admite ese modo de pantalla.",L"The monitor does not support this display mode.");
    } else if (!save_options(edited)) {
        error = sh_language(L"No se pudo guardar la configuraci\x00f3n de video.",L"Could not save the video settings.");
    }
    if (error) {
        if (apply_mode && edited.mode == EXCLUSIVE) leave_fullscreen();
        MessageBoxW(game_hwnd, error, L"Video (PC)", MB_OK|MB_ICONWARNING);
        if (apply_mode) restore_display();
        return true;
    }
    current = edited;
    sh_pack_configure(current.pack_scale, current.texture_dump != 0);
    fprintf(stderr,"video: mode=%u output=%ux%u render=%ux%u (next boot) fps=%u filter=%u aa=%u sharpness=%u textures=%u shadows=%u tape_grain=%u soft_shadows=%u hd_textures=%u\n",
            current.mode, output_sizes[current.output].width, output_sizes[current.output].height,
            render_sizes[current.render].width, render_sizes[current.render].height,
            fps_limits[current.fps], current.filter, current.antialias, current.sharpness,
            current.textures, current.shadows, current.tape_grain, current.soft_shadows, current.hd_textures);
    return true;
}

void sh_video_options_shutdown(void) {
    sh_pack_shutdown();
    if (previous_proc) SetWindowLongPtrW(game_hwnd, GWLP_WNDPROC, (LONG_PTR)previous_proc);
    if (options_bar) {
        SetMenu(game_hwnd, NULL);
        DestroyMenu(options_bar);
    }
    game_hwnd = NULL;
    game_window = NULL;
    previous_proc = NULL;
    options_bar = NULL;
    options_menu = NULL;
    open_requested = 0;
    post_supported = false;
    fsr_supported = false;
    hdr_supported = false;
    msaa_supported = false;
    ao_supported = false;
    hd_supported = false;
}

void sh_video_render_size(uint32_t *width, uint32_t *height) {
    *width = render_sizes[active_render].width;
    *height = render_sizes[active_render].height;
}

unsigned sh_video_fps_limit(void) { return fps_limits[current.fps]; }
bool sh_video_nearest(void) { return current.filter != 0; }
void sh_video_post_supported(bool supported) { post_supported = supported; }
void sh_video_fsr_supported(bool supported) { fsr_supported = supported; }
void sh_video_hdr_supported(bool supported) { hdr_supported = supported; }
bool sh_video_hdr(void) { return current.hdr != 0; }
unsigned sh_video_ao(void) { return ao_supported ? current.ao : 0; }
void sh_video_ao_supported(bool supported) { ao_supported = supported; }
unsigned sh_video_lod(void) { return current.lod; }
unsigned sh_video_fov(void) { return current.fov; }
bool sh_video_ultrawide(void) { return current.ultrawide != 0; }
void sh_video_msaa_supported(bool supported) { msaa_supported = supported; }
unsigned sh_video_antialias(void) {
    return current.antialias == SH_AA_MSAA ? (msaa_supported ? SH_AA_MSAA : SH_AA_OFF)
                                          : (post_supported ? current.antialias : SH_AA_OFF);
}
unsigned sh_video_vsync(void) { return current.vsync; }
bool sh_video_bloom(void) { return post_supported && current.bloom; }
bool sh_video_fsr(void) { return fsr_supported && current.fsr; }
unsigned sh_video_anisotropy(void) { return aniso_values[active_aniso]; }
unsigned sh_video_pack_scale(void) { return active_pack_scale; }
bool sh_video_texture_dump(void) { return current.texture_dump != 0; }
unsigned sh_video_sharpness(void) { return post_supported ? current.sharpness : 0; }
unsigned sh_video_texture_quality(void) { return active_textures; }
bool sh_video_shadows(void) { return current.shadows != 0; }
bool sh_video_soft_shadows(void) { return current.soft_shadows != 0; }
bool sh_video_tape_grain(void) { return current.tape_grain != 0; }
bool sh_video_torch_pose(void) { return current.torch_pose != 0; }
bool sh_video_ground_snow(void) { return current.ground_snow != 0; }
void sh_video_hd_supported(bool supported) { hd_supported = supported; }
bool sh_video_hd_textures(void) { return hd_supported && current.hd_textures != 0; }

bool sh_video_frame_due(uint64_t now, unsigned fps, uint64_t *deadline) {
    const uint64_t period = 1000000000u / fps;
    /* Allow sub-ms scheduler jitter without dropping an entire guest frame. */
    if (*deadline && now + 1000000u < *deadline) return false;
    if (!*deadline || now >= *deadline + period)
        *deadline = now + period;
    else
        *deadline += period;
    return true;
}
