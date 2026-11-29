**WARNING: AI ASSISTED PROJECT (CHATGPT CODEX)**

# Silent Hill Shattered Memories Recomp

An experimental Windows x64 recompilation of the **PSP USA version of Silent Hill Shattered Memories**, using a native Vulkan renderer and PC controls.

**You must own a legitimate copy of the game and supply a dump made from your own copy. The supported edition is PSP USA `ULUS10450`, version `1.00`.** Extract that dump locally before preparing and compiling the port. A PS2 or Wii dump cannot be used with this profile.

This repository contains the recompilation tools, project source, runtime patches and tests. Game files, decrypted executables, translated game code, texture packs, upscaled movies, personal saves and compiled game executables are generated or supplied locally. Keep those files on your PC when contributing.

**This is a development build. The full campaign has not been validated. The 120 FPS mode is experimental and has reported timing problems, including faster movement, scenes and dialogue. Some advanced graphics features are implemented but still need hardware or in-game validation.** See [Current status and limitations](#current-status-and-limitations) before playing.

## Build through the Windows app

`ShatteredMemoriesBuilder.exe` provides a window for selecting an extracted dump or an uncompressed PSP UMD `.iso` and choosing a new output folder. Confirm that the dump comes from your own legitimate copy, then choose **Build game**. The builder validates the USA `ULUS10450` disc and version `1.00` before compilation.

The standalone app includes Python and the project source snapshot. It downloads a checksum-verified portable Git and the pinned compiler/runtime dependencies automatically. Git and Python installations are optional when using this packaged app. Windows and a working Vulkan driver are still required. The first build needs internet access, several gigabytes of free space and several minutes for translation and compilation.

When finished, open **Silent Hill Shattered Memories.exe** in the generated folder or choose **Play game** in the builder. The folder contains `game/` with your locally copied/extracted dump, `runtime/` with the compiled game and libraries, the launcher, build information and license notices. Keep that folder together. Saves and PC settings are created under `runtime/`. The original input dump is read without modification.

Choose a new, nonexistent output directory. The builder publishes the completed directory after all stages succeed. A failed or cancelled build retains its log, cache and an unfinished staging folder when one has been created. The full logs are available through **Open log**. The cache normally lives under `%LOCALAPPDATA%/ShatteredMemRecompBuilder/` and is reused for subsequent builds of the same source snapshot. Compressed CSO images need to be decompressed to ISO first.

To package the builder from source, use the pinned PyInstaller version from `tools.lock.json`.

```powershell
python -m venv build/builder-tools
.\build\builder-tools\Scripts\python.exe -m pip install pyinstaller==6.22.3
.\build\builder-tools\Scripts\python.exe scripts/package_builder.py
```

The result is `build/builder/ShatteredMemoriesBuilder.exe`. Its embedded `project.zip` contains code and notices, with game resources and local generated outputs excluded. The builder's source and packaging script are tracked in this repository. Build the executable locally when using a source checkout.

## Command-line build requirements

- Windows 10 or 11, x64.
- A Vulkan-capable GPU with its driver and Vulkan loader installed. Development and local testing have used a GeForce RTX 3060 and Ryzen 7 5800X. Performance on other hardware is unverified.
- Git and Python 3.10 or newer, available from PowerShell.
- Internet access for the pinned build dependencies.
- Your own extracted PSP USA `ULUS10450` dump, including its original executable and data files.
- Disk space for the dump, dependencies, generated C, build objects and any optional texture dumps. The first translation produces approximately 220 MB of C source.

## Build from your own game dump

Clone this repository and open PowerShell in its directory. For this private repository, GitHub authentication and repository access are required.

```powershell
git clone https://github.com/Fantasy003/SHSMPSP-recomp.git
cd SHSMPSP-recomp
```

Extract the contents of your own game dump into the following directory at the repository root. Preserve its filenames and directory structure.

```text
SHSMPSP-recomp/
  scripts/
  src/
  patches/
  run.ps1
  Silent Hill - Shattered Memories (USA)/
    PSP_GAME/
      PARAM.SFO
      SYSDIR/
        EBOOT.BIN
      USRDIR/
        ...all original game data...
```

The preparation script reads this extracted directory. Extract your ISO before running it. A missing or different-region `PARAM.SFO` prevents preparation.

Run these steps in order.

```powershell
python scripts/bootstrap.py
python scripts/prepare.py
python scripts/build.py
```

`bootstrap.py` downloads the dependencies listed in `tools.lock.json`, checks their revisions or SHA-256 hashes and applies the patches in `patches/`. It places the compiler, SDL3, FFmpeg and other dependencies inside `tools/`.

`prepare.py` checks the disc ID, decrypts your local `EBOOT.BIN`, loads and relocates its PRX image, identifies imports and generates C functions from the game's Allegrex instructions. It records the input hashes, entry point, global pointer and tool revisions in `build/shattered/manifest.json`.

`build.py` injects this profile's PC-specific hooks, splits the generated functions into compilation units, compiles them with the runtime and links `build/shattered/shattered.exe`. It also copies the runtime DLLs, replacement system fonts, support assets and dependency notices into the build directory. The first build can take several minutes. Later builds reuse unchanged objects.

All preparation output is written under `build/`. Preserve the extracted game directory for runtime asset reads.

## Launch

From the repository root, use the launcher.

```powershell
.\run.ps1
```

The launcher supplies the relocated game image, entry point, register initialization and disc paths expected by the executable. Running `shattered.exe` without those arguments prints the development driver's usage message. Launch through `run.ps1` for normal play.

Open the PC settings through the window's **Options** menu, or use these shortcuts.

- **F10** opens **Video (PC)**.
- **F11** opens **Controls**.
- **F9** opens **Language** for the PC settings windows.

The PC windows support English and Spanish. The game's own language is selected separately through its original menu and remains limited to the languages present in your dump.

## How the port works

### CPU translation and PSP services

The recompiler translates the PSP executable's Allegrex MIPS instructions into C functions, including VFPU operations. A Windows compiler turns those functions into x64 code. The runtime maintains the guest register state and PSP address space, dispatches translated calls and implements the PSP services used by the game.

Those services include cooperative threads, synchronization, display timing, controller input, file access, utility dialogs and a virtual Memory Stick. The runtime reads the original resources from the extracted game. Missing instructions or services can still interrupt a session.

The profile also inserts hooks at checked instruction addresses for PC input, camera projection, flashlight aiming, optional character posing and frame timing. These addresses are tied to the supported USA executable.

### Rendering and lighting

The game submits PSP GE command lists. The runtime decodes their vertices, materials, textures and render state, then draws through SDL3 and Vulkan. It tracks PSP framebuffer formats, render-to-texture surfaces, depth, stencil, palette reads and CPU/GPU synchronization so the original game's multipass effects can work.

The flashlight, dynamic occlusion, projected shadows, phone, ghost masks and transitions depend on those passes. They have received targeted fixes and regression tests. Different scenes can still expose incomplete rendering behavior.

Internal resolution and output resolution are separate. Internal rendering can be selected from PSP resolution through **1920x1080**, **2560x1440** and **3840x2160**. Windowed, borderless fullscreen and exclusive fullscreen modes are available. Borderless mode follows the desktop resolution.

### Audio and movies

The runtime decodes ATRAC3/ATRAC3+ through FFmpeg and mixes PSP audio into a Windows stereo output stream. Original PSMF movies use the media runtime and Windows Media Foundation H.264 decoding. Movie audio is demultiplexed and decoded locally.

Audio has been confirmed working in tested sessions. Heavy frame-time spikes can still cause audible interruptions. The optional HD movie reader and restoration script are development tools. A normal build plays the original movies from your dump.

### Frame timing

The **30** and **60 FPS** selections cap presentation. The **120 FPS** selection also enables extra input and game/render updates between PSP display interrupts during eligible free gameplay. Its timing hooks allow the main simulation to use shorter elapsed intervals.

Menus, scripted cameras, fixed-step sections and detected in-engine cinematics retain PSP timing. A cinematic start/stop guard is included in this source snapshot, but its effectiveness against the reported psychologist scene in save G has not been confirmed. Other per-update game logic can still run too quickly.

**Use 60 FPS for a playthrough while 120 FPS timing remains under development. A 120 FPS menu selection does not guarantee correct game speed or sustained 120 rendered frames.** Sustained 50-60 FPS with the flashlight throughout the campaign is also an optimization target.

## Controls

Use **Controls / F11** to select keyboard and mouse or a controller, remap inputs, choose controller icons, invert the vertical mouse axis and show or hide the Windows cursor over the game.

The default keyboard mappings include the following.

- **WASD** moves Harry. Arrow keys provide the PSP directional pad.
- **E** or **left mouse button** performs the primary interaction.
- **Right mouse button** focuses.
- **Q** provides the circle action, **Space / Shift** the square action and **F** the triangle action.
- **Ctrl** and **R** provide the shoulder-button actions.
- **Enter** provides Start and **Tab** provides Select.
- **Escape** closes the game window.

During hand/cursor interactions, move the mouse to move the hand. Hold left click or your interaction binding to grab and manipulate an object. In supported scenes that allow looking around, the mouse controls the camera directly.

During free gameplay, the flashlight follows the mouse pointer. With a controller selected, the left stick moves Harry and the right stick aims the flashlight or looks around in supported guided scenes. **Controller icons** switches between Xbox and PlayStation/PSP layouts. Action and enemy-grab prompts are regenerated for the selected device and bindings.

These adaptations use the PSP game logic. Individual scripted interactions and controller models still need wider testing.

## Video options

**Video (PC) / F10** exposes the following settings. Availability can depend on the GPU and display.

- **Resolution and display mode** select internal rendering, output size, windowed mode, borderless fullscreen or exclusive fullscreen. Internal resolution changes require a restart.
- **VSync** supports automatic, enabled and disabled modes. Vulkan selects from the presentation modes supported by the driver and display.
- **Antialiasing** offers Off, Spatial, FXAA, TAA and MSAA 4x. TAA accumulates jittered gameplay frames and can produce ghosting. MSAA covers eligible opaque geometry. PSP mask, shadow and framebuffer-dependent passes retain their required coverage rules.
- **FSR Upscaler** uses AMD FidelityFX **FSR 1 EASU** when the internal image is smaller than the visible output. FSR 3/3.1, temporal FSR and frame generation are unimplemented.
- **Sharpness** and **Bloom** process the final image and can affect text and UI.
- **Anisotropic filtering** offers up to 16x for eligible linearly filtered world textures. It requires a restart.
- **Texture quality** provides Original, Low and High. Low reduces eligible opaque 3D texture dimensions. High changes their filtering. Higher-resolution replacements are controlled separately through HD Textures.
- **Shadows**, **Soften shadows** and **Tape grain** control projected flashlight shadows, their edge filter and the game's original noise overlay. Shadow smoothing is approximate.
- **HDR10** outputs BT.2020/PQ with a 200-nit reference white when Windows and Vulkan expose HDR10 on the selected display. It converts the original image to an HDR output signal. End-to-end HDR10 display validation is pending, and unavailable output falls back to SDR.
- **SSAO / SSAO+** use scene depth to darken contacts. SSAO+ takes additional samples. Both are experimental and may produce halos, incorrect occlusion or extra GPU cost.
- **FOV** expands the gameplay view from the original setting at 0% to the maximum configured expansion at 100%.
- **Ultrawide** expands the horizontal gameplay camera. Output sizes include 2560x1080, 3440x1440, 3840x1600, 5120x1440, 5120x2160 and 7680x2160. Menus, movies and interactive close-ups retain their intended aspect ratio. Scripted camera transitions still need validation.
- **Draw distance** adjusts the gameplay camera's far plane to 72%, 100% or 135% of its original distance. Geometry-detail switching remains controlled by the original engine.
- **Flashlight pose** lets Harry's head and arm follow the beam, and **Ground snow** adds temporary ground flakes. Both are optional experimental effects, disabled by default.

Settings are saved in `build/shattered/video.ini`. Controls and PC-window language are saved in `build/shattered/controls.ini`. Texture quality, generated pack scale and anisotropic filtering are loaded for the session and require restarting to take effect.

## Generate your own HD textures

The **Texture Upscaler** builds replacements locally from textures encountered while playing your own dump.

1. Open **Video (PC)**, then **Texture Upscaler**.
2. Choose **2x**, **3x** or **4x** and enable **Dump new textures while playing**.
3. Apply the upscaler settings and the video settings.
4. Play the locations whose textures you want to capture. A background worker writes original DDS textures and creates larger versions using cubic resizing.
5. Reopen Texture Upscaler to inspect progress. After processing, enable **HD Textures**, apply and restart to load the selected scale.

Original captures are stored in `build/shattered/texture_packs/dump/`. Generated replacements go into `texture_packs/2x/`, `3x/` or `4x/` below that build directory. Changing scale reuses existing captures. HD Textures can be disabled to return to the original textures.

Coverage depends on the locations and variants encountered. Masks and other textures requiring exact PSP values are preserved. A larger resized texture can still have limited detail, and 4x increases memory use substantially. The integrated builder uses cubic resizing. Separate Real-ESRGAN restoration scripts are developer tools with additional dependencies and, for the legacy texture script, a local development catalog.

The repository provides source for the builder and replacement loader. Supply and generate texture data locally. The earlier PS2-pack adaptation and upscaled cinematic outputs remain outside the repository.

## Current status and limitations

- **Tested in selected sessions** — startup, profile creation/selection, persistent saves, playable 3D scenes, keyboard/mouse interaction, controller paths, high internal resolutions, audio and several flashlight/shadow effects.
- **120 FPS remains experimental** — accelerated movement, cutscenes and dialogue have been reported. Timing fixes are incomplete and the psychologist/save-G case requires verification.
- **Performance varies** — the flashlight, geometry processing and framebuffer-dependent effects can cause substantial drops. Full-playthrough minimums of 60 or 120 FPS have not been established.
- **Graphics remain under development** — lighting, ghost effects, surface synchronization and texture replacement have had scene-dependent defects. Automated pixel tests cover specific cases.
- **Advanced features need validation** — HDR10 on an actual HDR display, TAA, MSAA, SSAO/SSAO+, ultrawide transitions, draw distance and the optional posing/snow effects need broader testing.
- **Platform and region coverage is limited** — the supported build path targets Windows x64 and USA PSP `ULUS10450`. Linux, macOS, other regions and other console releases are unsupported by this profile.
- **Real-console save import is unverified** — the virtual Memory Stick stores data locally without the PSP's secure-save encryption.
- **Campaign compatibility is incomplete** — crashes, missing services and interaction regressions can still occur. Back up saves before experimenting with new source revisions.

An option appearing in the menu indicates that a code path exists. Its gameplay correctness, hardware support and performance must still be verified where noted above.

## Saves and troubleshooting

Saves live in `build/shattered/memstick/PSP/SAVEDATA/`. Keep a backup of that directory when rebuilding or changing branches. A build normally reuses it.

To enable detailed runtime logging, run the launcher with diagnostics.

```powershell
.\run.ps1 -Diagnostic
```

Inspect `build/shattered/runtime.log`, `runtime-out.log`, `runtime-exit.txt` and `run-frames.csv`. The previous runtime log is preserved as `runtime-previous.log` at launch. Frame logs measure presentation intervals and need scene context to interpret them.

If preparation fails, check the extracted directory and disc ID first. If the executable prints `usage: driver`, launch with `run.ps1`. If a dependency download fails its hash check, inspect the file in `tools/downloads/` before retrying. If the game crashes or renders incorrectly, report the source revision, scene, internal/output resolution, graphics settings and relevant log excerpt.

When sharing a bug report, review logs for personal paths. Supply a description and technical diagnostics rather than uploading game files or saves.

## Development and tests

The project builds on sal063's PSP recompilation toolkit. Local changes are distributed as patches against the revision pinned in `tools.lock.json`. Project-specific HLE, media, input, graphics options and texture-pack support live in `src/`. The supported-game preparation and build scripts live in `scripts/`.

After bootstrap, preparation and compilation, the development checks include the following.

```powershell
python scripts/test_codegen.py
python scripts/test_runtime.py
python scripts/test_disc.py
python scripts/test_callbacks.py
python scripts/test_memory.py
python scripts/test_memory_stick.py
python scripts/test_gpu.py
python scripts/test_ge_transform.py
python scripts/test_atrac.py
python scripts/test_movie_audio.py
python scripts/test_audio_output.py
python scripts/test_audio_feeder.py
python scripts/test_sas.py
python scripts/test_video.py
python scripts/test_input.py
python tests/test_builder.py
python scripts/test_launcher.py
```

The tests exercise translation, PSP services, framebuffer and lighting cases, media decode and input. Some require Vulkan, Windows media support, an interactive window or your prepared local game. Passing them covers those specific regressions and still leaves full-campaign validation pending.

`python scripts/probe.py --seconds 20` produces a timed diagnostic run. To rebuild shader modules after editing GLSL, use `python scripts/compile_shaders.py` and update the runtime patch to carry the changes.

## Credits and license

This project relies on the work of the following authors and communities.

- **sal063 and the PSP-recompilation-project contributors** for the static recompiler, PSP runtime and SDL3/Vulkan rendering foundation. [PSP-recompilation-project](https://github.com/sal063/PSP-recompilation-project)
- **Henrik Rydgård and the PPSSPP contributors** for PSP service implementations, media/font/VFPU code and GE behavior used directly or as a reference through the toolkit and local adaptations. [PPSSPP](https://github.com/hrydgard/ppsspp)
- **sp00nznet and psprecomp contributors**, **John-K and pspdecrypt/libkirk contributors**, **SDL contributors**, **Khronos contributors**, **Chris Wellons and w64devkit contributors**, and **FFmpeg/BtbN contributors** for supporting analysis, executable preparation, window/input, graphics headers, build tools and media decoding. [Detailed credits](CREDITS.md)
- **AMD and FidelityFX FSR contributors** for the EASU upscaler and its shader sources. [FidelityFX FSR 1](https://github.com/GPUOpen-Effects/FidelityFX-FSR)
- **Xintao Wang and the Real-ESRGAN/ncnn contributors** for tools used by optional local restoration workflows. [Real-ESRGAN](https://github.com/xinntao/Real-ESRGAN), [Real-ESRGAN-ncnn-vulkan](https://github.com/xinntao/Real-ESRGAN-ncnn-vulkan)
- **Santiago Quiroz / santiquiroz and Gears of War 2 PC port contributors** for the user-side texture dumping/building workflow and PC-options ideas consulted during this project's development. [Project](https://github.com/santiquiroz/gears-of-war-2-pc-port), [Texture-pack workflow](https://github.com/santiquiroz/gears-of-war-2-pc-port/blob/master/docs/TEXTURE_PACKS.md)
- **Climax Studios, Konami and the original game's artists, programmers, writers, performers and other contributors** for Silent Hill Shattered Memories and its assets. Their game content is supplied by each user through their own dump.

Project scripts and local runtime patches are offered under **GPL-2.0-or-later**, with third-party notices preserved. Separately downloaded tools and libraries retain their own licenses. The software license applies to the code and grants no rights to the original game's content. See [LICENSE](LICENSE) and [CREDITS.md](CREDITS.md) for component details and attribution.
