"""Windows UI and worker for creating a game folder from the player's own dump."""

from contextlib import contextmanager
from pathlib import Path
import ctypes
import hashlib
import json
import os
import runpy
import shutil
import socket
import subprocess
import sys
import tempfile
import traceback
import urllib.request
import uuid
import zipfile

from game_dump import IsoDump, copy_extracted, extracted_root
from python_runtime import python_command


GAME_NAME = 'Silent Hill Shattered Memories'
LAUNCHER_NAME = GAME_NAME + '.exe'
SOURCE_ROOT = Path(__file__).resolve().parents[1]


def cache_root():
    return Path(os.environ.get('SH_BUILDER_CACHE',
                               str(Path(os.environ['LOCALAPPDATA']) / 'ShatteredMemRecompBuilder')))


def bundle_path():
    return Path(getattr(sys, '_MEIPASS', SOURCE_ROOT / 'build/builder')) / 'project.zip'


def validate_source(path):
    source = Path(path).resolve()
    if source.is_dir():
        return extracted_root(source)
    if source.suffix.lower() != '.iso':
        raise ValueError('Select an extracted PSP_GAME folder or an uncompressed .iso file.')
    image = IsoDump(source)
    image.validate()
    return source


def validate_output(source, output):
    target = Path(output).resolve()
    if target.exists():
        raise ValueError('The output folder already exists. Choose a new folder name.')
    if source.is_dir() and target.is_relative_to(source):
        raise ValueError('Choose an output folder outside the game dump.')
    cache = cache_root().resolve()
    if target.is_relative_to(cache) or cache.is_relative_to(target):
        raise ValueError('Choose an output folder outside the builder cache.')
    return target


def extract_zip(archive, destination):
    destination = Path(destination).resolve()
    with zipfile.ZipFile(archive) as bundle:
        for member in bundle.infolist():
            target = (destination / member.filename).resolve()
            if not target.is_relative_to(destination) or (member.external_attr >> 16) & 0o170000 == 0o120000:
                raise ValueError('Archive contains an invalid path or filesystem link.')
        bundle.extractall(destination)


def download_tool(item, directory):
    directory.mkdir(parents=True, exist_ok=True)
    target = directory / item['name']
    if target.exists() and hashlib.sha256(target.read_bytes()).hexdigest() == item['sha256']:
        return target
    temporary = directory / (item['name'] + '.' + uuid.uuid4().hex + '.partial')
    print('Downloading ' + item['name'], flush=True)
    urllib.request.urlretrieve(item['url'], temporary)
    if hashlib.sha256(temporary.read_bytes()).hexdigest() != item['sha256']:
        raise ValueError('Download checksum mismatch for ' + item['name'])
    temporary.replace(target)
    return target


@contextmanager
def build_lock(cache):
    import msvcrt
    cache.mkdir(parents=True, exist_ok=True)
    with (cache / 'builder.lock').open('a+b') as handle:
        if not handle.tell():
            handle.write(b'0')
            handle.flush()
        handle.seek(0)
        try:
            msvcrt.locking(handle.fileno(), msvcrt.LK_NBLCK, 1)
        except OSError:
            raise RuntimeError('Another builder is using this cache. Wait for it to finish.') from None
        try:
            yield
        finally:
            handle.seek(0)
            msvcrt.locking(handle.fileno(), msvcrt.LK_UNLCK, 1)


def execute(command, cwd, environment):
    subprocess.run(list(map(str, command)), cwd=cwd, env=environment,
                   check=True, creationflags=subprocess.CREATE_NO_WINDOW)


def create_launcher(workspace, destination, manifest, environment):
    generated = workspace / 'build/launcher'
    generated.mkdir(parents=True, exist_ok=True)
    base, entry = (hex(int(manifest[key], 16)) for key in ('base', 'entry'))
    (generated / 'launcher_config.h').write_text(
        '#define SH_LAUNCH_BASE L"' + base + '"\n' +
        '#define SH_LAUNCH_ENTRY L"' + entry + '"\n', encoding='ascii')
    execute([workspace / 'tools/w64devkit/bin/gcc.exe', '-O2', '-municode', '-mwindows',
             '-Wl,--stack,4194304', '-I' + str(generated), workspace / 'src/pc_launcher.c',
             '-o', destination / LAUNCHER_NAME], workspace, environment)


