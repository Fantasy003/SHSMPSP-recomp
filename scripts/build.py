"""Build the ULUS10450 bring-up executable. Requires the local tools directory."""
from pathlib import Path
import concurrent.futures
import argparse
import json
import os
import re
import shutil
import filecmp
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / 'build/shattered'
RT = ROOT / 'tools/psp-recompilation-project/src/rt'
BIN = ROOT / 'tools/w64devkit/bin'
SDL = ROOT / 'tools/SDL3/SDL3-3.4.18/x86_64-w64-mingw32'
FFMPEG = ROOT / 'tools/FFmpeg/ffmpeg-N-128227-g4811625b5f-win64-lgpl-shared'
FFMPEG_LINK = ['-L'+str(FFMPEG/'lib'), '-lavcodec', '-lavutil', '-lswresample', '-lswscale']
ENV = dict(os.environ, PATH=str(BIN) + os.pathsep + os.environ['PATH'])
FAST_MODE = True
WATCH_MODE = False

def run(args, **kwargs):
    kwargs.setdefault('stdout', sys.stdout)
    kwargs.setdefault('stderr', sys.stderr)
    subprocess.run([str(a) for a in args], check=True, env=ENV, **kwargs)

# ULUS10450 hooks for timing, PC input, camera, flashlight posing and weather.
GUEST_HOOKS = {
    '088a5444': [
        ('088a54a4', 'a20400db', 'void sh_pc_cinematic_state(unsigned);',
         'sh_pc_cinematic_state(1);'),
    ],
    '088a48d0': [
        ('088a4ad0', 'a20000db', 'void sh_pc_cinematic_state(unsigned);',
         'sh_pc_cinematic_state(0);'),
    ],
    '089d7a10': [
        ('089d7a28', '460e683e', 'void sh_pc_gameplay_delta(CpuState *);',
         'sh_pc_gameplay_delta(s);'),
    ],
    '08804324': [
        ('0880432c', '2442d188', 'void sh_pc_pointer_sample(uint32_t);',
         'sh_pc_pointer_sample(0x08bed188u);'),
    ],
    '08977d98': [
        ('08977e60', '4616683e', 'void sh_pc_scene_camera(CpuState *, uint32_t);',
         'sh_pc_scene_camera(s, s->r[16]);'),
    ],
    '0890f2dc': [
        ('0890f5b4', 'c61e0190', 'void sh_pc_pov_look(CpuState *);',
         'sh_pc_pov_look(s);'),
    ],
    '08908374': [
        ('08908518', '46000306', 'void sh_pc_draw_distance(CpuState *, void (*)(CpuState *));',
         'sh_pc_draw_distance(s, f_089f33e8);'),
        ('08908520', '0e27354d', 'void sh_pc_gameplay_fov(CpuState *);',
         'sh_pc_gameplay_fov(s);'),
    ],
    '089f364c': [
        ('089f3660', '26040068', 'void sh_pc_camera_aspect(CpuState *);',
         'sh_pc_camera_aspect(s);'),
    ],
    '089d9be4': [
        ('089d9c08', '3c0408b4', 'void sh_pc_reset_scene_projection(void);',
         'sh_pc_reset_scene_projection();'),
    ],
    '08858df0': [
        ('0885903c', 'c7b40044', 'void sh_mouse_torch_pose(CpuState *, uint32_t, void (*)(CpuState *));',
         'sh_mouse_torch_pose(s, s->r[16], f_089b59f8);'),
    ],
    '0888c9e8': [
        ('0888cb60', '0e222f36', 'void sh_ground_snow(CpuState *, uint32_t, void (*)(CpuState *), void (*)(CpuState *));',
         'sh_ground_snow(s, s->r[16], f_089b59f8, f_0888c378);'),
    ],
    '088c64d0': [
        ('088c66e0', '02002025', 'void sh_mouse_hand(uint32_t);',
         'sh_mouse_hand(s->r[16]);'),
    ],
    '088c6794': [
        ('088c6794', '2484001c', 'void sh_mouse_hand(uint32_t);',
         'sh_mouse_hand(s->r[4]);'),
    ],
    '08946e2c': [
        ('08947224', '8e05002c', 'void sh_mouse_torch(CpuState *, uint32_t, uint32_t, void (*)(CpuState *));',
         'sh_mouse_torch(s, s->r[16], s->r[4], f_089b59f8);'),
        ('08947630', '92040160', 'void sh_mouse_torch(CpuState *, uint32_t, uint32_t, void (*)(CpuState *));',
         'sh_mouse_torch(s, s->r[16], s->r[29] + 0x10u, f_089b59f8);'),
    ],
}

