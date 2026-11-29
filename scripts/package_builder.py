"""Package the source-only Windows builder as a standalone executable."""

from pathlib import Path
import hashlib
import json
import os
import subprocess
import sys
import zipfile
from importlib.metadata import distribution


ROOT = Path(__file__).resolve().parents[1]


def main():
    directory = ROOT / 'build/builder'
    directory.mkdir(parents=True, exist_ok=True)
    lock = json.loads((ROOT / 'tools.lock.json').read_text())
    import PyInstaller
    if PyInstaller.__version__ != lock['builder']['pyinstaller']:
        raise RuntimeError('Install PyInstaller ' + lock['builder']['pyinstaller'] + ' to package this builder.')
    paths = [ROOT / name for name in ('.gitattributes', '.gitignore', 'README.md', 'CREDITS.md',
                                     'LICENSE', 'tools.lock.json', 'run.ps1')]
    for folder, patterns in (('src', ('*.c', '*.h')), ('scripts', ('*.py',)),
                             ('tests', ('*.c', '*.py')), ('patches', ('*.patch',))):
        for pattern in patterns:
            paths.extend((ROOT / folder).glob(pattern))
    archive = directory / 'project.zip'
    with zipfile.ZipFile(archive, 'w', compression=zipfile.ZIP_DEFLATED) as bundle:
        for path in sorted(paths):
            content = path.read_bytes()
            if b'\0' in content:
                raise ValueError('Unexpected binary in the builder source snapshot: ' + str(path))
            info = zipfile.ZipInfo(path.relative_to(ROOT).as_posix())
            info.compress_type = zipfile.ZIP_DEFLATED
            bundle.writestr(info, content)
    notices = directory / 'BUILDER-NOTICES.txt'
    license_candidates = [Path(sys.base_prefix) / name for name in ('LICENSE.txt', 'LICENSE')]
    python_license = next((p.read_text(encoding='utf-8') for p in license_candidates if p.is_file()), None)
    if python_license is None:
        raise RuntimeError('The Python distribution license must be available when packaging.')
    pyinstaller_license = Path(distribution('pyinstaller').locate_file(
        'pyinstaller-' + PyInstaller.__version__ + '.dist-info/licenses/COPYING.txt'))
    if not pyinstaller_license.is_file():
        raise RuntimeError('The PyInstaller license file is missing.')
    tcl_notices = []
    tcl_directory = Path(sys.base_prefix) / 'tcl'
    for path in sorted(tcl_directory.glob('*/license.terms')):
        tcl_notices.append(path.read_text(encoding='utf-8'))
    for path in sorted(tcl_directory.glob('libt*.zip')):
        with zipfile.ZipFile(path) as library:
            for name in library.namelist():
                if name.endswith('/license.terms'):
                    tcl_notices.append(library.read(name).decode('utf-8'))
    if not tcl_notices:
        raise RuntimeError('The Tcl/Tk license notices must be available when packaging.')
    notices.write_text('Shattered Memories Recomp Builder\n\n'
        'This executable embeds the project source snapshot and Python/Tcl/Tk runtime.\n'
        'Git for Windows and the compilation dependencies are downloaded when building.\n'
        'Project credits and licenses are included in project.zip inside this executable.\n\n'
        'PYTHON LICENSE AND THIRD-PARTY NOTICES\n\n' + python_license + '\n\n'
        'PYINSTALLER LICENSE AND BOOTLOADER EXCEPTION\n\n' +
        pyinstaller_license.read_text(encoding='utf-8') + '\n\nTCL/TK NOTICES\n\n' +
        '\n\n'.join(tcl_notices), encoding='utf-8')
    command = [sys.executable, '-m', 'PyInstaller', '--noconfirm', '--clean', '--onefile', '--windowed',
               '--name', 'ShatteredMemoriesBuilder', '--distpath', str(directory),
               '--workpath', str(directory / 'work'), '--specpath', str(directory),
               '--add-data', str(archive) + os.pathsep + '.',
               '--add-data', str(notices) + os.pathsep + '.']
    for module in ('concurrent.futures', 'concurrent.futures.thread', 'filecmp', 'argparse',
                   'tomllib', 'mmap', 'math', 'ctypes', 'ssl', 'encodings.utf_8', 'encodings.cp1252'):
        command.extend(('--hidden-import', module))
    command.append(str(ROOT / 'scripts/builder.py'))
    subprocess.run(command, check=True)
    executable = directory / 'ShatteredMemoriesBuilder.exe'
    print('Built ' + str(executable))
    print('SHA-256 ' + hashlib.sha256(executable.read_bytes()).hexdigest())


if __name__ == '__main__':
    main()
