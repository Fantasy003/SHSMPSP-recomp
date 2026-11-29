"""Verify the generated EXE's arguments, paths, logs and completion handling."""

from pathlib import Path
import os
import subprocess
import tempfile

import build


def main():
    parent = build.ROOT / 'build/tests'
    parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='Launcher With Spaces-', dir=parent) as temporary:
        root = Path(temporary).resolve()
        runtime = root / 'runtime'
        runtime.mkdir()
        (root / 'game/PSP_GAME').mkdir(parents=True)
        (root / 'game/PSP_GAME/PARAM.SFO').write_bytes(b'synthetic fixture')
        (root / 'launcher_config.h').write_text(
            '#define SH_LAUNCH_BASE L"0x8804000"\n#define SH_LAUNCH_ENTRY L"0x897e210"\n')
        build.run([build.BIN / 'gcc.exe', '-O2', build.ROOT / 'tests/launcher_probe.c',
                   '-o', runtime / 'shattered.exe'])
        launcher = root / 'Silent Hill Shattered Memories.exe'
        build.run([build.BIN / 'gcc.exe', '-O2', '-Wall', '-Wextra', '-municode', '-mwindows',
                   '-Wl,--stack,4194304', '-I' + str(root), build.ROOT / 'src/pc_launcher.c',
                   '-o', launcher])
        environment = dict(os.environ, SR_PADSCRIPT='stale-development-pad.txt', PSP_DISC_ROOT='wrong-disc')
        subprocess.run([str(launcher)], cwd=build.ROOT, env=environment, check=True, timeout=15)
        lines = (runtime / 'launcher-probe.txt').read_text().splitlines()
        assert [s[9:] for s in lines if s.startswith('argument=')] == [
            '--image', 'shattered_image.bin', '0x8804000', '0x897e210', 'boot.init', 'none', '--gui']
        fields = dict(line.split('=', 1) for line in lines if not line.startswith('argument='))
        assert Path(fields['PSP_DISC_ROOT']) == root / 'game'
        assert Path(fields['SR_MEMSTICK']) == runtime / 'memstick'
        assert Path(fields['SH_VIDEO_CONFIG']) == runtime / 'video.ini'
        assert fields['SR_GPU_GE'] == fields['SR_NOINPUT'] == '1'
        assert fields['pad_script'] == ''
        assert 'stdout is captured' in (runtime / 'runtime-out.log').read_text()
        assert 'stderr is captured' in (runtime / 'runtime.log').read_text()
        assert 'Exit code: 0' in (runtime / 'runtime-exit.txt').read_text()
        print('Generated launcher: arguments, spaced paths, isolated settings, logs and exit handling OK')


if __name__ == '__main__':
    main()
