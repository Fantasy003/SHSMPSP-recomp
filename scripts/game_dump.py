"""Validate extracted PSP dumps and read the ISO9660 format used by UMD images."""

from pathlib import Path
import shutil
import struct


SECTOR_SIZE = 2048


def read_sfo(data):
    if len(data) < 20:
        raise ValueError('PARAM.SFO is truncated.')
    magic, version, keys, values, count = struct.unpack_from('<5I', data)
    if magic != 0x46535000 or count > 4096 or 20 + count * 16 > len(data):
        raise ValueError('Invalid PARAM.SFO.')
    fields = {}
    for index in range(count):
        key, kind, length, maximum, offset = struct.unpack_from('<HHIII', data, 20 + index * 16)
        start = values + offset
        if not 20 + count * 16 <= keys + key < values <= len(data) or start + length > len(data):
            raise ValueError('PARAM.SFO contains invalid field offsets.')
        end = data.find(b'\0', keys + key, values)
        if end < 0:
            raise ValueError('PARAM.SFO contains an unterminated field name.')
        name = data[keys + key:end].decode('utf-8')
        raw = data[start:start + length]
        fields[name] = int.from_bytes(raw, 'little') if kind == 0x404 else raw.rstrip(b'\0').decode('utf-8')
    return fields


def check_profile(fields):
    if fields.get('DISC_ID') != 'ULUS10450':
        raise ValueError('Use the USA PSP edition ULUS10450. This dump reports ' +
                         str(fields.get('DISC_ID', 'an unknown disc ID')) + '.')
    if fields.get('DISC_VERSION') != '1.00':
        raise ValueError('This build profile supports disc version 1.00.')


def extracted_root(path):
    root = Path(path).resolve()
    if root.name.upper() == 'PSP_GAME':
        root = root.parent
    for relative in ('PSP_GAME/PARAM.SFO', 'PSP_GAME/SYSDIR/EBOOT.BIN'):
        if not (root / relative).is_file():
            raise ValueError('The extracted dump is missing ' + relative + '.')
    if not (root / 'PSP_GAME/USRDIR').is_dir():
        raise ValueError('The extracted dump is missing PSP_GAME/USRDIR.')
    check_profile(read_sfo((root / 'PSP_GAME/PARAM.SFO').read_bytes()))
    return root


def safe_component(name):
    if (not name or name in ('.', '..') or name.endswith((' ', '.')) or
            any(character in name for character in '/\\:\0<>"|?*') or
            any(ord(character) < 32 for character in name)):
        raise ValueError('The dump contains an unsafe filename.')
    if name.split('.')[0].upper() in {'CON', 'PRN', 'AUX', 'NUL',
                                      *('COM' + str(i) for i in range(1, 10)),
                                      *('LPT' + str(i) for i in range(1, 10))}:
        raise ValueError('The dump contains a reserved Windows filename.')
    return name