def add_guest_hooks(address, body):
    declarations = set()
    for pc, opcode, declaration, call in GUEST_HOOKS[address]:
        anchor = f'    sr_begin(s, 0x{pc}u, 0x{opcode}u);'
        if body.count(anchor) != 1:
            raise RuntimeError(f'Expected one instruction at {pc} in guest function {address}')
        body = body.replace(anchor, f'    {call}\n{anchor}')
        declarations.add(declaration)
    return '\n'.join(sorted(declarations)) + '\n' + body

def split_generated():
    source = BUILD / 'shattered_recomp.c'
    dest = BUILD / 'generated'
    dest.mkdir(exist_ok=True)
    text = source.read_text()
    starts = list(re.finditer(r'^void f_([0-9a-f]+)\(CpuState \*s\) \{', text, re.M))
    if not starts:
        raise RuntimeError('No translated functions found')
    missing = GUEST_HOOKS.keys() - {match[1] for match in starts}
    if missing:
        raise RuntimeError(f'Hooks missing guest functions {sorted(missing)}')
    header = text[:starts[0].start()]
    header += '''
#ifdef SH_FAST_CODEGEN
extern uint32_t sh_guest_pc;
#define sr_begin(s,pc,op) ((void)(sh_guest_pc=(pc)))
#ifdef SH_MEMWATCH
extern unsigned sh_watch_low,sh_watch_size;
void sh_watch_store(const CpuState *,unsigned,int);
#define sr_end(s,address,size) do { if((size)>0 && (unsigned)((address)-sh_watch_low)<sh_watch_size) sh_watch_store((s),(address),(size)); } while(0)
#else
#define sr_end(s,address,size) ((void)0)
#endif
#endif
'''
    registration = text.index('void sr_register_all(')
    header_path = dest / 'generated.h'
    if not header_path.exists() or header_path.read_text() != header:
        header_path.write_text(header)
    files = []
    # Keep complete functions together, bounding compiler memory per process.
    chunk = []
    size = 0
    def flush():
        path = dest / f'functions_{len(files):03}.c'
        content = '#include "generated.h"\n' + ''.join(chunk)
        if not path.exists() or path.read_text() != content:
            path.write_text(content)
        files.append(path)
    for i, match in enumerate(starts):
        end = starts[i+1].start() if i+1 < len(starts) else registration
        body = text[match.start():end]
        size += len(body)
        chunk.append(add_guest_hooks(match[1], body) if match[1] in GUEST_HOOKS else body)
        if size >= 3_000_000:
            flush(); chunk = []; size = 0
    if chunk:
        flush()
    path = dest / 'register.c'
    content = '#include "generated.h"\n' + text[registration:]
    if not path.exists() or path.read_text() != content:
        path.write_text(content)
    return files + [path]

def compile_one(source):
    generated = source.parent.name == 'generated'
    obj = BUILD / ('obj-watch' if WATCH_MODE else 'obj-fast' if generated and FAST_MODE else 'obj') / (source.stem + '.o')
    args=[BIN/'gcc.exe','-std=gnu11','-O2' if FAST_MODE else '-O1',
          '-foptimize-sibling-calls','-fno-strict-aliasing','-ffp-contract=off',
          '-DSR_SDL3VK','-I'+str(RT),'-I'+str(SDL/'include'),
          '-I'+str(ROOT/'tools/Vulkan-Headers/include')]
    if generated and FAST_MODE:
        args.append('-DSH_FAST_CODEGEN')
    if not generated:
        args += ['-I'+str(ROOT/'src'), '-I'+str(FFMPEG/'include')]
    if generated and WATCH_MODE:
        args.append('-DSH_MEMWATCH')
    args += ['-c',source,'-o',obj]
    flags=json.dumps([str(a) for a in args])
    stamp=obj.with_suffix('.flags')
    deps = [source, RT/'recomp.h']
    if source.parent.name == 'generated':
        deps.append(source.parent/'generated.h')
    else:
        deps += list(RT.rglob('*.h'))
        deps += list((ROOT/'src').glob('*.h'))
        if source.name in ('ge_gpu.c', 'sdl3vk.c'):
            deps += list(source.parent.glob('psp_*.inc'))
    if obj.exists() and stamp.exists() and stamp.read_text()==flags and obj.stat().st_mtime > max(p.stat().st_mtime for p in deps):
        return obj
    log = obj.with_suffix('.log')
    with log.open('w') as out:
        try:
            run(args, stdout=out, stderr=subprocess.STDOUT)
        except subprocess.CalledProcessError:
            raise RuntimeError(f'Compilation failed: {log}\n{log.read_text()[-6000:]}')
    stamp.write_text(flags)
    print('Compiled', source.name, flush=True)
    return obj

