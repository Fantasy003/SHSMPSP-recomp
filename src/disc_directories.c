/* Extracted UMD directory enumeration and synthetic sector extents.
 * GPL-2.0-or-later. No original disc files are changed. */
#include "recomp.h"
#include "iso.h"
#include <windows.h>
#include <stdio.h>
#include <string.h>
extern int iso_host_path(const char *,char *,unsigned);

typedef struct { HANDLE handle; WIN32_FIND_DATAA data; int used, first; char guest[256]; } Directory;
static Directory dirs[16];
static void guest_string(uint32_t address,char *out,unsigned size) {
    unsigned i=0;
    for (; i+1<size; ++i) { out[i]=(char)MEM_R8(address+i); if (!out[i]) break; }
    out[i]=0;
}
static Directory *find_dir(uint32_t fd) {
    unsigned index=fd-0x60000000u;
    return index<16 && dirs[index].used ? &dirs[index] : NULL;
}
static uint32_t open_dir(CpuState *s) {
    char guest[256],host[1024],pattern[1100];
    guest_string(s->r[4],guest,sizeof(guest));
    if (iso_host_path(guest,host,sizeof(host))) return 0x80010002u;
    DWORD attributes=GetFileAttributesA(host);
    if (attributes==INVALID_FILE_ATTRIBUTES || !(attributes&FILE_ATTRIBUTE_DIRECTORY)) return 0x80010002u;
    for (unsigned i=0;i<16;++i) if (!dirs[i].used) {
        Directory *d=&dirs[i]; memset(d,0,sizeof(*d));
        snprintf(pattern,sizeof(pattern),"%s/*",host);
        d->handle=FindFirstFileA(pattern,&d->data);
        d->first=d->handle!=INVALID_HANDLE_VALUE;
        d->used=1; strcpy(d->guest,guest);
        return 0x60000000u+i;
    }
    return 0x80010018u;
}
static uint32_t read_dir(CpuState *s) {
    Directory *d=find_dir(s->r[4]); uint32_t out=s->r[5];
    if (!d) return 0x80010009u;
    if (!out || !sr_inrange(out) || !sr_inrange(out+0x15f)) return 0x800200d3u;
    for (;;) {
        if (!d->first && (d->handle==INVALID_HANDLE_VALUE || !FindNextFileA(d->handle,&d->data))) return 0;
        d->first=0;
        const char *name=d->data.cFileName;
        if (!strcmp(name,".") || !strcmp(name,"..")) continue;
        for (unsigned j=0;j<0x158;++j) MEM_W8(out+j,0);
        int directory=(d->data.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)!=0;
        MEM_W32(out,directory ? 0x116du : 0x2124u);
        MEM_W32(out+4,directory ? 0x10u : 0x20u);
        MEM_W32(out+8,d->data.nFileSizeLow); MEM_W32(out+12,d->data.nFileSizeHigh);
        for (unsigned j=0;name[j] && j<255;++j) MEM_W8(out+0x58+j,(uint8_t)name[j]);
        if (!directory) {
            char path[600]; uint32_t lba,size;
            snprintf(path,sizeof(path),"%s/%s",d->guest,name);
            if (iso_lookup(path,&lba,&size)) return 0x80010002u;
            MEM_W32(out+0x40,lba);
        }
        return 1;
    }
}
static uint32_t close_dir(CpuState *s) {
    Directory *d=find_dir(s->r[4]); if (!d) return 0x80010009u;
    if (d->handle!=INVALID_HANDLE_VALUE) FindClose(d->handle);
    memset(d,0,sizeof(*d)); return 0;
}
void sh_directories_register(void) {
    sr_hle_register(0xb29ddf9c,"sceIoDopen",open_dir);
    sr_hle_register(0xe3eb004c,"sceIoDread",read_dir);
    sr_hle_register(0xeb092469,"sceIoDclose",close_dir);
}
