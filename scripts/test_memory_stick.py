import build
from pathlib import Path
import os
import subprocess
import tempfile
root=Path(__file__).resolve().parents[1];out=root/'build/tests';out.mkdir(parents=True,exist_ok=True)
sdl=root/'tools/SDL3/SDL3-3.4.18/x86_64-w64-mingw32'
objects=[p for p in (root/'build/shattered/obj').glob('*.o') if not p.stem.startswith('functions_') and p.stem not in ('driver','register')]
env=dict(os.environ,PATH=str(sdl/'bin')+os.pathsep+os.environ['PATH'])
env['PATH']=str(build.FFMPEG/'bin')+os.pathsep+env['PATH']
subprocess.run([str(root/'tools/w64devkit/bin/gcc.exe'),'-I'+str(root/'tools/psp-recompilation-project/src/rt'),
    str(root/'tests/memory_stick.c'),*[str(p) for p in objects],'-o',str(out/'memory_stick.exe'),
    '-L'+str(sdl/'lib'),'-L'+str(root/'build/deps'),'-lSDL3','-lvulkan-1',*build.FFMPEG_LINK,'-lmfplat','-lgdi32','-ldinput8','-ldxguid','-lole32','-lwinmm'],env=env,check=True)
with tempfile.TemporaryDirectory(prefix='memory-stick-',dir=out) as directory:
    env['SR_MEMSTICK']=directory
    subprocess.run([str(out/'memory_stick.exe')],env=env,check=True,timeout=10)
    save=Path(directory)/'PSP/SAVEDATA/ULUS10450TEST'
    assert (save/'DATA.BIN').read_bytes()==bytes(i^0x5a for i in range(128))
    assert (save/'PARAM.SFO').read_bytes().startswith(b'\0PSF')
