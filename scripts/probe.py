"""Bounded boot probe; process survival does not establish gameplay or FPS."""
from pathlib import Path
import argparse
import json
import os
import subprocess
import time
import csv

ROOT = Path(__file__).resolve().parents[1]

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--seconds',type=float,default=20)
    parser.add_argument('--instrumented',action='store_true')
    parser.add_argument('--watch',action='store_true')
    parser.add_argument('--quiet',action='store_true',help='Disable verbose runtime logs for timing probes')
    args = parser.parse_args()
    build = ROOT/'build/shattered'
    manifest = json.loads((build/'manifest.json').read_text())
    env = dict(os.environ,PSP_DISC_ROOT=str(ROOT/'Silent Hill - Shattered Memories (USA)'),
               SR_GPU_GE='1',SR_SYSLOG='1',SR_IOLOG='1',SR_THLOG='1',SR_FSDIR=str(build/'saves'),
               SR_NOINPUT='1',SH_FRAMELOG=str(build/'frames.csv'))
    env['SR_MEMSTICK']=str(build/'memstick')
    env.pop('SR_PERMISSIVE',None)
    env.pop('SR_DISPATCH_PERMISSIVE',None)
    if args.quiet:
        for key in ('SR_SYSLOG','SR_IOLOG','SR_THLOG','SR_GPU_LOG','SR_GELOG','SR_PCSAMPLE'):
            env.pop(key,None)
    (build/'frames.csv').unlink(missing_ok=True)
    started = time.monotonic()
    with (build/'boot.log').open('w') as log:
        executable=build/('shattered-watch.exe' if args.watch else 'shattered-debug.exe' if args.instrumented else 'shattered.exe')
        proc = subprocess.Popen([str(executable),'--image',str(build/'shattered_image.bin'),
                                 manifest['base'],manifest['entry'],str(build/'boot.init'),'none','--gui'],
                                cwd=build,env=env,stdout=log,stderr=subprocess.STDOUT)
        timed_out = False
        try:
            proc.wait(timeout=args.seconds)
        except subprocess.TimeoutExpired:
            timed_out = True
            proc.terminate(); proc.wait(timeout=5)
    result = dict(exit_code=proc.returncode,probe_timeout=timed_out,
                  seconds=round(time.monotonic()-started,3),gameplay_verified=False,fps_measured=None)
    if (build/'frames.csv').exists():
        with (build/'frames.csv').open() as f:
            frames=[r for r in csv.DictReader(f) if all(r.get(k) for k in
                ('elapsed_ms','source_width','source_height'))]
        selected=[r for r in frames if float(r['elapsed_ms'])>=5000]
        if len(selected)>=2:
            elapsed=float(selected[-1]['elapsed_ms'])-float(selected[0]['elapsed_ms'])
            result['presentation_after_5s']=dict(frames=len(selected),fps=round(1000*(len(selected)-1)/elapsed,2),
                                                internal_1080p_frames=sum(r['source_width']=='1920' and r['source_height']=='1080' for r in selected))
    (build/'probe.json').write_text(json.dumps(result,indent=2))
    print(json.dumps(result))
    print((build/'boot.log').read_text(errors='replace')[-10000:])

if __name__ == '__main__':
    main()
