import build
from pathlib import Path
import os
import subprocess
import sys
root=Path(__file__).resolve().parents[1]
out=root/'build/tests'; out.mkdir(parents=True,exist_ok=True)
sys.path.insert(0,str(root/'tools/psp-recompilation-project/tools'))
import codegen
(out/'vfpu_cases.h').write_text('#include <math.h>\n#include <string.h>\n'+ '\n'.join(
    f'static void {name}(CpuState *s) {{ {codegen.effect(0x1000,word)[0]} }}'
    for name,word in [('case_i2f',0xd2908484),('case_f2iz',0xd2208484),('case_f2in',0xd2008484),
                      ('case_i2uc',0xd03c8184),('case_uc2i',0xd0380404),
                      ('case_bfy1',0xd0428080),('case_sgn',0xd04a8080),('case_mscl',0xf2008084),
                      ('case_bitrev',0x7c0a5520),('case_vslt',0x6f818082),('case_fad',0xd0468004)]))
env=dict(os.environ,PATH=str(root/'tools/w64devkit/bin')+os.pathsep+os.environ['PATH'])
sdl=root/'tools/SDL3/SDL3-3.4.18/x86_64-w64-mingw32'
runtime=[p for p in (root/'build/shattered/obj').glob('*.o')
         if not p.stem.startswith('functions_') and p.stem not in ('driver','register')]
args=[str(root/'tools/w64devkit/bin/gcc.exe'),'-O2','-DSH_FAST_CODEGEN',
      '-I'+str(root/'tools/psp-recompilation-project/src/rt'),'-I'+str(out),
      str(root/'tests/runtime.c'),*[str(p) for p in runtime],'-o',str(out/'runtime.exe'),
      '-L'+str(sdl/'lib'),'-L'+str(root/'build/deps'),'-lSDL3','-lvulkan-1',
      *build.FFMPEG_LINK,'-lmfplat','-lgdi32','-ldinput8','-ldxguid','-lole32','-lwinmm']
env['PATH']=str(build.FFMPEG/'bin')+os.pathsep+env['PATH']
subprocess.run(args,env=env,check=True)
env['PATH']=str(sdl/'bin')+os.pathsep+env['PATH']
fixture=out/'disc/PSP_GAME/USRDIR'; fixture.mkdir(parents=True,exist_ok=True)
(fixture/'ONE.ARC').write_bytes(b'A'*4096)
(fixture/'TWO.ARC').write_bytes(b'B'*8192)
env['PSP_DISC_ROOT']=str(out/'disc')
env['PSP_VFPU_TABLES']=str(root/'build/shattered/assets/vfpu')
subprocess.run([str(out/'runtime.exe')],env=env,check=True,timeout=10)

frame_rate_test = out/'frame-rate.exe'
build.run([build.BIN/'gcc.exe', '-DSR_SDL3VK', '-O2', root/'tests/frame_rate.c',
           '-o', frame_rate_test, '-lwinmm'])
subprocess.run([str(frame_rate_test)], check=True, timeout=10)
