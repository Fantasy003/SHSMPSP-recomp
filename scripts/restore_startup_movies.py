"""Build optional HD movie frames from the local PSP files."""

import argparse
from pathlib import Path
import struct
import subprocess
from tempfile import TemporaryDirectory

import build


STARTUP_CLIPS = ('PUBDEV', 'INTRO', 'LOOP')
CLIPS = (*STARTUP_CLIPS, 'IGC_1')
ROOT = Path(__file__).resolve().parents[1]
MOVIES = ROOT / 'Silent Hill - Shattered Memories (USA)/PSP_GAME/USRDIR/MOVIES'
WIDTH, HEIGHT = 1920, 1088
MAX_FRAMES = 4096


def source_id(source):
    with source.open('rb') as movie:
        header = movie.read(2048)
    if len(header) != 2048 or header[:4] != b'PSMF' or header[8:12] != b'\x00\x00\x08\x00':
        raise ValueError(f'Unexpected PSMF header in {source}')
    digest = 14695981039346656037
    for byte in header:
        digest = ((digest ^ byte) * 1099511628211) & 0xffffffffffffffff
    return digest


def encode_neural(source, scratch, upscaler, ffmpeg_args, jpeg_args):
    original, restored = (scratch / name for name in ('original', 'restored'))
    original.mkdir()
    restored.mkdir()
    subprocess.run(ffmpeg_args + ['-i', str(source), '-map', '0:v:0', '-fps_mode', 'passthrough',
                                  str(original / '%06d.png')], check=True)
    count = len(list(original.glob('*.png')))
    if not 0 < count <= MAX_FRAMES:
        raise ValueError(f'Unexpected frame count for {source.name}: {count}')
    print(f'{source.name}: restoring {count} frames', flush=True)
    with (scratch / 'upscale.log').open('w') as log:
        result = subprocess.run([str(upscaler), '-m', str(upscaler.parent / 'models'),
                                 '-i', str(original), '-o', str(restored), '-f', 'png',
                                 '-n', 'realesrgan-x4plus', '-s', '4', '-t', '128',
                                 '-j', '1:2:1', '-g', '0'], stdout=log, stderr=subprocess.STDOUT,
                                creationflags=subprocess.BELOW_NORMAL_PRIORITY_CLASS |
                                              subprocess.CREATE_NO_WINDOW)
    if result.returncode:
        raise RuntimeError((scratch / 'upscale.log').read_text(errors='replace')[-3000:])
    subprocess.run(ffmpeg_args + ['-threads', '2', '-i', str(restored / '%06d.png'),
                                  *jpeg_args], check=True)
    return count


def restore(source, output, upscaler, method):
    ffmpeg = build.FFMPEG / 'bin/ffmpeg.exe'
    digest = source_id(source)
    with TemporaryDirectory(prefix=f'{source.name.lower()}-', dir=output) as directory:
        scratch = Path(directory)
        encoded = scratch / 'encoded'
        encoded.mkdir()
        ffmpeg_args = [str(ffmpeg), '-hide_banner', '-loglevel', 'error', '-nostdin']
        jpeg_args = ['-threads', '2', '-c:v', 'mjpeg', '-pix_fmt', 'yuvj444p', '-q:v', '2',
                     '-fps_mode', 'passthrough', str(encoded / '%06d.jpg')]
        if method == 'neural':
            count = encode_neural(source, scratch, upscaler, ffmpeg_args, jpeg_args)
        else:
            print(f'{source.name}: scaling to {WIDTH}x{HEIGHT} with Lanczos', flush=True)
            filters = f'scale={WIDTH}:{HEIGHT}:flags=lanczos+accurate_rnd,unsharp=5:5:0.25'
            subprocess.run(ffmpeg_args + ['-threads', '2', '-i', str(source), '-map', '0:v:0',
                                          '-filter_threads', '2', '-vf', filters, *jpeg_args],
                           check=True, creationflags=subprocess.BELOW_NORMAL_PRIORITY_CLASS |
                                                     subprocess.CREATE_NO_WINDOW)
            count = None
        frames = sorted(encoded.glob('*.jpg'))
        if count is not None and len(frames) != count:
            raise ValueError(f'{source.name}: expected {count} encoded frames, got {len(frames)}')
        count = len(frames)
        if not 0 < count <= MAX_FRAMES:
            raise ValueError(f'Unexpected frame count for {source.name}: {count}')
        sizes = [frame.stat().st_size for frame in frames]
        if any(size < 64 or size > 2 * 1024 * 1024 for size in sizes):
            raise ValueError(f'{source.name}: invalid encoded frame size')
        if 28 + 4 * count + sum(sizes) > 0x7fffffff:
            raise ValueError(f'{source.name}: clip exceeds the runtime file size limit')
        temporary = scratch / 'clip.shv'
        with temporary.open('wb') as clip:
            clip.write(struct.pack('<8sQIII', b'SHMOVIE1', digest, WIDTH, HEIGHT, count))
            clip.write(struct.pack(f'<{count}I', *sizes))
            for frame in frames:
                clip.write(frame.read_bytes())
        target = output / f'{source.name}.shv'
        temporary.replace(target)
        print(f'{target.name}: {count} frames, {target.stat().st_size / (1024 * 1024):.1f} MiB',
              flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--upscaler', type=Path, default=ROOT / 'build/hd-tool/realesrgan-ncnn-vulkan.exe')
    parser.add_argument('--output', type=Path, default=ROOT / 'build/shattered/hd-movies')
    parser.add_argument('--clip', action='append', choices=CLIPS)
    parser.add_argument('--method', choices=('neural', 'lanczos'),
                        help='Default: Real-ESRGAN for startup clips, Lanczos for IGC_1')
    args = parser.parse_args()
    upscaler, output = args.upscaler.resolve(), args.output.resolve()
    clips = [(clip, args.method or ('lanczos' if clip == 'IGC_1' else 'neural'))
             for clip in args.clip or STARTUP_CLIPS]
    if any(method == 'neural' for _, method in clips) and not upscaler.is_file():
        parser.error(f'Upscaler executable missing: {upscaler}')
    output.mkdir(parents=True, exist_ok=True)
    for clip, method in clips:
        restore(MOVIES / clip, output, upscaler, method)


if __name__ == '__main__':
    main()
