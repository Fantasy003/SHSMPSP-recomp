#define _CRT_SECURE_NO_WARNINGS
#include "texture_pack.h"
#include "hd_textures.h"

#include <SDL3/SDL.h>
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { MAX_QUEUE_BYTES = 16 * 1024 * 1024 };
typedef struct Dump {
    struct Dump *next;
    unsigned width, height;
    uint8_t digest[32];
    uint32_t pixels[];
} Dump;

static SDL_Mutex *lock;
static SDL_Condition *ready;
static SDL_Thread *thread;
static Dump *head, *tail;
static size_t queued_bytes;
static unsigned scale_requested, dumped_count, built_count, error_count;
static bool stop, scan, working;

static const char *root_path(void) {
    const char *path = getenv("SH_TEXTURE_PACK_ROOT");
    return path && *path ? path : "texture_packs";
}

static bool folder(unsigned scale, char path[MAX_PATH]) {
    int size = scale ? snprintf(path, MAX_PATH, "%s/%ux", root_path(), scale)
                     : snprintf(path, MAX_PATH, "%s/dump", root_path());
    return size >= 0 && size < MAX_PATH;
}

static bool texture_path(unsigned scale, const uint8_t digest[32], char path[MAX_PATH]) {
    char directory[MAX_PATH], name[65];
    static const char digits[] = "0123456789abcdef";
    if (!folder(scale, directory)) return false;
    for (unsigned i = 0; i < 32; i++) {
        name[i*2] = digits[digest[i] >> 4];
        name[i*2+1] = digits[digest[i] & 15];
    }
    name[64] = 0;
    int size = snprintf(path, MAX_PATH, "%s/%s.dds", directory, name);
    return size >= 0 && size < MAX_PATH;
}

static bool make_folder(const char *path) {
    if (CreateDirectoryA(path, NULL)) return true;
    DWORD attributes = GetFileAttributesA(path);
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY);
}

static bool prepare(unsigned scale) {
    char path[MAX_PATH];
    return folder(scale, path) && make_folder(root_path()) && make_folder(path);
}

static void dds_header(uint32_t header[32], unsigned width, unsigned height) {
    const uint32_t template[32] = {
        0x20534444,124,0x100f,height,width,width*4,0,0,0,0,0,0,0,0,0,0,0,0,0,
        32,0x41,0,32,0xff,0xff00,0xff0000,0xff000000,0x1000
    };
    memcpy(header, template, sizeof(template));
}

static FILE *open_dds(const char *path, unsigned *width, unsigned *height) {
    FILE *file = fopen(path, "rb");
    if (!file) return NULL;
    uint32_t header[32], expected[32];
    if (fread(header, sizeof(header), 1, file) == 1 && header[4] && header[3] &&
        header[4] <= 2048 && header[3] <= 2048) {
        dds_header(expected, header[4], header[3]);
        long end = (long)(sizeof(header) + (size_t)header[4]*header[3]*4);
        if (!memcmp(expected, header, sizeof(header)) && fseek(file, 0, SEEK_END) == 0 &&
            ftell(file) == end && fseek(file, sizeof(header), SEEK_SET) == 0) {
            *width = header[4]; *height = header[3];
            return file;
        }
    }
    fclose(file);
    return NULL;
}

static bool save_dds(const char *path, unsigned width, unsigned height, const uint32_t *pixels) {
    char temporary[MAX_PATH];
    int size = snprintf(temporary, sizeof(temporary), "%s.%lu.tmp", path, GetCurrentProcessId());
    if (size < 0 || size >= MAX_PATH) return false;
    FILE *file = fopen(temporary, "wb");
    if (!file) return false;
    uint32_t header[32];
    dds_header(header, width, height);
    size_t count = (size_t)width * height;
    bool written = fwrite(header, sizeof(header), 1, file) == 1 &&
                   fwrite(pixels, sizeof(*pixels), count, file) == count;
    bool closed = fclose(file) == 0;
    if (written && closed && MoveFileExA(temporary, path, MOVEFILE_REPLACE_EXISTING)) return true;
    DeleteFileA(temporary);
    return false;
}

bool sh_pack_contains(unsigned scale, const uint8_t digest[32], unsigned width, unsigned height) {
    char path[MAX_PATH];
    if (!texture_path(scale, digest, path)) return false;
    unsigned w, h;
    FILE *file = open_dds(path, &w, &h);
    if (!file) return false;
    fclose(file);
    return w == width && h == height;
}

bool sh_pack_read(unsigned scale, const uint8_t digest[32], unsigned width, unsigned height, void *pixels) {
    char path[MAX_PATH];
    unsigned w, h;
    FILE *file = texture_path(scale, digest, path) ? open_dds(path, &w, &h) : NULL;
    if (!file) return false;
    size_t count = (size_t)width * height;
    bool ok = w == width && h == height && fread(pixels, 4, count, file) == count;
    fclose(file);
    return ok;
}

static void report(unsigned dumped, unsigned built, unsigned errors) {
    SDL_LockMutex(lock);
    dumped_count += dumped; built_count += built; error_count += errors;
    SDL_UnlockMutex(lock);
}

static void build_texture(unsigned scale, const uint8_t digest[32], unsigned w, unsigned h, const uint32_t *pixels) {
    if (!scale || sh_pack_contains(scale, digest, w*scale, h*scale)) return;
    char path[MAX_PATH];
    uint32_t *output = malloc((size_t)w * h * scale * scale * 4);
    bool ok = output && texture_path(scale, digest, path) &&
              sh_hd_scale(pixels, w, h, scale, true, true, output) &&
              save_dds(path, w*scale, h*scale, output);
    free(output);
    report(0, ok, !ok);
}

