"""Execute a regression fixture for standalone entries in branch delay slots."""
from pathlib import Path
import importlib.util
import os
import struct
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'tools/psp-recompilation-project/tools'))
import codegen

class Fixture:
    words = {0x1000: 0x14200005,  # bne r1,zero,0x1018
             0x1004: 0x24420001,  # addiu r2,r2,1 (also entry)
             0x1008: 0x24210001,  # addiu r1,r1,1
             0x100c: 0x1000fffc,  # b 0x1000
             0x1010: 0,
             0x1018: 0x03e00008, 0x101c: 0}
    def read_at_vaddr(self, address, size):
        return struct.pack('<I', self.words.get(address, 0))

class DelayEntryTest(unittest.TestCase):
    def test_vfpu_branches_and_likely_delay_slots(self):
        bodies=[]; checks=[]
        for cc in (0,4,5):
            for likely in (0,1):
                for tf in (0,1):
                    instruction=0x49000000|((cc*4+likely*2+tf)<<16)|4
                    fixture=Fixture()
                    fixture.words={0x1000:instruction,0x1004:0x24420001,
                                   0x1008:0x24420002,0x100c:0x03e00008,0x1010:0,
                                   0x1014:0x24420004,0x1018:0x03e00008,0x101c:0}
                    name=f'branch_{len(bodies)}'
                    body='\n'.join(codegen.emit_function(fixture,0x1000,[(0x1000,0x1020)],{0x1000}))
                    bodies.append(body.replace('f_00001000',name))
                    for bit in (0,1):
                        expected=5 if bit==tf else (2 if likely else 3)
                        checks.append(f's.r[2]=0; s.vfpuCtrl[3]={bit<<cc}; {name}(&s); if(s.r[2]!={expected}) return {len(checks)+1};')
        source='''#include <stdint.h>
typedef struct { uint32_t r[32],vfpuCtrl[16]; } CpuState;
#define SR_YIELD(s) ((void)0)
#define sr_begin(...) ((void)0)
#define sr_end(...) ((void)0)
'''+ '\n'.join(bodies) + '\nint main(void) { CpuState s={0};\n' + '\n'.join(checks)+'\nreturn 0; }'
        with tempfile.TemporaryDirectory() as directory:
            path=Path(directory); (path/'branch.c').write_text(source)
            env=dict(os.environ,PATH=str(ROOT/'tools/w64devkit/bin')+os.pathsep+os.environ['PATH'])
            subprocess.run([str(ROOT/'tools/w64devkit/bin/gcc.exe'),str(path/'branch.c'),'-o',str(path/'branch.exe')],env=env,check=True)
            subprocess.run([str(path/'branch.exe')],check=True,timeout=5)

    def test_quad_memory_control_bits_do_not_shift_address(self):
        store=codegen.effect(0x1000,0xf8800002)[0]
        load=codegen.effect(0x1004,0xd8800001)[0]
        source='''#include <stdint.h>
#include <string.h>
typedef struct { uint32_t r[32],vi[128]; } CpuState;
static unsigned char memory[128];
static uint32_t read32(unsigned a) { uint32_t v; memcpy(&v,memory+a,4); return v; }
static void write32(unsigned a,uint32_t v) { memcpy(memory+a,&v,4); }
#define MEM_R32(a) read32(a)
#define MEM_W32(a,v) write32(a,v)
int main(void) { CpuState state={0},*s=&state; memset(memory,0xaa,sizeof(memory));
 s->r[4]=32; s->vi[0]=0x11223344; s->vi[1]=0x55667788;
 s->vi[2]=0x99aabbcc; s->vi[3]=0xddeeff00;
''' + store + '''
 if (read32(32)!=0x11223344 || read32(36)!=0x55667788 ||
     read32(40)!=0x99aabbcc || read32(44)!=0xddeeff00) return 1;
 if (memory[31]!=0xaa || memory[48]!=0xaa) return 2;
 memset(s->vi,0,sizeof(s->vi));
''' + load + '''
 if(s->vi[0]!=0x11223344 || s->vi[4]!=0x55667788 || s->vi[8]!=0x99aabbcc || s->vi[12]!=0xddeeff00) return 3;
 if(s->vi[1] || s->vi[2] || s->vi[3]) return 4;
 return 0; }
'''
        with tempfile.TemporaryDirectory() as directory:
            path=Path(directory); (path/'quad.c').write_text(source)
            env=dict(os.environ,PATH=str(ROOT/'tools/w64devkit/bin')+os.pathsep+os.environ['PATH'])
            subprocess.run([str(ROOT/'tools/w64devkit/bin/gcc.exe'),str(path/'quad.c'),'-o',str(path/'quad.exe')],env=env,check=True)
            subprocess.run([str(path/'quad.exe')],check=True,timeout=5)

    def test_matrix_move_preserves_bits_and_overlap(self):
        effects = [codegen.effect(0x1000,w)[0] for w in (0xf380a421,0xf380a425)]
        source = '''#include <stdint.h>
#include <stdlib.h>
typedef struct { uint32_t vi[128],vfpuCtrl[16]; } CpuState;
void sr_unimplemented(uint32_t pc,const char *reason) { abort(); }
int main(void) {
 CpuState state={0},*s=&state;
 uint32_t expected[128],original[128];
 const int src[]={16,20,24,17,21,25,18,22,26};
 const int dst[][9]={{1,5,9,2,6,10,3,7,11},{17,21,25,18,22,26,19,23,27}};
'''
        for case,effect in enumerate(effects):
            source += f'''for(int i=0;i<128;i++) expected[i]=original[i]=s->vi[i]=0x7fc00000u+i;
 s->vfpuCtrl[0]=s->vfpuCtrl[1]=0xe4; s->vfpuCtrl[2]=0;
 for(int i=0;i<9;i++) expected[dst[{case}][i]]=original[src[i]];
 {effect}
 for(int i=0;i<128;i++) if(s->vi[i]!=expected[i]) return {case+1};
'''
        source += 'return 0; }'
        with tempfile.TemporaryDirectory() as directory:
            path=Path(directory); (path/'matrix.c').write_text(source)
            env=dict(os.environ,PATH=str(ROOT/'tools/w64devkit/bin')+os.pathsep+os.environ['PATH'])
            subprocess.run([str(ROOT/'tools/w64devkit/bin/gcc.exe'),str(path/'matrix.c'),'-o',str(path/'matrix.exe')],env=env,check=True)
            subprocess.run([str(path/'matrix.exe')],check=True,timeout=5)

    def test_library_specific_stub_sections(self):
        class SplitElf:
            sections = [dict(nm='.text',addr=0x1000,size=32,flags=6),
                        dict(nm='.sceStub.text.SysMemUserForUser',addr=0x2000,size=8,flags=6),
                        dict(nm='.rodata',addr=0x3000,size=16,flags=2)]
        self.assertEqual(codegen.exec_ranges(SplitElf()), [(0x1000,0x1020),(0x2000,0x2008)])

    def test_delay_instruction_runs_once_per_path(self):
        for entry in (0x1000, 0x1004):
            body = '\n'.join(codegen.emit_function(Fixture(), entry, [(0x1000,0x1020)], {entry}))
            prefix = '''#include <stdint.h>
typedef struct { uint32_t r[32]; } CpuState;
#define SR_YIELD(s) ((void)0)
#define sr_begin(...) ((void)0)
#define sr_end(...) ((void)0)
'''
            source = prefix + body + f'\nint main(void) {{ CpuState s = {{0}}; f_{entry:08x}(&s); return s.r[2] == 2 ? 0 : 1; }}'
            with tempfile.TemporaryDirectory() as directory:
                path = Path(directory)
                (path/'fixture.c').write_text(source)
                env = dict(os.environ, PATH=str(ROOT/'tools/w64devkit/bin')+os.pathsep+os.environ['PATH'])
                subprocess.run([str(ROOT/'tools/w64devkit/bin/gcc.exe'),str(path/'fixture.c'),'-o',str(path/'fixture.exe')],env=env,check=True)
                subprocess.run([str(path/'fixture.exe')],check=True,timeout=5)

if __name__ == '__main__':
    unittest.main()
