"""Fetch pinned, local-only tool dependencies and apply this project's patches."""
from pathlib import Path
import hashlib
import json
import shutil
import subprocess
import sys
import socket
import urllib.request
import zipfile
import uuid

ROOT = Path(__file__).resolve().parents[1]
TOOLS = ROOT/'tools'

def run(*args, **kwargs):
    kwargs.setdefault('stdout', sys.stdout)
    kwargs.setdefault('stderr', sys.stderr)
    subprocess.run([str(a) for a in args], check=True, **kwargs)

def main():
    socket.setdefaulttimeout(60)
    lock = json.loads((ROOT/'tools.lock.json').read_text())
    TOOLS.mkdir(exist_ok=True)
    for name, repo in lock['repositories'].items():
        dest = TOOLS/name
        if not dest.exists():
            run('git','init',dest)
        head = subprocess.run(['git','-C',str(dest),'rev-parse','--verify','HEAD'],
                              text=True, capture_output=True)
        if head.returncode:
            run('git','-C',dest,'fetch','--depth=1',repo['url'],repo['commit'])
            run('git','-C',dest,'checkout','--detach',repo['commit'])
        head = subprocess.check_output(['git','-C',str(dest),'rev-parse','HEAD'],text=True).strip()
        if head != repo['commit']:
            raise RuntimeError(f'{name}: unexpected revision {head}; leaving it untouched')
    downloads = TOOLS/'downloads'
    downloads.mkdir(exist_ok=True)
    for item in lock['downloads']:
        path = downloads/item['name']
        if not path.exists() or hashlib.sha256(path.read_bytes()).hexdigest() != item['sha256']:
            print('Downloading',item['name'],flush=True)
            temporary = downloads/(item['name'] + '.' + uuid.uuid4().hex + '.partial')
            urllib.request.urlretrieve(item['url'],temporary)
            if hashlib.sha256(temporary.read_bytes()).hexdigest() != item['sha256']:
                raise RuntimeError(f'Checksum mismatch: {temporary}')
            temporary.replace(path)
    for archive, dest in [('pspdecrypt.zip','pspdecrypt-bin'),('SDL3-devel.zip','SDL3'),
                          ('ffmpeg-N-128227-g4811625b5f-win64-lgpl-shared.zip','FFmpeg'),
                          ('glslang.zip','glslang')]:
        extracted = TOOLS/dest
        if dest == 'FFmpeg':
            extracted /= Path(archive).stem
        marker = TOOLS/dest/('.' + archive + '.extracted')
        if not extracted.exists() or not marker.is_file():
            with zipfile.ZipFile(downloads/archive) as z:
                for name in z.namelist():
                    if not (TOOLS/dest/name).resolve().is_relative_to((TOOLS/dest).resolve()):
                        raise RuntimeError('Archive path outside destination')
                z.extractall(TOOLS/dest)
            marker.touch()
    compiler_marker = TOOLS/'w64devkit/.extracted'
    if not (TOOLS/'w64devkit/bin/gcc.exe').exists() or not compiler_marker.is_file():
        sevenzip = shutil.which('7z')
        if sevenzip:
            run(sevenzip,'x',downloads/'w64devkit.exe','-o'+str(TOOLS),'-y')
        else:
            run(downloads/'w64devkit.exe','-y','-o'+str(TOOLS),cwd=TOOLS)
        compiler_marker.touch()
    for patch in sorted((ROOT/'patches').glob('*.patch')):
        dest = TOOLS/'psp-recompilation-project'
        reverse = subprocess.run(['git','-C',str(dest),'apply','--reverse','--check',str(patch)],capture_output=True)
        if reverse.returncode == 0:
            print('Already applied',patch.name)
            continue
        run('git','-C',dest,'apply','--check',patch)
        run('git','-C',dest,'apply',patch)
    print('Dependencies ready. Run python scripts/prepare.py, then python scripts/build.py.')

if __name__ == '__main__':
    main()