static void build_dump(unsigned scale, const char *directory, const char *name) {
    if (strlen(name) != 68 || strcmp(name+64, ".dds") || strspn(name, "0123456789abcdef") != 64) return;
    char path[MAX_PATH];
    int size = snprintf(path, sizeof(path), "%s/%s", directory, name);
    if (size < 0 || size >= MAX_PATH) return;
    unsigned w, h;
    FILE *file = open_dds(path, &w, &h);
    if (!file) return;
    uint8_t digest[32];
    for (unsigned i = 0; i < 32; i++) {
        char hex[] = {name[i*2], name[i*2+1], 0};
        digest[i] = (uint8_t)strtoul(hex, NULL, 16);
    }
    uint32_t *pixels = NULL;
    if (w <= 512 && h <= 512 && !sh_pack_contains(scale, digest, w*scale, h*scale)) {
        size_t count = (size_t)w*h;
        pixels = malloc(count*4);
        if (!pixels || fread(pixels, 4, count, file) != count) {
            free(pixels); pixels = NULL;
            report(0, 0, 1);
        }
    }
    fclose(file);
    if (pixels) {
        build_texture(scale, digest, w, h, pixels);
        free(pixels);
    }
}

static void build_existing(unsigned scale) {
    if (!scale) return;
    char directory[MAX_PATH], wildcard[MAX_PATH];
    if (!folder(0, directory) || !prepare(scale)) { report(0, 0, 1); return; }
    int size = snprintf(wildcard, sizeof(wildcard), "%s/*.dds", directory);
    if (size < 0 || size >= MAX_PATH) return;
    WIN32_FIND_DATAA data;
    HANDLE files = FindFirstFileA(wildcard, &data);
    if (files == INVALID_HANDLE_VALUE) return;
    do {
        SDL_LockMutex(lock);
        bool cancelled = stop || scale != scale_requested;
        SDL_UnlockMutex(lock);
        if (cancelled) break;
        if (!(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) build_dump(scale, directory, data.cFileName);
    } while (FindNextFileA(files, &data));
    FindClose(files);
}

static int SDLCALL run_worker(void *unused) {
    (void)unused;
    for (;;) {
        SDL_LockMutex(lock);
        working = false;
        while (!stop && !scan && !head) SDL_WaitCondition(ready, lock);
        if (stop) { SDL_UnlockMutex(lock); return 0; }
        bool existing = scan;
        scan = false;
        unsigned scale = scale_requested;
        Dump *job = existing ? NULL : head;
        if (job) {
            head = job->next;
            if (!head) tail = NULL;
            queued_bytes -= sizeof(*job) + (size_t)job->width*job->height*4;
        }
        working = true;
        SDL_UnlockMutex(lock);
        if (existing) { build_existing(scale); continue; }
        char path[MAX_PATH];
        if (!sh_pack_contains(0, job->digest, job->width, job->height)) {
            bool ok = prepare(0) && texture_path(0, job->digest, path) &&
                      save_dds(path, job->width, job->height, job->pixels);
            report(ok, 0, !ok);
        }
        if (scale) {
            if (prepare(scale)) build_texture(scale, job->digest, job->width, job->height, job->pixels);
            else report(0, 0, 1);
        }
        free(job);
    }
}

void sh_pack_configure(unsigned scale, bool dump) {
    if (!thread && !scale && !dump) return;
    if (!thread) {
        lock = SDL_CreateMutex();
        ready = SDL_CreateCondition();
        if (lock && ready) thread = SDL_CreateThread(run_worker, "Texture Upscaler", NULL);
        if (!thread) {
            sh_pack_shutdown();
            error_count = 1;
            return;
        }
    }
    SDL_LockMutex(lock);
    scan |= scale != scale_requested;
    scale_requested = scale;
    SDL_SignalCondition(ready);
    SDL_UnlockMutex(lock);
}

bool sh_pack_dump(unsigned w, unsigned h, const uint32_t *pixels, const uint8_t digest[32]) {
    if (!thread || w < 8 || h < 8 || w > 512 || h > 512) return true;
    size_t bytes = (size_t)w*h*4;
    SDL_LockMutex(lock);
    if (queued_bytes + sizeof(Dump) + bytes > MAX_QUEUE_BYTES) { SDL_UnlockMutex(lock); return false; }
    Dump *job = malloc(sizeof(*job) + bytes);
    if (!job) { SDL_UnlockMutex(lock); return false; }
    job->next = NULL; job->width = w; job->height = h;
    memcpy(job->digest, digest, 32);
    memcpy(job->pixels, pixels, bytes);
    if (tail) tail->next = job; else head = job;
    tail = job;
    queued_bytes += sizeof(*job) + bytes;
    SDL_SignalCondition(ready);
    SDL_UnlockMutex(lock);
    return true;
}

void sh_pack_status(unsigned *dumped, unsigned *built, unsigned *errors, bool *busy) {
    if (lock) SDL_LockMutex(lock);
    *dumped = dumped_count; *built = built_count; *errors = error_count;
    *busy = working || scan || head;
    if (lock) SDL_UnlockMutex(lock);
}

void sh_pack_shutdown(void) {
    if (thread) {
        SDL_LockMutex(lock);
        stop = true;
        SDL_SignalCondition(ready);
        SDL_UnlockMutex(lock);
        SDL_WaitThread(thread, NULL);
    }
    while (head) { Dump *job = head; head = head->next; free(job); }
    if (ready) SDL_DestroyCondition(ready);
    if (lock) SDL_DestroyMutex(lock);
    lock = NULL; ready = NULL; thread = NULL; tail = NULL;
    queued_bytes = 0; scale_requested = dumped_count = built_count = error_count = 0;
    stop = scan = working = false;
}