class IsoDump:
    def __init__(self, path):
        self.path = Path(path).resolve()
        self.size = self.path.stat().st_size
        self.entries = {}
        self._directories = set()
        with self.path.open('rb') as image:
            image.seek(16 * SECTOR_SIZE)
            volume = image.read(SECTOR_SIZE)
            if len(volume) != SECTOR_SIZE or volume[:7] != b'\x01CD001\x01':
                raise ValueError('Select an uncompressed PSP UMD ISO or an extracted PSP_GAME folder.')
            if struct.unpack_from('<H', volume, 128)[0] != SECTOR_SIZE:
                raise ValueError('Unsupported ISO sector size.')
            extent, length = struct.unpack_from('<I', volume, 158)[0], struct.unpack_from('<I', volume, 166)[0]
            self._walk(image, extent, length, Path())

    def _read(self, image, extent, length):
        if extent * SECTOR_SIZE + length > self.size:
            raise ValueError('The ISO contains an extent outside the image.')
        image.seek(extent * SECTOR_SIZE)
        data = image.read(length)
        if len(data) != length:
            raise ValueError('The ISO is truncated.')
        return data

    def _walk(self, image, extent, length, parent):
        if len(parent.parts) > 32 or extent in self._directories or length > 16 * 1024 * 1024:
            raise ValueError('The ISO contains an invalid directory tree.')
        self._directories.add(extent)
        data = self._read(image, extent, length)
        offset = 0
        while offset < length:
            size = data[offset]
            if not size:
                offset = (offset // SECTOR_SIZE + 1) * SECTOR_SIZE
                continue
            if size < 34 or offset + size > length:
                raise ValueError('Invalid ISO directory record.')
            record = data[offset:offset + size]
            offset += size
            name_length = record[32]
            if 33 + name_length > size:
                raise ValueError('Invalid ISO filename length.')
            raw_name = record[33:33 + name_length]
            if raw_name in (b'\0', b'\x01'):
                continue
            name = safe_component(raw_name.decode('ascii').split(';')[0])
            relative = parent / name
            key = relative.as_posix().upper()
            if key in self.entries or len(self.entries) >= 100000:
                raise ValueError('Duplicate filenames or excessive file count in the ISO.')
            if record[25] & 0x80 or record[26] or record[27] or record[1]:
                raise ValueError('Multi-extent or interleaved ISO files are unsupported.')
            entry_extent = struct.unpack_from('<I', record, 2)[0]
            entry_length = struct.unpack_from('<I', record, 10)[0]
            directory = bool(record[25] & 2)
            if entry_extent * SECTOR_SIZE + entry_length > self.size:
                raise ValueError('The ISO contains a truncated file.')
            self.entries[key] = (relative, entry_extent, entry_length, directory)
            if directory:
                self._walk(image, entry_extent, entry_length, relative)

    def read_file(self, name):
        try:
            relative, extent, length, directory = self.entries[name.upper()]
        except KeyError:
            raise ValueError('The ISO is missing ' + name + '.') from None
        if directory or length > 16 * 1024 * 1024:
            raise ValueError('Unexpected size or type for ' + name + '.')
        with self.path.open('rb') as image:
            return self._read(image, extent, length)

    def validate(self):
        check_profile(read_sfo(self.read_file('PSP_GAME/PARAM.SFO')))
        self.read_file('PSP_GAME/SYSDIR/EBOOT.BIN')
        if 'PSP_GAME/USRDIR' not in self.entries:
            raise ValueError('The ISO is missing PSP_GAME/USRDIR.')

    def extract(self, destination, report=print):
        destination = Path(destination).resolve()
        with self.path.open('rb') as image:
            for relative, extent, length, directory in self.entries.values():
                target = destination / relative
                if not target.resolve().is_relative_to(destination):
                    raise ValueError('ISO path escapes the destination.')
                if directory:
                    target.mkdir(parents=True, exist_ok=True)
                    continue
                target.parent.mkdir(parents=True, exist_ok=True)
                report('Extracting ' + relative.as_posix())
                image.seek(extent * SECTOR_SIZE)
                remaining = length
                with target.open('wb') as output:
                    while remaining:
                        block = image.read(min(remaining, 1024 * 1024))
                        if not block:
                            raise ValueError('The ISO was truncated during extraction.')
                        output.write(block)
                        remaining -= len(block)


def copy_extracted(source, destination):
    source = extracted_root(source)
    destination = Path(destination).resolve()
    if destination.is_relative_to(source):
        raise ValueError('Choose an output folder outside the game dump.')
    def reject_links(directory, names):
        for name in names:
            path = Path(directory) / name
            if path.is_symlink() or getattr(path.lstat(), 'st_file_attributes', 0) & 0x400:
                raise ValueError('The game dump contains a filesystem link. Use extracted files.')
        return []
    shutil.copytree(source / 'PSP_GAME', destination / 'PSP_GAME', ignore=reject_links)
    if (source / 'UMD_DATA.BIN').is_file():
        shutil.copy2(source / 'UMD_DATA.BIN', destination / 'UMD_DATA.BIN')