def main():
    global FAST_MODE,WATCH_MODE
    parser=argparse.ArgumentParser()
    parser.add_argument('--instrumented',action='store_true',help='Keep per-instruction tracing; build shattered-debug.exe')
    parser.add_argument('--watch',action='store_true',help='Track stores to SH_WATCH_LOW/SH_WATCH_SIZE; build shattered-watch.exe')
    parser.add_argument('--output',help='Alternate executable filename inside build/shattered')
    options=parser.parse_args()
    FAST_MODE=not options.instrumented
    WATCH_MODE=options.watch
    if WATCH_MODE and not FAST_MODE: parser.error('--watch requires the optimized build')
    if options.output and (Path(options.output).name!=options.output or not options.output.lower().endswith('.exe')):
        parser.error('--output must be a plain .exe filename')
    BUILD.mkdir(parents=True, exist_ok=True)
    (BUILD/'obj').mkdir(exist_ok=True)
    (BUILD/'obj-fast').mkdir(exist_ok=True)
    (BUILD/'obj-watch').mkdir(exist_ok=True)
    deps = ROOT/'build/deps'
    deps.mkdir(exist_ok=True)
    if not (deps/'libvulkan-1.a').exists():
        run([BIN/'gendef.exe', Path(os.environ['WINDIR'])/'System32/vulkan-1.dll'], cwd=deps)
        run([BIN/'dlltool.exe', '-d', deps/'vulkan-1.def', '-l', deps/'libvulkan-1.a'])
    sources = split_generated()
    sources += [RT/(name+'.c') for name in
                ['recomp','vfpu_interp','hle','sched','iso','mpeg','pgf','gui','audio',
                 'h264_mf','savedata','osk_win','driver','ge']]
    sources += [RT/'gpu_sdl3vk'/name for name in ['sdl3vk.c','ge_gpu.c']]
    sources += [ROOT/'src'/name for name in ['kernel_callbacks.c','utility_modules.c','power.c','disc_directories.c','mutexes.c','memory_stick.c','atrac_codec.c','atrac_hle.c','movie_audio.c','movie_hd.c','video_options.c','pc_controls.c','pc_pointer.c','scene_effects.c','pc_prompts.c','hd_textures.c','texture_pack.c']]
    with concurrent.futures.ThreadPoolExecutor(max_workers=6) as pool:
        objects = list(pool.map(compile_one, sources))
    response = BUILD/'link.rsp'
    response.write_text('\n'.join('"'+str(p).replace('\\','/')+'"' for p in objects))
    executable=BUILD/(options.output or ('shattered-watch.exe' if WATCH_MODE else 'shattered.exe' if FAST_MODE else 'shattered-debug.exe'))
    run([BIN/'gcc.exe', '-o', executable, '@'+str(response),
         '-L'+str(SDL/'lib'), '-L'+str(deps), '-lSDL3', '-lvulkan-1',
         *FFMPEG_LINK, '-lmfplat','-lgdi32','-ldinput8','-ldxguid','-lole32','-lwinmm'])
    if not (BUILD/'SDL3.dll').exists() or not filecmp.cmp(SDL/'bin/SDL3.dll',BUILD/'SDL3.dll',shallow=False):
        shutil.copy2(SDL/'bin/SDL3.dll', BUILD/'SDL3.dll')
    for name in ('avcodec-63.dll','avutil-61.dll','swresample-7.dll','swscale-10.dll'):
        source, target = FFMPEG/'bin'/name, BUILD/name
        if not target.exists() or not filecmp.cmp(source,target,shallow=False):
            shutil.copy2(source,target)
    licenses=BUILD/'licenses';licenses.mkdir(exist_ok=True)
    shutil.copy2(FFMPEG/'LICENSE.txt',licenses/'FFmpeg-LGPL-3.0.txt')
    shutil.copy2(RT/'gpu_sdl3vk/shaders/fsr1/LICENSE.txt',licenses/'FidelityFX-FSR-MIT.txt')
    shutil.copy2(ROOT/'CREDITS.md',licenses/'CREDITS.md')
    shutil.copytree(ROOT/'tools/psp-recompilation-project/font', BUILD/'font', dirs_exist_ok=True)
    shutil.copytree(ROOT/'tools/psp-recompilation-project/assets', BUILD/'assets', dirs_exist_ok=True)
    print('Built',executable)

if __name__ == '__main__':
    main()
