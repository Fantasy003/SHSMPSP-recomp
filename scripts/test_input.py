import build
"""Interactive focus regression: activate the test window within 20 seconds."""
import argparse
from pathlib import Path
import os
import subprocess
from tempfile import TemporaryDirectory
parser=argparse.ArgumentParser()
parser.add_argument('--prompts',action='store_true',help='Verify HD prompts without opening a test window')
args=parser.parse_args()
root=Path(__file__).resolve().parents[1];out=root/'build/tests'
sdl=root/'tools/SDL3/SDL3-3.4.18/x86_64-w64-mingw32'
objects=[p for p in (root/'build/shattered/obj').glob('*.o') if not p.stem.startswith('functions_') and p.stem not in ('driver','register')]
env=dict(os.environ,PATH=str(sdl/'bin')+os.pathsep+os.environ['PATH'],SR_NOINPUT='1')
env.pop('SR_GPU_GE',None)
env['PATH']=str(build.FFMPEG/'bin')+os.pathsep+env['PATH']
subprocess.run([str(root/'tools/w64devkit/bin/gcc.exe'),'-I'+str(root/'tools/psp-recompilation-project/src/rt'),
    '-I'+str(sdl/'include'),'-I'+str(root/'src'),str(root/'tests/input.c'),*[str(p) for p in objects],'-o',str(out/'input.exe'),
    '-L'+str(sdl/'lib'),'-L'+str(root/'build/deps'),'-lSDL3','-lvulkan-1',*build.FFMPEG_LINK,'-lmfplat','-lgdi32','-ldinput8','-ldxguid','-lole32','-lwinmm'],env=env,check=True)
with TemporaryDirectory(dir=out) as temp:
    env['SH_CONTROLS_CONFIG']=str(Path(temp)/'controls.ini')
    command=[str(out/'input.exe')]
    if args.prompts:
        command.append('--prompts')
    subprocess.run(command,env=env,check=True,timeout=25)