def package_game(workspace, staging, source_hash, environment):
    built = workspace / 'build/shattered'
    runtime = staging / 'runtime'
    runtime.mkdir()
    for name in ('shattered.exe', 'shattered_image.bin', 'boot.init', 'manifest.json',
                 'SDL3.dll', 'avcodec-63.dll', 'avutil-61.dll', 'swresample-7.dll', 'swscale-10.dll'):
        shutil.copy2(built / name, runtime / name)
    for name in ('font', 'assets', 'licenses'):
        shutil.copytree(built / name, runtime / name)
    for name in ('LICENSE', 'CREDITS.md'):
        shutil.copy2(workspace / name, staging / name)
    manifest = json.loads((built / 'manifest.json').read_text())
    create_launcher(workspace, staging, manifest, environment)
    (staging / 'build-info.json').write_text(json.dumps(
        {'source_sha256': source_hash, 'disc': manifest['disc'],
         'eboot_sha256': manifest['eboot_sha256']}, indent=2) + '\n')
    (staging / 'PLAY.txt').write_text(
        'Open ' + LAUNCHER_NAME + ' to play. Keep this folder together.\n\n'
        'PC options: F10 Video, F11 Controls, F9 Language.\n'
        '120 FPS and advanced graphics features are experimental. Start with 60 FPS.\n'
        'Saves: runtime/memstick/PSP/SAVEDATA/\n'
        'Settings: runtime/video.ini and runtime/controls.ini\n'
        'Logs: runtime/runtime.log and runtime/runtime-exit.txt\n\n'
        'This folder was built locally from your own game dump.\n', encoding='utf-8')


def build_game(job):
    socket.setdefaulttimeout(60)
    source = validate_source(job['source'])
    destination = validate_output(source, job['output'])
    archive = Path(job.get('bundle', bundle_path())).resolve()
    source_hash = hashlib.sha256(archive.read_bytes()).hexdigest()
    cache = cache_root().resolve()
    with build_lock(cache):
        workspace = cache / 'workspaces' / source_hash[:20]
        workspace.mkdir(parents=True, exist_ok=True)
        extract_zip(archive, workspace)
        lock = json.loads((workspace / 'tools.lock.json').read_text())
        print('STAGE Preparing build tools', flush=True)
        git = cache / 'git' / lock['builder']['git']['sha256'][:16]
        if not (git / 'cmd/git.exe').is_file():
            downloaded = download_tool(lock['builder']['git'], cache / 'downloads')
            extract_zip(downloaded, git)
        environment = dict(os.environ, PATH=str(git / 'cmd') + os.pathsep + os.environ['PATH'],
                           GIT_TERMINAL_PROMPT='0', GCM_INTERACTIVE='never',
                           PYTHONUNBUFFERED='1', PYTHONIOENCODING='utf-8')
        environment.pop('SH_SCRIPT_LOG', None)
        execute(python_command(workspace / 'scripts/bootstrap.py'), workspace, environment)
        destination.parent.mkdir(parents=True, exist_ok=True)
        staging = Path(tempfile.mkdtemp(prefix='.' + destination.name + '-building-',
                                        dir=destination.parent))
        print('Working output: ' + str(staging), flush=True)
        print('STAGE Copying your game dump', flush=True)
        game = staging / 'game'
        if source.is_dir():
            copy_extracted(source, game)
        else:
            IsoDump(source).extract(game)
        print('STAGE Translating the PSP executable', flush=True)
        execute(python_command(workspace / 'scripts/prepare.py', '--disc', game), workspace, environment)
        print('STAGE Compiling the native game', flush=True)
        execute(python_command(workspace / 'scripts/build.py'), workspace, environment)
        print('STAGE Creating the game launcher', flush=True)
        package_game(workspace, staging, source_hash, environment)
        if destination.exists():
            raise FileExistsError('The output folder was created by another process. Choose a new name.')
        staging.rename(destination)
    print('STAGE Build complete', flush=True)
    return {'output': str(destination), 'launcher': str(destination / LAUNCHER_NAME)}


def redirect_worker_output():
    path = os.environ.get('SH_SCRIPT_LOG') or os.environ.get('SH_BUILDER_LOG')
    if path:
        sys.stdout = open(path, 'a', encoding='utf-8', buffering=1)
        sys.stderr = sys.stdout
    ctypes.windll.kernel32.SetDllDirectoryW(None)


def run_worker(job_file):
    redirect_worker_output()
    job_file = Path(job_file)
    try:
        result = build_game(json.loads(job_file.read_text()))
        code = 0
    except Exception as error:
        traceback.print_exc()
        result = {'error': str(error)}
        code = 1
    result_file = job_file.with_suffix('.result.json')
    temporary = result_file.with_suffix('.tmp')
    temporary.write_text(json.dumps(result, indent=2))
    temporary.replace(result_file)
    return code


