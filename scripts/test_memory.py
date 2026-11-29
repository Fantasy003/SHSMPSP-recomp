"""Run the game's actual texture swizzler against PSP scratchpad memory."""
from pathlib import Path
import re
import subprocess
root=Path(__file__).resolve().parents[1];out=root/'build/tests';out.mkdir(parents=True,exist_ok=True)
source=(root/'build/shattered/shattered_recomp.c').read_text()
start=source.index('void f_08a119ac(CpuState *s) {');end=source.index('\nvoid ',start+1)
function=source[start:end]
fixture=r'''
#include "recomp.h"
#include <stdio.h>
#include <string.h>
#undef SR_YIELD
#define SR_YIELD(s) ((void)0)
#define sr_begin(...) ((void)0)
#define sr_end(...) ((void)0)
static void f_08985368(CpuState *s) {
    memmove(SR_HOST(s->r[4]),SR_HOST(s->r[5]),s->r[6]);
}
'''+function+r'''
int main(void) {
    sr_mem_init();
    MEM_W32(0x10000,0x12345678);MEM_W8(0x13fff,0xab);
    if(MEM_R32(0x40010000)!=0x12345678 || MEM_R8(0x80013fff)!=0xab || sr_inrange(0x14000))return 1;
    for(int y=0;y<256;++y)for(int x=0;x<128;++x)MEM_W8(0x08810000+y*128+x,(x*7+y*11)&255);
    CpuState s={0};s.r[29]=0x08900000;s.r[4]=128;s.r[5]=256;s.r[6]=0x08810000;
    f_08a119ac(&s);
    for(int y=0;y<256;++y)for(int x=0;x<128;++x) {
        int at=((y/8)*8+x/16)*128+(y%8)*16+x%16;
        if(MEM_R8(0x08810000+at)!=((x*7+y*11)&255)) {
            fprintf(stderr,"Scratchpad swizzle mismatch x=%d y=%d\n",x,y);return 2;
        }
    }
    puts("Scratchpad aliases and actual game font swizzler: OK");return 0;
}
'''
(out/'memory.c').write_text(fixture)
rt=root/'tools/psp-recompilation-project/src/rt'
subprocess.run([str(root/'tools/w64devkit/bin/gcc.exe'),'-std=gnu11','-O2','-ffunction-sections','-fdata-sections','-I'+str(rt),
    str(out/'memory.c'),str(rt/'recomp.c'),'-Wl,--gc-sections','-o',str(out/'memory.exe')],check=True)
subprocess.run([str(out/'memory.exe')],check=True,timeout=10)
