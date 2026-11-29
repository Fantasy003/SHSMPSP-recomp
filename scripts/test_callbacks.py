from pathlib import Path
import os
import subprocess

root = Path(__file__).resolve().parents[1]
out = root/'build/tests'
out.mkdir(parents=True, exist_ok=True)
env = dict(os.environ, PATH=str(root/'tools/w64devkit/bin')+os.pathsep+os.environ['PATH'])
subprocess.run([str(root/'tools/w64devkit/bin/gcc.exe'),'-Wall','-Wextra',
                '-I'+str(root/'tools/psp-recompilation-project/src/rt'),
                str(root/'tests/callbacks.c'),str(root/'src/kernel_callbacks.c'),
                '-o',str(out/'callbacks.exe')],env=env,check=True)
subprocess.run([str(out/'callbacks.exe')],check=True,timeout=5)
