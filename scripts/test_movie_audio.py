"""Decode real PSP movie audio, including PES and audio frames split at arbitrary bytes."""
from pathlib import Path
import array
import os
import struct
import subprocess
import build
root=build.ROOT;out=root/'build/tests';out.mkdir(exist_ok=True,parents=True)
env=dict(os.environ,PATH=str(build.FFMPEG/'bin')+os.pathsep+os.environ['PATH'])
exe=out/'movie_audio.exe'
subprocess.run([str(build.BIN/'gcc.exe'),'-O2','-I'+str(root/'src'),'-I'+str(build.FFMPEG/'include'),
    str(root/'tests/movie_audio.c'),str(root/'src/movie_audio.c'),str(root/'src/atrac_codec.c'),
    '-o',str(exe),*build.FFMPEG_LINK],check=True,env=env)
movie=root/'Silent Hill - Shattered Memories (USA)/PSP_GAME/USRDIR/MOVIES/INTRO'
ps=movie.read_bytes();p=0;es=bytearray()
while p+6<=len(ps):
    start=ps.find(b'\0\0\1',p)
    if start<0:break
    code=ps[start+3]
    if code==0xba:p=start+14+(ps[start+13]&7);continue
    if code<0xbb:p=start+4;continue
    n=int.from_bytes(ps[start+4:start+6],'big');packet=ps[start:start+6+n];p=start+6+n
    if code!=0xbd:continue
    header=9+packet[8]
    if packet[header]!=0:continue
    es+=packet[header+4:]
packets=[];p=0
while p+8<=len(es):
    assert es[p:p+2]==b'\x0f\xd0'
    n=(((es[p+2]&3)<<8)|(es[p+3]*8))+16
    if p+n>len(es):break
    packets.append(es[p+8:p+n]);p+=n
assert packets and len({len(x) for x in packets})==1
block=len(packets[0]);encoded=b''.join(packets)
# Wrap independent demux output in RIFF for FFmpeg's standard WAV demuxer.
fmt=struct.pack('<HHIIHHH',0xfffe,2,44100,block*44100//2048,block,0,34)
fmt+=bytes.fromhex('000803000000bfaa23e958cb7144a119fffa01e4ce620100285c0000000000000000')
assert len(fmt)==52
body=b'WAVEfmt '+struct.pack('<I',len(fmt))+fmt+b'data'+struct.pack('<I',len(encoded))+encoded
wave=out/'movie-atrac.wav';wave.write_bytes(b'RIFF'+struct.pack('<I',len(body))+body)
reference=out/'movie-audio-reference.pcm'
subprocess.run([str(build.FFMPEG/'bin/ffmpeg.exe'),'-v','error','-y','-i',str(wave),
    '-af','asetpts=N/SR/TB','-f','s16le',str(reference)],check=True,env=env,timeout=20)
ref=reference.read_bytes();assert len(ref)==len(packets)*2048*4
assert max(array.array('h',ref))>100
for chunk in (1,7,2048,65536):
    dest=out/f'movie-audio-{chunk}.pcm'
    subprocess.run([str(exe),str(movie),str(dest),str(chunk)],check=True,env=env,timeout=25)
    assert dest.read_bytes()==ref,'Movie PCM differs from independently demuxed FFmpeg reference'
print(f'Movie audio: {len(packets)} complete frames, native PCM exactly matches FFmpeg for all chunk sizes')
objects=[p for p in (build.BUILD/'obj').glob('*.o') if p.stem not in ('driver','register')]
exe=out/'mpeg_audio.exe'
subprocess.run([str(build.BIN/'gcc.exe'),'-O2','-I'+str(build.RT),str(root/'tests/mpeg_audio.c'),
    *map(str,objects),'-o',str(exe),'-L'+str(build.SDL/'lib'),'-L'+str(root/'build/deps'),
    '-lSDL3','-lvulkan-1',*build.FFMPEG_LINK,'-lmfplat','-lgdi32','-ldinput8','-ldxguid','-lole32','-lwinmm'],check=True,env=env)
env['PATH']=str(build.SDL/'bin')+os.pathsep+env['PATH']
dest=out/'mpeg-audio.pcm'
subprocess.run([str(exe),str(movie),str(dest)],check=True,env=env,timeout=20)
assert dest.read_bytes()==ref,'MPEG HLE output differs from independent reference'