def show_window():
    import tkinter as tk
    from tkinter import filedialog, messagebox, scrolledtext, ttk

    window = tk.Tk()
    window.title('Shattered Memories Recomp Builder')
    window.geometry('830x700')
    window.minsize(720, 620)
    window.columnconfigure(0, weight=1)
    window.rowconfigure(0, weight=1)
    panel = ttk.Frame(window, padding=24)
    panel.grid(sticky='nsew')
    panel.columnconfigure(0, weight=1)
    ttk.Label(panel, text='Build your PC game', font=('Segoe UI', 21, 'bold')).grid(sticky='w')
    ttk.Label(panel, text='Silent Hill Shattered Memories · PSP USA ULUS10450 v1.00',
              font=('Segoe UI', 10)).grid(sticky='w', pady=(4, 16))
    ttk.Label(panel, text='Select a dump made from your own legitimate copy of the game.\n'
              'The first build downloads tools and can take several minutes.', justify='left').grid(sticky='w')
    source = tk.StringVar()
    output = tk.StringVar(value=str(Path.home() / 'Games' / GAME_NAME))
    owned = tk.BooleanVar()
    status = tk.StringVar(value='Ready')
    state = {'process': None, 'job': None, 'log': None, 'offset': 0, 'cancelled': False, 'launcher': None}
    controls = []

    def select_folder():
        selected = filedialog.askdirectory(title='Select the extracted game dump or PSP_GAME folder')
        if selected:
            source.set(selected)

    def select_iso():
        selected = filedialog.askopenfilename(title='Select your PSP UMD ISO', filetypes=[('PSP UMD image', '*.iso')])
        if selected:
            source.set(selected)

    def select_output():
        selected = filedialog.askdirectory(title='Select where to create the new game folder')
        if selected:
            output.set(str(Path(selected) / GAME_NAME))

    for row, (label, variable, buttons) in enumerate((
        ('Game dump', source, (('Choose folder', select_folder), ('Choose ISO', select_iso))),
        ('New game folder', output, (('Choose location', select_output),)),
    ), start=3):
        frame = ttk.Frame(panel)
        frame.grid(row=row, sticky='ew', pady=(18, 0))
        frame.columnconfigure(0, weight=1)
        ttk.Label(frame, text=label).grid(row=0, column=0, sticky='w', pady=(0, 5))
        entry = ttk.Entry(frame, textvariable=variable)
        entry.grid(row=1, column=0, sticky='ew')
        controls.append(entry)
        for column, (text, callback) in enumerate(buttons, start=1):
            button = ttk.Button(frame, text=text, command=callback)
            button.grid(row=1, column=column, padx=(8, 0))
            controls.append(button)
    ownership = ttk.Checkbutton(panel, text='I own this copy and am using my own game dump.', variable=owned)
    ownership.grid(row=5, sticky='w', pady=(16, 8))
    controls.append(ownership)
    ttk.Label(panel, text='Experimental build · 120 FPS can accelerate movement and dialogue.\n'
              'Start at 60 FPS. Full-campaign compatibility is still being tested.', foreground='#87540d').grid(
                  row=6, sticky='w', pady=(0, 12))
    ttk.Label(panel, textvariable=status).grid(row=7, sticky='w')
    progress = ttk.Progressbar(panel, mode='indeterminate')
    progress.grid(row=8, sticky='ew', pady=(6, 10))
    log_view = scrolledtext.ScrolledText(panel, height=12, font=('Consolas', 9), state='disabled', wrap='word')
    log_view.grid(row=9, sticky='nsew')
    panel.rowconfigure(9, weight=1)
    actions = ttk.Frame(panel)
    actions.grid(row=10, sticky='ew', pady=(16, 0))
    actions.columnconfigure(0, weight=1)

    def append_log(text):
        log_view.configure(state='normal')
        log_view.insert('end', text)
        log_view.see('end')
        log_view.configure(state='disabled')

    def open_log():
        if state['log']:
            os.startfile(state['log'])

    def play():
        if state['launcher']:
            os.startfile(state['launcher'])

    def cancel():
        process = state['process']
        if process and process.poll() is None:
            state['cancelled'] = True
            status.set('Cancelling the build…')
            subprocess.run(['taskkill', '/PID', str(process.pid), '/T', '/F'],
                           capture_output=True, creationflags=subprocess.CREATE_NO_WINDOW)

    def poll():
        if state['log'] and state['log'].exists():
            with state['log'].open('r', encoding='utf-8', errors='replace') as log:
                log.seek(state['offset'])
                text = log.read()
                state['offset'] = log.tell()
            if text:
                append_log(text)
                stages = [line[6:] for line in text.splitlines() if line.startswith('STAGE ')]
                if stages:
                    status.set(stages[-1])
        process = state['process']
        if process and process.poll() is not None:
            state['process'] = None
            progress.stop()
            for control in controls:
                control.configure(state='normal')
            build_button.configure(state='normal')
            cancel_button.configure(state='disabled')
            result_file = state['job'].with_suffix('.result.json')
            result = json.loads(result_file.read_text()) if result_file.exists() else {}
            if state['cancelled']:
                status.set('Build cancelled. Incomplete files and build logs are kept for diagnosis.')
            elif process.returncode == 0 and result.get('launcher'):
                state['launcher'] = result['launcher']
                play_button.configure(state='normal')
                status.set('Build complete. Your game folder is ready.')
                messagebox.showinfo('Build complete', 'Your game is ready in\n' + result['output'])
            else:
                status.set('Build failed. Open the log for details.')
                messagebox.showerror('Build failed', result.get('error', 'The build stopped unexpectedly.') +
                                     '\n\nFull log\n' + str(state['log']))
        window.after(250, poll)

    def start():
        try:
            if not owned.get():
                raise ValueError('Confirm that the dump comes from your own legitimate game copy.')
            if not source.get().strip() or not output.get().strip():
                raise ValueError('Select a game dump and a new output folder.')
            dump = validate_source(source.get())
            target = validate_output(dump, output.get())
            jobs = cache_root() / 'jobs'
            jobs.mkdir(parents=True, exist_ok=True)
            job = jobs / (uuid.uuid4().hex + '.json')
            job.write_text(json.dumps({'source': str(dump), 'output': str(target)}))
            log = job.with_suffix('.log')
            environment = dict(os.environ, SH_BUILDER_LOG=str(log), PYTHONIOENCODING='utf-8')
            environment.pop('SH_SCRIPT_LOG', None)
            command = [sys.executable, '--job', str(job)] if getattr(sys, 'frozen', False) else [
                sys.executable, str(Path(__file__)), '--job', str(job)]
            with log.open('a', encoding='utf-8') as stream:
                process = subprocess.Popen(command, stdout=stream, stderr=subprocess.STDOUT,
                                           env=environment, creationflags=subprocess.CREATE_NO_WINDOW)
            state.update(process=process, job=job, log=log, offset=0, cancelled=False, launcher=None)
            for control in controls:
                control.configure(state='disabled')
            build_button.configure(state='disabled')
            play_button.configure(state='disabled')
            cancel_button.configure(state='normal')
            log_button.configure(state='normal')
            status.set('Checking the dump and preparing tools…')
            progress.start()
        except Exception as error:
            messagebox.showerror('Cannot start build', str(error))

    log_button = ttk.Button(actions, text='Open log', command=open_log, state='disabled')
    log_button.grid(row=0, column=0, sticky='w')
    play_button = ttk.Button(actions, text='Play game', command=play, state='disabled')
    play_button.grid(row=0, column=1, padx=(8, 0))
    cancel_button = ttk.Button(actions, text='Cancel', command=cancel, state='disabled')
    cancel_button.grid(row=0, column=2, padx=(8, 0))
    build_button = ttk.Button(actions, text='Build game', command=start)
    build_button.grid(row=0, column=3, padx=(8, 0))

    def close():
        if state['process'] and state['process'].poll() is None:
            if not messagebox.askyesno('Cancel build?', 'Cancel the current build and close the builder?'):
                return
            cancel()
        window.destroy()

    window.protocol('WM_DELETE_WINDOW', close)
    window.after(250, poll)
    window.mainloop()


def main():
    if len(sys.argv) > 2 and sys.argv[1] == '--python-script':
        redirect_worker_output()
        script = str(Path(sys.argv[2]).resolve())
        sys.argv = [script, *sys.argv[3:]]
        sys.path.insert(0, str(Path(script).parent))
        runpy.run_path(script, run_name='__main__')
        return 0
    if len(sys.argv) == 3 and sys.argv[1] == '--job':
        return run_worker(sys.argv[2])
    show_window()
    return 0


if __name__ == '__main__':
    sys.exit(main())
