import os
import subprocess
import sys
import build
out=build.ROOT/'build/tests';out.mkdir(exist_ok=True,parents=True)
objects=[p for p in (build.BUILD/'obj').glob('*.o') if p.stem not in ('driver','register','hle')]
env=dict(os.environ,PATH=str(build.FFMPEG/'bin')+os.pathsep+str(build.SDL/'bin')+os.pathsep+os.environ['PATH'])
exe=out/'sas_voice.exe'
subprocess.run([str(build.BIN/'gcc.exe'),'-O2','-I'+str(build.RT),str(build.ROOT/'tests/sas_voice.c'),
    *map(str,objects),'-o',str(exe),'-L'+str(build.SDL/'lib'),'-L'+str(build.ROOT/'build/deps'),
    '-lSDL3','-lvulkan-1',*build.FFMPEG_LINK,'-lmfplat','-lgdi32','-ldinput8','-ldxguid','-lole32','-lwinmm'],check=True,env=env)
subprocess.run([str(exe),*sys.argv[1:]],check=True,env=env,timeout=15)
