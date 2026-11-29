"""Compare native ATRAC output with FFmpeg on audio from the user's local game."""
from pathlib import Path
import array
import mmap
import os
import struct
import subprocess
import build

root=build.ROOT;out=root/'build/tests';out.mkdir(exist_ok=True,parents=True)
env=dict(os.environ,PATH=str(build.FFMPEG/'bin')+os.pathsep+str(build.SDL/'bin')+os.pathsep+os.environ['PATH'])
objects=[p for p in (build.BUILD/'obj').glob('*.o') if p.stem not in ('driver','register')]
subprocess.run([str(build.BIN/'gcc.exe'),'-O2','-I'+str(build.RT),str(root/'tests/atrac.c'),
    *map(str,objects),'-o',str(out/'atrac.exe'),'-L'+str(build.SDL/'lib'),'-L'+str(root/'build/deps'),
    '-lSDL3','-lvulkan-1',*build.FFMPEG_LINK,'-lmfplat','-lgdi32','-ldinput8','-ldxguid','-lole32','-lwinmm'],check=True,env=env)
archive=root/'Silent Hill - Shattered Memories (USA)/PSP_GAME/USRDIR/DATA.ARC'
fixtures=[]
with archive.open('rb') as f, mmap.mmap(f.fileno(),0,access=mmap.ACCESS_READ) as data:
    offset=0
    while len(fixtures)<1:
        p=data.find(b'RIFF',offset)
        if p<0:raise RuntimeError('RIFF fixture not found in local archive')
        size=struct.unpack_from('<I',data,p+4)[0]+8
        offset=p+4
        if data[p+8:p+12]!=b'WAVE' or size>20_000_000 or p+size>len(data):continue
        path=out/f'game-audio-{len(fixtures)}.wav';path.write_bytes(data[p:p+size]);fixtures.append(path)
        offset=p+size
for fixture in fixtures:
    raw=fixture.read_bytes();pos=12;first=0;total=0
    while pos+8<=len(raw):
        kind,n=struct.unpack_from('<4sI',raw,pos)
        if kind==b'fact':total,first=struct.unpack_from('<II',raw,pos+8)
        pos+=8+(n+1)//2*2
    delay=first+368
    for mode in (0,1,3):
        mono=mode==1
        actual=out/f'{fixture.stem}-{mode}.pcm';ref=actual.with_suffix('.reference.pcm')
        subprocess.run([str(out/'atrac.exe'),str(fixture),str(actual),str(mode)],check=True,env=env,timeout=20)
        subprocess.run([str(build.FFMPEG/'bin/ffmpeg.exe'),'-v','error','-y','-i',str(fixture),
            '-af','asetpts=N/SR/TB','-ac',str(1 if mono else 2),'-f','s16le',str(ref)],check=True,env=env,timeout=20)
        channels=1 if mono else 2
        reference=ref.read_bytes()[delay*channels*2:(delay+total)*channels*2]
        decoded=actual.read_bytes()
        assert len(decoded)==len(reference)==total*channels*2
        assert decoded==reference,'Native decode differs from independent FFmpeg reference'
        values=array.array('h',decoded);assert max(values)>100 and min(values)<-100,'Unexpected silent output'
        seek=actual.with_suffix('.pcm.seek').read_bytes()
        target=reference[44100*channels*2:44100*channels*2+len(seek)]
        delta=max(abs(a-b) for a,b in zip(array.array('h',seek),array.array('h',target)))
        assert delta<=1,f'Seek discontinuity: {delta}'
        print(f'{fixture.name}: {total} samples, {channels} channels, PCM exact; seek max error {delta}')
    # Add a controlled sampler loop to the same real encoded track.
    # PSP's third fact word adjusts the RIFF smpl positions.
    raw=fixture.read_bytes();data_at=raw.index(b'data');fact=raw.index(b'fact')+8
    delay_to_smpl=struct.unpack_from('<I',raw,fact+8)[0]
    sampler=bytearray(60);struct.pack_into('<I',sampler,28,1)
    struct.pack_into('<II',sampler,44,44100+delay_to_smpl,88200+delay_to_smpl)
    body=raw[8:data_at]+b'smpl'+struct.pack('<I',60)+sampler+raw[data_at:]
    loop=out/'game-audio-loop.wav';loop.write_bytes(b'RIFF'+struct.pack('<I',len(body))+body)
    actual=out/'game-audio-loop.pcm'
    subprocess.run([str(out/'atrac.exe'),str(loop),str(actual),'2'],check=True,env=env,timeout=20)
    reference=(out/f'{fixture.stem}-0.reference.pcm').read_bytes()[delay*4:(delay+total)*4]
    expected=reference[:88201*4]+reference[44100*4:]
    assert actual.read_bytes()==expected,'Loop must repeat only the sampler interval with correct decoder history'
    print('ATRAC loop: exact PCM and correct finite repeat count')
