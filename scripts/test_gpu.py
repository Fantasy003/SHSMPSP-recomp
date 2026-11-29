import build
from pathlib import Path
import argparse
import hashlib
import os
import struct
import subprocess
parser=argparse.ArgumentParser()
parser.add_argument('--hd',choices=('on','off'),help='Exercise DDS replacement and fallback')
parser.add_argument('--movie',action='store_true',help='Exercise an HD movie frame transfer')
options=parser.parse_args()
root=Path(__file__).resolve().parents[1]
out=root/'build/tests'; out.mkdir(parents=True,exist_ok=True)
sdl=root/'tools/SDL3/SDL3-3.4.18/x86_64-w64-mingw32'
env=dict(os.environ,PATH=str(root/'tools/w64devkit/bin')+os.pathsep+str(sdl/'bin')+os.pathsep+os.environ['PATH'],SR_GPU_GE='1',SR_GPU_SAFE='1',SR_WINDOW_HIDDEN='1')
runtime=[p for p in (root/'build/shattered/obj').glob('*.o') if not p.stem.startswith('functions_') and p.stem not in ('driver','register')]
env['PATH']=str(build.FFMPEG/'bin')+os.pathsep+env['PATH']
if options.movie:
    movies=out/'movie-fixture'
    movies.mkdir(exist_ok=True)
    jpeg=movies/'green.jpg'
    subprocess.run([str(build.FFMPEG/'bin/ffmpeg.exe'),'-v','error','-y','-f','lavfi',
                    '-i','color=c=lime:s=1920x1088','-frames:v','1','-pix_fmt','yuvj444p',
                    '-q:v','2','-update','1',str(jpeg)],env=env,check=True)
    frame=jpeg.read_bytes()
    header=b'PSMF'+bytes(2044)
    digest=14695981039346656037
    for byte in header:
        digest=((digest^byte)*1099511628211)&0xffffffffffffffff
    (movies/'PUBDEV.shv').write_bytes(struct.pack('<8sQIIII',b'SHMOVIE1',digest,1920,1088,1,len(frame))+frame)
    env.update(SH_HD_MOVIES=str(movies),SH_TEST_HD_MOVIE='1')
if options.hd:
    pack=out/'hd-fixture'
    pack.mkdir(exist_ok=True)
    header=bytearray(128)
    header[:4]=b'DDS '
    struct.pack_into('<5I',header,4,124,0x81007,64,32,2048)
    struct.pack_into('<II4s',header,76,32,4,b'DXT5')
    struct.pack_into('<I',header,108,0x1000)
    green_block=bytes(8)+struct.pack('<HHI',0x07e0,0x07e0,0)
    (pack/'1-2-3.dds').write_bytes(header+green_block*128)
    (pack/'1-2-4.dds').write_bytes(header)
    rows=[]
    for color, filename, correction in [
        (0xffff0000,'1-2-3.dds','\tFixture\t1\t0.75\t1\t0.25\t-0.125\t0'),
        (0xff0000ff,'1-2-4.dds',''),
    ]:
        digest=hashlib.sha256(struct.pack('<II',16,16)+struct.pack('<I',color)*256).hexdigest()
        rows.append(f'{digest}\t16\t16\t32\t64\t{filename}{correction}\n')
    struct.pack_into('<III',header,12,16,64,1024)
    red_block=bytes(8)+struct.pack('<HHI',0xf800,0xf800,0)
    (pack/'1-2-5.dds').write_bytes(header+(green_block*8+red_block*8)*4)
    digest=hashlib.sha256(struct.pack('<II',16,16)+struct.pack('<I',0xff204080)*256).hexdigest()
    rows.append(f'{digest}\t16\t16\t32\t16\t1-2-5.dds\tAtlas\t1\t1\t1\t0\t0\t0\t0\t32\t0\t64\t16\n')
    psp_pixels=(struct.pack('<I',0xffff0000)*8+struct.pack('<I',0x00ff0000)*8)*32
    digest=hashlib.sha256(struct.pack('<II',16,32)+psp_pixels).hexdigest()
    rows.append(f'{digest}\t16\t32\t64\t16\t1-2-5.dds\tSprite\t1\t1\t1\t0\t0\t0\t14\n')
    psp_pixels=(struct.pack('<I',0xff000000)*8+struct.pack('<I',0xff0000ff)*8)*16
    digest=hashlib.sha256(struct.pack('<II',16,16)+psp_pixels).hexdigest()
    rows.append(f'{digest}\t16\t16\t32\t32\tpsp2x\tReconstructed cloth\n')
    restored=pack/'restored'
    restored.mkdir(exist_ok=True)
    digest=hashlib.sha256(struct.pack('<II',16,16)+struct.pack('<I',0xff806020)*256).hexdigest()
    rows.append(f'{digest}\t16\t16\t32\t32\tpsp2x\tRestored cloth\n')
    struct.pack_into('<III',header,12,64,64,4096)
    (restored/f'{digest}.dds').write_bytes(header+green_block*256)
    psp_pixels=(struct.pack('<I',0x008020a0)*8+struct.pack('<I',0xff8020a0)*8)*16
    digest=hashlib.sha256(struct.pack('<II',16,16)+psp_pixels).hexdigest()
    rows.append(f'{digest}\t16\t16\t32\t32\tpsp4x\tRestored icon\t1\t1\t1\t0\t0\t0\t16\n')
    opaque_green=b'\xff\xff'+green_block[2:]
    # Move the alpha boundary two original texels so the test can distinguish the two masks.
    (restored/f'{digest}-safe.dds').write_bytes(header+(green_block*10+opaque_green*6)*16)
    catalog=pack/'index.tsv'
    catalog.write_text(''.join(sorted(rows)),encoding='ascii')
    config=pack/'video.ini'
    config.write_text('SHVIDEO 1\nmode=0\noutput=3\nrender=4\nfps=1\nfilter=0\naa=0\n'
                      'sharpness=0\ntextures=0\nshadows=1\ntape_grain=1\nsoft_shadows=0\n'
                      f'hd_textures={int(options.hd=="on")}\n',encoding='ascii')
    env.update(SH_VIDEO_CONFIG=str(config),SH_HD_TEXTURES=str(pack),SH_HD_CATALOG=str(catalog),
               SH_HD_RESTORED=str(restored),SH_TEST_HD=options.hd,SH_HD_LOG='1')
subprocess.run([str(root/'tools/w64devkit/bin/gcc.exe'),'-I'+str(root/'tools/psp-recompilation-project/src/rt'),
                '-I'+str(sdl/'include'),
                str(root/'tests/gpu.c'),*[str(p) for p in runtime],'-o',str(out/'gpu.exe'),
                '-L'+str(sdl/'lib'),'-L'+str(root/'build/deps'),'-lSDL3','-lvulkan-1',
                *build.FFMPEG_LINK,'-lmfplat','-lgdi32','-ldinput8','-ldxguid','-lole32','-lwinmm'],env=env,check=True)
subprocess.run([str(out/'gpu.exe')],env=env,check=True,timeout=20)
