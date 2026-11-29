"""Restore unmatched texture colors from a local PSP dump into Vulkan-ready DDS files."""

import argparse
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
import hashlib
import mmap
from pathlib import Path
import struct
import subprocess
from tempfile import TemporaryDirectory
import zlib

import numpy as np
from PIL import Image, ImageDraw, ImageFilter


ROOT = Path(__file__).resolve().parents[1]
SCALE = 4
PADDING = 8
TEXTURE_DICTIONARY = b'rwID_TEXDICTIONARY\0'
RESTORATIONS = ('psp2x', 'psp4x')
DOOR_SIGN_UPPER = '21810eb1452e6d85f756c87244f51b082acf739f335e8d088af211c657022955'
DOOR_ATLAS = 'a6e8004f90ef5d8b-8e541ca6b5254cee-000061d4.dds'
HALLWAY_SURFACES = (
    'en_it_sw_lwall', 'en_it_sw_lowerwall', 'en_it_sw_wall_corner_n_', 'en_it_sw_windowwall_n_',
    'en_it_sw_ground07', 'en_it_sw_brickfloor02', 'en_it_sw_brickfloor03',
)
TOWN_FACADES = (
    'en_it_brick_shop', 'en_it_brick_mall', 'en_it_brickhouse', 'en_it_whitehouse',
    'en_it_concrete_d0', 'en_it_redwall',
)
LODGE_PANELS = ('en_wo_hl_pinewall_', 'en_wo_hk_pinewall1_', 'en_wo_hb_wallleaking')
LODGE_DETAILS = (
    'en_wo_hl_finepine', 'en_wo_hb_finepine', 'en_wo_hk_wood', 'en_wo_hk_wallledge',
    'en_wo_hl_floorboards', 'en_wo_hl_fboards_stain', 'en_wo_hl_fb_stain', 'en_wo_hl_florb',
    'en_wo_hk_floor', 'en_wo_hk_marble_m', 'en_wo_hl_skirting', 'en_wo_hl_deerhead',
    'en_wo_hk_deerhead', 'en_wo_hl_deerpictures', 'en_wo_hl_plaque', 'en_wo_hl_pictureframe',
)
UTILITY_WALLS = ('en_sc_nc_wall01_', 'en_sc_nc_wall02_h05')
UTILITY_BOX = tuple(f'en_sc_nc_medium_objects_h{i:02d}_' for i in range(4, 9))
CONTINUOUS_SURFACES = HALLWAY_SURFACES + LODGE_PANELS + UTILITY_WALLS


def dictionaries(path):
    with path.open('rb') as source, mmap.mmap(source.fileno(), 0, access=mmap.ACCESS_READ) as archive:
        count = struct.unpack_from('<I', archive, 4)[0]
        for _, offset, size, expanded in struct.iter_unpack('<4I', archive[16:16 + 16*count]):
            if not size or offset + size > len(archive):
                continue
            chunk = archive[offset:offset + size]
            if expanded:
                try:
                    chunk = zlib.decompress(chunk)
                except zlib.error:
                    continue
            cursor = 0
            while (hit := chunk.find(TEXTURE_DICTIONARY, cursor)) >= 0:
                cursor = hit + len(TEXTURE_DICTIONARY)
                start = hit - 44
                if start < 0 or chunk[start:start + 4] != b'\x16\x07\x00\x00':
                    continue
                length = struct.unpack_from('<I', chunk, start + 4)[0]
                metadata = struct.unpack_from('<I', chunk, start + 12)[0]
                rw = start + 20 + metadata
                if rw + 28 > min(len(chunk), start + 12 + length) or chunk[rw:rw+4] != b'\x16\x00\x00\x00':
                    continue
                entries, device = struct.unpack_from('<HH', chunk, rw + 24)
                if device != 9:
                    continue
                pos = rw + 28
                for _ in range(entries):
                    if pos + 196 > len(chunk):
                        break
                    kind, length = struct.unpack_from('<II', chunk, pos)
                    end = pos + 12 + length
                    if kind != 21 or length < 184 or end > len(chunk):
                        break
                    fmt, width, height, bits = struct.unpack_from('<IHHB', chunk, pos + 24)
                    name = chunk[pos + 132:pos + 196].split(b'\0', 1)[0].decode('ascii', errors='replace')
                    yield name, width, height, bits, fmt, chunk[pos + 196:end]
                    pos = end


