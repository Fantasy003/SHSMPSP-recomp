"""Exercise packet framing; optionally inspect local movies with video_decode.exe."""
from pathlib import Path
import subprocess
root=Path(__file__).resolve().parents[1]
out=root/'build/tests';out.mkdir(parents=True,exist_ok=True)
gcc=root/'tools/w64devkit/bin/gcc.exe'
for name in ('video_packets','video_decode'):
    sources=[root/f'tests/{name}.c']
    if name=='video_decode':sources.append(root/'tools/psp-recompilation-project/src/rt/h264_mf.c')
    subprocess.run([str(gcc),*[str(p) for p in sources],'-O2','-o',str(out/f'{name}.exe'),'-lmfplat','-lole32'],check=True)
subprocess.run([str(out/'video_packets.exe')],check=True,timeout=10)
