/* PSP Memory Stick device queries. GPL-2.0-or-later.
 * Command layouts checked against PPSSPP Core/HLE/sceIo.cpp. */
#include "recomp.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
static uint32_t callbacks[2][32],fat_state=1;
static int valid_word(uint32_t a) { return a && !(a&3) && sr_inrange(a) && sr_inrange(a+3); }
static uint32_t devctl(CpuState *s) {
    char device[32];unsigned i=0;
    for(;i<sizeof(device)-1;++i) { device[i]=(char)MEM_R8(s->r[4]+i);if(!device[i])break; }
    device[sizeof(device)-1]=0;
    uint32_t cmd=s->r[5],arg=s->r[6],arglen=s->r[7];
    uint32_t out=MEM_R32(s->r[29]+16),outlen=MEM_R32(s->r[29]+20);
    if(getenv("SR_IOLOG"))fprintf(stderr,"memstick devctl '%s' cmd=%08x arg=%08x/%u out=%08x/%u\n",device,cmd,arg,arglen,out,outlen);
    int fat=!strcmp(device,"fatms0:");
    if(!fat && strcmp(device,"mscmhc0:") && strcmp(device,"ms0:") && strcmp(device,"memstick:"))return 0x8001b000u;
    switch(cmd) {
    case 0x02025801: case 0x02025806: case 0x02425824:
        if(!valid_word(out) || outlen<4)return 0x80220081u;
        MEM_W32(out,cmd==0x02025801?4:cmd==0x02025806?1:0);return 0;
    case 0x02425823:
        if(!valid_word(out))return 0x80010016u;
        MEM_W32(out,fat_state);return 0;
    case 0x02415823:
        if(!valid_word(arg) || arglen!=4)return 0x80220081u;
        fat_state=MEM_R32(arg);return 0;
    case 0x02425818: {
        if(!valid_word(arg) || arglen<4)return 0x80220081u;
        uint32_t p=MEM_R32(arg);
        if(!valid_word(p) || !sr_inrange(p+19))return 0x80220081u;
        MEM_W32(p,0x4000);MEM_W32(p+4,0x4000);MEM_W32(p+8,0x4000);
        MEM_W32(p+12,512);MEM_W32(p+16,64);return 0;
    }
    case 0x02015804: case 0x02415821: {
        if(!valid_word(arg) || arglen<4)return 0x80220081u;
        uint32_t uid=MEM_R32(arg);int slot=-1;
        for(int j=0;j<32;++j)if(!callbacks[fat][j]) { slot=j;break; }
        if(slot<0)return 0x80010016u;
        CpuState notify=*s;notify.r[4]=uid;notify.r[5]=fat?fat_state:1;
        sr_syscall(&notify,0xc11ba8c4);
        if(notify.r[2])return 0x80010016u;
        callbacks[fat][slot]=uid;return 0;
    }
    case 0x02015805: case 0x02415822:
        if(!valid_word(arg) || arglen<4)return 0x80220081u;
        for(int j=0;j<32;++j)if(callbacks[fat][j]==MEM_R32(arg)) { callbacks[fat][j]=0;return 0; }
        return 0x80010016u;
    case 0x0240d81e: return 0; /* Invalidate directory metadata cache: no host cache. */
    default:return 0x8001b000u;
    }
}
void sh_memstick_register(void) { sr_hle_register(0x54f5fb11,"sceIoDevctl",devctl); }