def decode(width, height, bits, fmt, data):
    if bits not in (4, 8, 16) or min(width, height) < 1 or max(width, height) > 512:
        return None
    palette_bytes = (4 << bits) if bits in (4, 8) else 0
    pitch = max(16, width * bits // 8)
    padded_height = (height + 7) & ~7
    if pitch % 16 or len(data) < palette_bytes + pitch * padded_height:
        return None
    image = np.frombuffer(data, np.uint8, pitch * padded_height, palette_bytes)
    image = image.reshape(padded_height//8, pitch//16, 8, 16).transpose(0, 2, 1, 3)
    image = image.reshape(padded_height, pitch)[:height]
    if bits == 4:
        indices = np.empty((height, pitch * 2), dtype=np.uint8)
        indices[:, ::2] = image & 15
        indices[:, 1::2] = image >> 4
        return np.frombuffer(data, np.uint8, palette_bytes).reshape(-1, 4)[indices[:, :width]]
    if bits == 8:
        return np.frombuffer(data, np.uint8, palette_bytes).reshape(-1, 4)[image[:, :width]]
    words = image[:, :width*2].copy().view('<u2').reshape(height, width)
    if fmt & 0xf00 == 0x200:
        return np.stack(((words & 31)*255//31, ((words >> 5) & 63)*255//63,
                         ((words >> 11) & 31)*255//31, np.full_like(words, 255)), axis=-1).astype(np.uint8)
    if fmt & 0xf00 == 0x100:
        return np.stack([((words >> shift) & 31)*255//31 for shift in (0, 5, 10)] +
                        [(words >> 15)*255], axis=-1).astype(np.uint8)
    if fmt & 0xf00 == 0x300:
        return np.stack([((words >> shift) & 15)*17 for shift in (0, 4, 8, 12)], axis=-1).astype(np.uint8)
    return None


def restored_file(output, key, kind):
    return output / (f'{key}-safe.dds' if kind == 'psp4x' else f'{key}.dds')


def read_sources(disc, catalog, output, audit_only):
    selected = {}
    inventory = {}
    archives = sorted((disc / 'PSP_GAME/USRDIR').glob('*.ARC'))
    if not archives:
        raise ValueError(f'No PSP archives found in {disc}')
    for path in archives:
        count = 0
        for name, width, height, bits, fmt, raw in dictionaries(path):
            count += 1
            pixels = decode(width, height, bits, fmt, raw)
            if pixels is None:
                continue
            key = hashlib.sha256(struct.pack('<II', width, height) + pixels.tobytes()).hexdigest()
            if key in inventory:
                continue
            inventory[key] = (name, width, height, bool(pixels[:, :, 3].max()))
            kind = catalog.get(key, ('', ''))[0]
            if kind in RESTORATIONS and not audit_only:
                if not valid_dds(restored_file(output, key, kind), width, height):
                    selected[key] = pixels.copy() if kind == 'psp4x' else pixels[:, :, :3].copy()
        print(f'{path.name}: {count} archived texture records', flush=True)
    return selected, inventory


def valid_dds(path, width, height):
    try:
        if path.stat().st_size != 128 + width*height*SCALE*SCALE:
            return False
        with path.open('rb') as source:
            header = source.read(128)
        return (len(header) == 128 and header[:4] == b'DDS ' and header[84:88] == b'DXT5' and
                struct.unpack_from('<2I', header, 12) == (height*SCALE, width*SCALE))
    except OSError:
        return False


def padded_source(pixels):
    # Keep wraparound samples for genuinely tiled materials. Atlas edges use reflection.
    values = pixels.astype(np.int16)
    pad = []
    for axis in (0, 1):
        view = np.moveaxis(values, axis, 0)
        seam = np.abs(view[0] - view[-1]).mean()
        ordinary = np.abs(view[1:] - view[:-1]).mean() if len(view) > 1 else 0
        pad.append('wrap' if seam <= ordinary * 1.3 else 'reflect')
    return np.pad(np.pad(pixels, ((PADDING,PADDING),(0,0),(0,0)), mode=pad[0]),
                  ((0,0),(PADDING,PADDING),(0,0)), mode=pad[1])


def restore_color(original, restored):
    height, width = original.shape[:2]
    size = (width*SCALE, height*SCALE)
    edge = PADDING*SCALE
    if restored.size != (size[0] + 2*edge, size[1] + 2*edge):
        raise ValueError('Restoration output size does not match the padded source')
    restored = restored.crop((edge, edge, edge+size[0], edge+size[1])).convert('RGB')
    source = Image.fromarray(original)
    soft = np.asarray(source.resize(size, Image.Resampling.BICUBIC), dtype=np.int16)
    down = np.asarray(restored.resize((width, height), Image.Resampling.BOX), dtype=np.int16)
    shift = np.clip(original.astype(np.int16) - down + 128, 0, 255).astype(np.uint8)
    correction = np.asarray(Image.fromarray(shift).resize(size, Image.Resampling.BILINEAR), dtype=np.int16) - 128
    detail = np.asarray(restored, dtype=np.int16)
    return Image.fromarray(np.clip((soft + 4*detail + 3*correction + 2)//5, 0, 255).astype(np.uint8))


def restore_surface_detail(original, restored):
    # Adjacent wall and floor strips share the PSP color and pattern. Transfer
    # only fine luminance detail, limited by the contrast in the original.
    source = Image.fromarray(original[:, :, :3])
    base = source.resize(restored.size, Image.Resampling.BICUBIC)
    guide = source.convert('L')
    model = restored.convert('L')
    base_luma = base.convert('L')
    contrast = (np.asarray(guide.filter(ImageFilter.MaxFilter(3)), dtype=np.int16) -
                np.asarray(guide.filter(ImageFilter.MinFilter(3)), dtype=np.int16))
    limit = Image.fromarray(np.minimum(11, 2 + contrast / 5).astype(np.float32))
    limit = np.asarray(limit.resize(restored.size, Image.Resampling.BILINEAR))
    model_detail = (np.asarray(model.filter(ImageFilter.GaussianBlur(0.9)), dtype=np.float32) -
                    np.asarray(model.filter(ImageFilter.GaussianBlur(2.2))))
    base_detail = np.asarray(base_luma, dtype=np.float32) - np.asarray(base_luma.filter(ImageFilter.GaussianBlur(1.7)))
    # Reject enhancement where the model invents a groove or reverses the
    # local edge. This keeps repeated grid detail out of the plaster.
    polarity = np.sign(base_detail)
    supported = polarity * np.clip(model_detail * polarity, 0, np.abs(base_detail))
    detail = np.clip(0.65 * base_detail + 0.75 * supported, -limit, limit)
    width, height = restored.size
    x = np.arange(width, dtype=np.float32)
    y = np.arange(height, dtype=np.float32)
    edge = np.minimum(np.minimum(x, width - 1 - x)[None, :],
                      np.minimum(y, height - 1 - y)[:, None])
    detail *= np.minimum(edge / (2 * SCALE), 1)
    return Image.fromarray(np.clip(np.rint(np.asarray(base) + detail[:, :, None]), 0, 255).astype(np.uint8))


def save_dds(image, original, temporary, target):
    image.convert('RGBA').save(temporary, pixel_format='DXT5')
    if not valid_dds(temporary, original.shape[1], original.shape[0]):
        raise ValueError(f'Invalid generated DDS for {target.name}')
    temporary.replace(target)


def door_with_sign(door, pack):
    """Use the shared metal atlas, with the two decals from the PSP variant."""
    atlas = pack / DOOR_ATLAS
    if door.size != (512, 512) or not atlas.is_file():
        return door
    with Image.open(atlas) as source:
        if source.size != (512, 1024):
            return door
        clean = source.crop((0, 0, 512, 512)).convert('RGB')
    signs = Image.new('L', door.size)
    draw = ImageDraw.Draw(signs)
    draw.rectangle((169, 104, 365, 223), fill=255)
    draw.ellipse((95, 215, 209, 324), fill=255)
    return Image.composite(door, clean, signs.filter(ImageFilter.GaussianBlur(4)))


def restore_batch(upscaler, model, batch, output, threads, catalog, pack):
    with TemporaryDirectory(prefix='texture-restore-', dir=output.parent) as temporary:
        scratch = Path(temporary)
        source = scratch / 'source'
        enhanced = scratch / 'enhanced'
        source.mkdir()
        enhanced.mkdir()
        for key, pixels in batch:
            Image.fromarray(padded_source(pixels[:, :, :3])).save(source / f'{key}.png', compress_level=1)
        cmd = [str(upscaler), '-m', str(upscaler.parent/'models'), '-i', str(source),
               '-o', str(enhanced), '-n', model, '-s', str(SCALE), '-t', '128',
               '-g', '0', '-j', threads, '-f', 'png']
        with (scratch/'restore.log').open('w') as log:
            result = subprocess.run(cmd, stdout=log, stderr=subprocess.STDOUT,
                                    creationflags=subprocess.BELOW_NORMAL_PRIORITY_CLASS |
                                                  subprocess.CREATE_NO_WINDOW)
        if result.returncode:
            raise RuntimeError((scratch/'restore.log').read_text(errors='replace')[-3000:])

        def encode(item):
            key, original = item
            with Image.open(enhanced / f'{key}.png') as image:
                restored = restore_color(original[:, :, :3], image)
            if key == DOOR_SIGN_UPPER:
                restored = door_with_sign(restored, pack)
            elif catalog[key][0] == 'psp4x' and catalog[key][1].lower().startswith(CONTINUOUS_SURFACES):
                restored = restore_surface_detail(original, restored)
            temporary = scratch / f'{key}.dds'
            save_dds(restored, original, temporary, restored_file(output, key, catalog[key][0]))

        with ThreadPoolExecutor(max_workers=3) as pool:
            for _ in pool.map(encode, batch):
                pass


def faithful_batch(batch, output):
    with TemporaryDirectory(prefix='texture-scale-', dir=output.parent) as temporary:
        scratch = Path(temporary)

        def encode(item):
            key, original = item
            height, width = original.shape[:2]
            resized = Image.fromarray(original).resize((width*SCALE, height*SCALE), Image.Resampling.BICUBIC)
            save_dds(resized, original, scratch / f'{key}.dds', restored_file(output, key, 'psp4x'))

        with ThreadPoolExecutor(max_workers=3) as pool:
            for _ in pool.map(encode, batch):
                pass


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--disc', type=Path, default=ROOT/'Silent Hill - Shattered Memories (USA)')
    parser.add_argument('--upscaler', type=Path)
    parser.add_argument('--catalog', type=Path, default=ROOT/'src/hd_textures.tsv')
    parser.add_argument('--pack', type=Path, default=ROOT/'Shattered Memories_HD_Textures/replacements')
    parser.add_argument('--output', type=Path, default=ROOT/'build/shattered/hd-restored')
    parser.add_argument('--priority-prefix', action='append', default=[])
    parser.add_argument('--photo-prefix', action='append', default=['CH_'])
    parser.add_argument('--threads', default='1:1:1')
    parser.add_argument('--batch', type=int, default=128)
    parser.add_argument('--limit', type=int)
    parser.add_argument('--audit', action='store_true')
    args = parser.parse_args()
    if not args.audit and (not args.upscaler or not args.upscaler.is_file()):
        parser.error('--upscaler must point to the Windows Real-ESRGAN executable')
    if args.batch < 1 or (args.limit is not None and args.limit < 0):
        parser.error('--batch must be positive and --limit must be nonnegative')
    catalog = {}
    for line in args.catalog.read_text(encoding='ascii').splitlines():
        if line and not line.startswith('#'):
            key, _, _, _, _, file, name, *_ = line.split('\t')
            catalog[key] = (file, name)
    output = args.output.resolve()
    pending, inventory = read_sources(args.disc, catalog, output, args.audit)
    counts = Counter()
    for key, (_, width, height, visible) in inventory.items():
        if not visible:
            continue
        if key not in catalog:
            counts['unlisted'] += 1
        elif catalog[key][0] in RESTORATIONS:
            path = restored_file(output, key, catalog[key][0])
            label = 'restored 4x' if valid_dds(path, width, height) else 'PSP 2x'
            counts[label] += 1
        else:
            counts['pack DDS'] += 1
    missing = sum(file in RESTORATIONS and key not in inventory for key, (file, _) in catalog.items())
    print(f'Unique visible textures: {dict(counts)}. Catalog originals unavailable: {missing}', flush=True)
    if args.audit:
        return
    output.mkdir(parents=True, exist_ok=True)
    priority = tuple(p.lower() for p in args.priority_prefix)
    photo = tuple(p.lower() for p in args.photo_prefix) + priority

    def method(key):
        if key == DOOR_SIGN_UPPER:
            return 'realesrgan-x4plus'
        kind, name = catalog[key]
        name = name.lower()
        if kind == 'psp4x':
            if name.startswith(CONTINUOUS_SURFACES + UTILITY_BOX):
                return 'realesrgan-x4plus'
            return 'faithful 4x'
        return 'realesrgan-x4plus' if name.startswith(photo + TOWN_FACADES + LODGE_DETAILS) else 'realesr-animevideov3'

    ordered = sorted(pending, key=lambda key: (not catalog[key][1].lower().startswith(priority),
                                               method(key), catalog[key][1].lower(), key))
    if args.limit is not None:
        ordered = ordered[:args.limit]
    done = 0
    for model in dict.fromkeys(method(key) for key in ordered):
        matches = [key for key in ordered if method(key) == model]
        for start in range(0, len(matches), args.batch):
            keys = matches[start:start+args.batch]
            batch = [(key, pending.pop(key)) for key in keys]
            if model == 'faithful 4x':
                faithful_batch(batch, output)
            else:
                restore_batch(args.upscaler.resolve(), model, batch, output, args.threads, catalog, args.pack)
            done += len(keys)
            print(f'Restored {done}/{len(ordered)} ({model})', flush=True)


if __name__ == '__main__':
    main()
