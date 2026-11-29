"""Fetch pinned, local-only tool dependencies and apply this project's patches."""
from pathlib import Path
import hashlib
import json
import shutil
import subprocess
import urllib.request
import zipfile

ROOT = Path(__file__).resolve().parents[1]
TOOLS = ROOT/'tools'

def run(*args, **kwargs):
    subprocess.run([str(a) for a in args], check=True, **kwargs)

def main():
    lock = json.loads((ROOT/'tools.lock.json').read_text())
    TOOLS.mkdir(exist_ok=True)
    for name, repo in lock['repositories'].items():
        dest = TOOLS/name
        if not dest.exists():
            run('git','clone','--no-checkout',repo['url'],dest)
            run('git','-C',dest,'checkout','--detach',repo['commit'])
        head = subprocess.check_output(['git','-C',str(dest),'rev-parse','HEAD'],text=True).strip()
        if head != repo['commit']:
            raise RuntimeError(f'{name}: unexpected revision {head}; leaving it untouched')
    downloads = TOOLS/'downloads'
    downloads.mkdir(exist_ok=True)
    for item in lock['downloads']:
        path = downloads/item['name']
        if not path.exists():
            print('Downloading',item['name'],flush=True)
            urllib.request.urlretrieve(item['url'],path)
        if hashlib.sha256(path.read_bytes()).hexdigest() != item['sha256']:
            raise RuntimeError(f'Checksum mismatch: {path}')
    for archive, dest in [('pspdecrypt.zip','pspdecrypt-bin'),('SDL3-devel.zip','SDL3'),
                          ('ffmpeg-N-128227-g4811625b5f-win64-lgpl-shared.zip','FFmpeg'),
                          ('glslang.zip','glslang')]:
        extracted = TOOLS/dest
        if dest == 'FFmpeg':
            extracted /= Path(archive).stem
        if not extracted.exists():
            with zipfile.ZipFile(downloads/archive) as z:
                for name in z.namelist():
                    if not (TOOLS/dest/name).resolve().is_relative_to((TOOLS/dest).resolve()):
                        raise RuntimeError('Archive path outside destination')
                z.extractall(TOOLS/dest)
    if not (TOOLS/'w64devkit/bin/gcc.exe').exists():
        sevenzip = shutil.which('7z')
        if sevenzip:
            run(sevenzip,'x',downloads/'w64devkit.exe','-o'+str(TOOLS),'-y')
        else:
            run(downloads/'w64devkit.exe','-y','-o'+str(TOOLS),cwd=TOOLS)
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
