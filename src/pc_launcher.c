/* Double-click entry point for a locally recompiled game folder. */
#include <windows.h>
#include <stdio.h>
#include <wchar.h>

#include "launcher_config.h"

enum { PATH_CAPACITY = 32768 };

static int fail(const wchar_t *message) {
    MessageBoxW(NULL, message, L"Silent Hill Shattered Memories", MB_OK | MB_ICONERROR);
    return 1;
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previous, PWSTR arguments, int show) {
    (void)instance;
    (void)previous;
    (void)arguments;
    (void)show;
    wchar_t root[PATH_CAPACITY], runtime[PATH_CAPACITY], game[PATH_CAPACITY];
    wchar_t executable[PATH_CAPACITY], path[PATH_CAPACITY], command[PATH_CAPACITY];
    DWORD length = GetModuleFileNameW(NULL, root, PATH_CAPACITY);
    if (!length || length >= PATH_CAPACITY || !wcsrchr(root, L'\\'))
        return fail(L"Could not locate the game folder.");
    *wcsrchr(root, L'\\') = 0;
    if (wcslen(root) + 128 >= PATH_CAPACITY)
        return fail(L"The game folder path is too long.");
    swprintf(runtime, PATH_CAPACITY, L"%ls\\runtime", root);
    swprintf(game, PATH_CAPACITY, L"%ls\\game", root);
    swprintf(executable, PATH_CAPACITY, L"%ls\\shattered.exe", runtime);
    if (GetFileAttributesW(executable) == INVALID_FILE_ATTRIBUTES)
        return fail(L"runtime\\shattered.exe is missing. Keep the generated game folder together.");
    swprintf(path, PATH_CAPACITY, L"%ls\\PSP_GAME\\PARAM.SFO", game);
    if (GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES)
        return fail(L"The local game dump is missing from the game folder.");
    if (!SetCurrentDirectoryW(runtime))
        return fail(L"Could not open the runtime folder.");

    SetEnvironmentVariableW(L"PSP_DISC_ROOT", game);
    const struct { const wchar_t *name, *relative; } locations[] = {
        {L"SR_FSDIR", L"saves"}, {L"SR_MEMSTICK", L"memstick"},
        {L"SH_FRAMELOG", L"run-frames.csv"}, {L"SH_VIDEO_CONFIG", L"video.ini"},
        {L"SH_CONTROLS_CONFIG", L"controls.ini"}, {L"SR_FONTDIR", L"font"},
        {L"PSP_VFPU_TABLES", L"assets\\vfpu"}, {L"SH_TEXTURE_PACK_ROOT", L"texture_packs"},
    };
    for (unsigned i = 0; i < sizeof(locations) / sizeof(locations[0]); ++i) {
        swprintf(path, PATH_CAPACITY, L"%ls\\%ls", runtime, locations[i].relative);
        SetEnvironmentVariableW(locations[i].name, path);
    }
    SetEnvironmentVariableW(L"SR_GPU_GE", L"1");
    SetEnvironmentVariableW(L"SR_NOINPUT", L"1");
    const wchar_t *clear[] = {
        L"SH_HD_CATALOG", L"SH_HD_TEXTURES", L"SH_HD_RESTORED", L"SH_HD_MOVIES",
        L"SR_PERMISSIVE", L"SR_DISPATCH_PERMISSIVE", L"SR_PADSCRIPT", L"SR_FBDUMP",
        L"SR_FBSNAP", L"SR_WINDOW_HIDDEN", L"SR_NOAUDIO", L"SR_NOVBPACE",
    };
    for (unsigned i = 0; i < sizeof(clear) / sizeof(clear[0]); ++i)
        SetEnvironmentVariableW(clear[i], NULL);

    CopyFileW(L"runtime.log", L"runtime-previous.log", FALSE);
    SECURITY_ATTRIBUTES security = {sizeof(security), NULL, TRUE};
    HANDLE output = CreateFileW(L"runtime-out.log", GENERIC_WRITE, FILE_SHARE_READ,
                                &security, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    HANDLE errors = CreateFileW(L"runtime.log", GENERIC_WRITE, FILE_SHARE_READ,
                                &security, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    HANDLE input = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                               &security, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (output == INVALID_HANDLE_VALUE || errors == INVALID_HANDLE_VALUE || input == INVALID_HANDLE_VALUE) {
        if (output != INVALID_HANDLE_VALUE) CloseHandle(output);
        if (errors != INVALID_HANDLE_VALUE) CloseHandle(errors);
        if (input != INVALID_HANDLE_VALUE) CloseHandle(input);
        return fail(L"Cannot write game logs. Move the game folder to a writable location.");
    }
    swprintf(command, PATH_CAPACITY,
             L"\"%ls\" --image shattered_image.bin %ls %ls boot.init none --gui",
             executable, SH_LAUNCH_BASE, SH_LAUNCH_ENTRY);
    STARTUPINFOW startup = {0};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = input;
    startup.hStdOutput = output;
    startup.hStdError = errors;
    PROCESS_INFORMATION process = {0};
    BOOL started = CreateProcessW(executable, command, NULL, NULL, TRUE, CREATE_NO_WINDOW,
                                  NULL, runtime, &startup, &process);
    DWORD launch_error = GetLastError();
    CloseHandle(input);
    CloseHandle(output);
    CloseHandle(errors);
    if (!started) {
        swprintf(path, PATH_CAPACITY,
                 L"The game could not start (Windows error %lu). Check that the runtime DLLs are present.",
                 launch_error);
        return fail(path);
    }
    CloseHandle(process.hThread);
    WaitForSingleObject(process.hProcess, INFINITE);
    DWORD exit_code = 1;
    GetExitCodeProcess(process.hProcess, &exit_code);
    CloseHandle(process.hProcess);
    FILE *status = _wfopen(L"runtime-exit.txt", L"w");
    if (status) {
        fprintf(status, "Exit code: %lu\n", exit_code);
        fclose(status);
    }
    if (exit_code) {
        swprintf(path, PATH_CAPACITY, L"The game stopped with code %lu. Details are in\n%ls\\runtime.log",
                 exit_code, runtime);
        return fail(path);
    }
    return 0;
}
