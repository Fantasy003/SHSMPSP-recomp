import subprocess
import build
out=build.ROOT/'build/tests';out.mkdir(exist_ok=True,parents=True)
exe=out/'audio_feeder.exe'
subprocess.run([str(build.BIN/'gcc.exe'),'-O2',str(build.ROOT/'tests/audio_feeder.c'),'-o',str(exe),'-lwinmm'],check=True)
subprocess.run([str(exe)],check=True,timeout=10)
