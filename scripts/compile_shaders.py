"""Regenerate the embedded Vulkan fragment and compute modules."""
from pathlib import Path
import struct
import subprocess
import tempfile


def main():
    root = Path(__file__).resolve().parents[1]
    gpu = root / 'tools/psp-recompilation-project/src/rt/gpu_sdl3vk'
    compiler = root / 'tools/glslang/bin/glslang.exe'
    variants = (
        ('psp.frag', 'psp_frag.inc', []),
        ('psp.frag', 'psp_frag_dual.inc', ['-DSH_DUAL_SRC=1']),
        ('psp_reformat.comp', 'psp_reformat.inc', []),
        ('psp_post.comp', 'psp_post.inc', []),
        ('psp_fsr.comp', 'psp_fsr.inc', []),
        ('psp_hdr.comp', 'psp_hdr.inc', []),
        ('psp_taa.comp', 'psp_taa.inc', []),
        ('psp_msaa.vert', 'psp_msaa_vert.inc', []),
        ('psp_msaa.frag', 'psp_msaa_frag.inc', []),
        ('psp_ao.comp', 'psp_ao.inc', []),
    )
    with tempfile.TemporaryDirectory() as directory:
        spv = Path(directory) / 'shader.spv'
        for source, include, defines in variants:
            subprocess.run([str(compiler), '-V', *defines, str(gpu / 'shaders' / source),
                            '-o', str(spv)], check=True)
            words = [f'0x{word:08x}' for word, in struct.iter_unpack('<I', spv.read_bytes())]
            lines = ['    ' + ', '.join(words[i:i+8]) + ',' for i in range(0, len(words), 8)]
            result = '{\n' + '\n'.join(lines) + '\n}\n'
            target = gpu / include
            if not target.exists() or target.read_text() != result:
                target.write_text(result, newline='\n')


if __name__ == '__main__':
    main()
