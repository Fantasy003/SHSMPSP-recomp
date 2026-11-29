"""Prepare the user's extracted USA disc without changing any original files."""
from pathlib import Path
import hashlib
import json
import struct
import subprocess
import argparse

from game_dump import extracted_root, read_sfo
from python_runtime import python_command

ROOT = Path(__file__).resolve().parents[1]
DISC = ROOT / 'Silent Hill - Shattered Memories (USA)'
BUILD = ROOT / 'build/shattered'
TOOLKIT = ROOT / 'tools/psp-recompilation-project'
BASE = 0x08804000

def run(*args, log=None):
    import os
    environment = dict(os.environ)
    if log:
        environment['SH_SCRIPT_LOG'] = str(log.resolve())
    with log.open('w', encoding='utf-8') if log else open(__import__('os').devnull, 'w') as out:
        subprocess.run([str(a) for a in args], check=True, cwd=ROOT,
                       env=environment, stdout=out if log else None, stderr=subprocess.STDOUT)

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--disc', type=Path, default=DISC, help='Extracted PSP dump directory')
    disc = extracted_root(parser.parse_args().disc)
    BUILD.mkdir(parents=True, exist_ok=True)
    fields = read_sfo((disc/'PSP_GAME/PARAM.SFO').read_bytes())
    encrypted = disc/'PSP_GAME/SYSDIR/EBOOT.BIN'
    elf = BUILD/'eboot.elf'
    run(ROOT/'tools/pspdecrypt-bin/pspdecrypt.exe', '-o', elf, encrypted, log=BUILD/'decrypt.log')
    data = elf.read_bytes()
    if data[:6] != b'\x7fELF\x01\x01':
        raise ValueError('Expected decrypted little-endian ELF32')
    entry = BASE + struct.unpack_from('<I', data, 24)[0]
    for script, args in [
        ('prxload', [elf, hex(BASE), '--out='+str(BUILD/'shattered_image.bin')]),
        ('imports', [elf, hex(BASE), '--toml='+str(BUILD/'shattered_imports.toml')]),
        ('codegen', [elf, BUILD/'shattered_recomp.c', '--base='+hex(BASE)]),
    ]:
        run(*python_command(TOOLKIT/'tools'/f'{script}.py', *args), log=BUILD/f'{script}.log')
    # SceModuleInfo's address comes from the ELF section table, not the encrypted header.
    shoff = struct.unpack_from('<I', data, 32)[0]
    entsize, count, names_index = struct.unpack_from('<3H', data, 46)
    sections = [struct.unpack_from('<10I', data, shoff+i*entsize) for i in range(count)]
    names_section = sections[names_index]
    names = data[names_section[4]:names_section[4]+names_section[5]]
    module = next(s for s in sections if b'sceModuleInfo' in names[s[0]:names.index(0,s[0])])
    image = (BUILD/'shattered_image.bin').read_bytes()
    gp = struct.unpack_from('<I', image, module[3]+32)[0]
    (BUILD/'boot.init').write_text(f'# init r28={gp:08x} r29=09fff000 r4=00000000 r5=00000000\n')
    provenance = {}
    for name in ['psp-recompilation-project','psprecomp','pspdecrypt','Vulkan-Headers']:
        provenance[name] = subprocess.check_output(['git','-C',str(ROOT/'tools'/name),'rev-parse','HEAD'],text=True).strip()
    manifest = dict(disc=fields, base=hex(BASE), entry=hex(entry), gp=hex(gp),
                    eboot_sha256=hashlib.sha256(encrypted.read_bytes()).hexdigest(),
                    elf_sha256=hashlib.sha256(data).hexdigest(), sources=provenance)
    (BUILD/'manifest.json').write_text(json.dumps(manifest, indent=2))
    print(f'Prepared {fields["DISC_ID"]}: entry={entry:#010x}, gp={gp:#010x}')

if __name__ == '__main__':
    main()
