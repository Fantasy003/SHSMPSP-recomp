# Credits and third-party notices

Silent Hill Shattered Memories Recomp adapts existing tools and implementations for the PSP USA `ULUS10450` release. Runtime, rendering, media, fonts and instruction behavior depend on substantial upstream work.

## Original game

Credit belongs to **Climax Studios**, **Konami** and everyone credited in the original Silent Hill Shattered Memories for its code, artwork, animation, music, dialogue and performances. Users supply those resources from a dump of their own legitimate copy.

## Recompiler and runtime

- **sal063 and PSP-recompilation-project contributors** provide the MIPS-to-C generator, runtime, PSP service foundation and SDL3/Vulkan renderer. The dependency is pinned to commit `da17b0e1db209206a407d097d132201e516e3855` and licensed GPL-2.0-or-later. Its upstream `CREDITS.md` describes additional provenance, contributors and AI-assisted development. The local adaptations are distributed in `patches/`. [PSP-recompilation-project](https://github.com/sal063/PSP-recompilation-project/tree/da17b0e1db209206a407d097d132201e516e3855), [upstream credits](https://github.com/sal063/PSP-recompilation-project/blob/da17b0e1db209206a407d097d132201e516e3855/CREDITS.md)
- **Henrik Rydgård and the PPSSPP contributors** provide code and behavior inherited through the toolkit and consulted for local adaptations. Covered areas include MPEG/PSMF services, font parsing and replacement fonts, VFPU semantics and tables, kernel/HLE behavior, controller and display timing, GE vertex decoding, texture/palette rules, lighting, depth and stencil. The referenced and derived components carry GPL-2.0-or-later notices. [PPSSPP](https://github.com/hrydgard/ppsspp)
- Local audio work draws on PPSSPP's `Core/Util/AtracTrack`, `Core/HLE/AtracCtx`, `Core/HW/MpegDemux` and `Core/HW/SasAudio` for RIFF/fact/smpl parsing, loops, audio stream accounting and resampling. Local graphics work uses `GPU/Common/VertexDecoderCommon`, `GPU/Software/TransformUnit.cpp` and `GPU/Software/DrawPixel.cpp` as references for morph targets, projected texture coordinates and stencil behavior. [PPSSPP source](https://github.com/hrydgard/ppsspp/tree/master)
- **sp00nznet and psprecomp contributors** provide auxiliary ELF/PRX analysis tooling, under MIT. The pinned revision is recorded in `tools.lock.json`. [psprecomp](https://github.com/sp00nznet/psprecomp)
- **John-K and the pspdecrypt/libkirk contributors** provide local PSP executable decryption. pspdecrypt carries GPL-3.0 terms in `LICENSE.TXT` and preserves its component credits. It is invoked as a separate preparation tool. [pspdecrypt](https://github.com/John-K/pspdecrypt)

## Rendering, windowing and build tools

- **Sam Lantinga and the SDL contributors** provide SDL3 windowing, Vulkan integration, gamepads, input and worker primitives, under the zlib license. [SDL](https://github.com/libsdl-org/SDL)
- **The Khronos Group and contributors** provide Vulkan headers and glslang for compiling GLSL into SPIR-V. Vulkan-Headers carries Apache-2.0/MIT terms according to its component files. glslang has its own collection of license notices. [Vulkan-Headers](https://github.com/KhronosGroup/Vulkan-Headers), [glslang](https://github.com/KhronosGroup/glslang)
- **Advanced Micro Devices and FidelityFX FSR contributors** provide FSR 1's EASU implementation. The included `ffx_a.h`, `ffx_fsr1.h` and license are taken from revision `a21ffb8f6c13233ba336352bdff293894c706575`, under MIT. Embedded notices also credit **Michal Drobot** for concepts used in floating-point approximations. These shader sources and their notices are preserved in the runtime patch. [FidelityFX FSR 1](https://github.com/GPUOpen-Effects/FidelityFX-FSR/tree/a21ffb8f6c13233ba336352bdff293894c706575)
- **Chris Wellons / skeeto and w64devkit contributors**, together with GCC, binutils and mingw-w64 contributors, provide the portable compiler toolchain. Each bundled component retains its license. [w64devkit](https://github.com/skeeto/w64devkit)
- **Microsoft** provides Windows APIs used for Media Foundation H.264 decoding, audio output and native settings windows.

## Media decoding and optional restoration

- **FFmpeg contributors** provide ATRAC3/ATRAC3+ decoding, resampling, image scaling and optional HD-movie frame decoding. The runtime dynamically links `avcodec`, `avutil`, `swresample` and `swscale`. The pinned download is the **FFmpeg-Builds shared LGPL build**, revision `4811625b5f`, from the retained October 31, 2026 autobuild. Its archive supplies LGPL-3.0-or-later notices. Bootstrap verifies the archive hash. The build project was previously hosted under BtbN's account. [FFmpeg](https://ffmpeg.org/), [FFmpeg-Builds](https://github.com/FFmpeg-Builds/FFmpeg-Builds), [pinned build](https://github.com/FFmpeg-Builds/FFmpeg-Builds/releases/tag/autobuild-2026-10-31-12-59)
- **Xintao Wang and Real-ESRGAN contributors** provide the optional neural-restoration tools and models used in local development workflows. The Python project uses BSD-3-Clause terms. The ncnn/Vulkan executable has its own MIT license and depends on **Tencent/ncnn**, under BSD-3-Clause. Model and component notices must accompany separately obtained tools. [Real-ESRGAN](https://github.com/xinntao/Real-ESRGAN), [Real-ESRGAN-ncnn-vulkan](https://github.com/xinntao/Real-ESRGAN-ncnn-vulkan), [ncnn](https://github.com/Tencent/ncnn)
- **NumPy and Pillow contributors** provide array processing and image manipulation used by the optional developer restoration script. Their licenses are BSD-3-Clause and HPND respectively. The integrated in-game texture builder uses cubic scaling implemented in this project. [NumPy](https://numpy.org/), [Pillow](https://python-pillow.org/)

## Standalone builder

- **Python Software Foundation, Python contributors, and Tcl/Tk contributors** provide the interpreter, standard library and native builder window. The packaged app embeds the Python distribution license and notices. [Python](https://www.python.org/), [Tcl/Tk](https://www.tcl.tk/)
- **PyInstaller contributors** provide executable packaging and the bootloader. PyInstaller is GPL-2.0-or-later with its documented bootloader exception. The packaging script embeds its license and exception in `BUILDER-NOTICES.txt`. [PyInstaller](https://pyinstaller.org/)
- **Git for Windows, Git and MSYS2 contributors** provide the portable MinGit distribution downloaded by the builder, with their included component licenses. Its pinned URL and SHA-256 are recorded in the builder section of `tools.lock.json`. [Git for Windows](https://gitforwindows.org/), [Git](https://git-scm.com/), [MSYS2](https://www.msys2.org/)

## Ideas and workflow references

**Santiago Quiroz / santiquiroz and Gears of War 2 PC port contributors** are credited for the player-generated texture-pack workflow and PC-options ideas requested as references for this port. Their documentation describes dumping resources from the user's own game, building local replacements and selecting the result through PC options. This project's implementation uses its PSP/Vulkan pipeline and offers 2x, 3x and 4x local cubic texture scaling. [Gears of War 2 PC port](https://github.com/santiquiroz/gears-of-war-2-pc-port), [texture-pack documentation](https://github.com/santiquiroz/gears-of-war-2-pc-port/blob/master/docs/TEXTURE_PACKS.md)

The **Wii edition of Silent Hill Shattered Memories**, developed by Climax Studios and published by Konami, was the gameplay reference for independent flashlight aiming and accompanying head/arm movement.

## License scope and source provenance

Project scripts and local runtime patches are offered under **GPL-2.0-or-later**, except where a preserved third-party notice specifies other terms. See `LICENSE`. The root GPL-2.0 text is accompanied by this explicit later-version permission.

Each downloaded tool retains its own license. The pspdecrypt tool is run separately, and FFmpeg is dynamically linked. Consult their full license and redistribution terms when distributing those components or a compiled result.

Dependency revisions, archive URLs and SHA-256 hashes are recorded in `tools.lock.json`. Bootstrap retrieves the corresponding source repositories and local dependencies. Runtime modifications, GLSL sources, embedded SPIR-V modules and the FSR MIT notice are carried by `patches/001-shattered-bringup.patch`. The build also copies FFmpeg and FSR notices into `build/shattered/licenses/`.

The original dump, decrypted ELF, relocated image, translated game C, generated texture catalogs, replacement textures, enhanced movies, saves and executables remain local and are excluded from this repository. Earlier experiments used user-supplied texture assets. Those assets and their development catalog are excluded from this source publication at the owner's request.

Development of this adaptation has used **OpenAI Codex/ChatGPT** assistance. Upstream records its own assistance disclosure. Testing and review remain necessary for code produced with that assistance.
