"""Regression checks for dump parsing and output isolation in the PC builder."""

from pathlib import Path
import struct
import sys
import tempfile
import unittest
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'scripts'))
from builder import extract_zip
from game_dump import IsoDump, check_profile, copy_extracted, extracted_root, read_sfo


def sfo(disc_id='ULUS10450'):
    keys = b'DISC_ID\0DISC_VERSION\0'
    values = disc_id.encode() + b'\0' + b'1.00\0'
    start = 20 + 2 * 16
    entries = struct.pack('<HHIII', 0, 0x204, len(disc_id) + 1, len(disc_id) + 1, 0)
    entries += struct.pack('<HHIII', 8, 0x204, 5, 5, len(disc_id) + 1)
    return struct.pack('<5I', 0x46535000, 0x101, start, start + len(keys), 2) + entries + keys + values


def record(name, sector, size, directory=False):
    name = name.encode() if isinstance(name, str) else name
    result = bytearray(33 + len(name) + (len(name) % 2 == 0))
    result[0] = len(result)
    struct.pack_into('<I', result, 2, sector)
    struct.pack_into('>I', result, 6, sector)
    struct.pack_into('<I', result, 10, size)
    struct.pack_into('>I', result, 14, size)
    result[25] = 2 if directory else 0
    struct.pack_into('<H', result, 28, 1)
    struct.pack_into('>H', result, 30, 1)
    result[32] = len(name)
    result[33:33 + len(name)] = name
    return result


def iso_file(path, filename='EBOOT.BIN;1', extent=25):
    image = bytearray(32 * 2048)
    image[16 * 2048:16 * 2048 + 7] = b'\x01CD001\x01'
    struct.pack_into('<H', image, 16 * 2048 + 128, 2048)
    root = record(b'\0', 20, 2048, True)
    image[16 * 2048 + 156:16 * 2048 + 156 + len(root)] = root
    directories = {
        20: [record(b'\0', 20, 2048, True), record('PSP_GAME', 21, 2048, True)],
        21: [record('PARAM.SFO;1', 23, len(sfo())), record('SYSDIR', 22, 2048, True),
             record('USRDIR', 24, 2048, True)],
        22: [record(filename, extent, 4)],
        24: [record(b'\0', 24, 2048, True)],
    }
    for sector, records in directories.items():
        data = b''.join(records)
        image[sector * 2048:sector * 2048 + len(data)] = data
    image[23 * 2048:23 * 2048 + len(sfo())] = sfo()
    image[25 * 2048:25 * 2048 + 4] = b'TEST'
    path.write_bytes(image)


class BuilderTest(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.root = Path(self.temporary.name)

    def tearDown(self):
        self.temporary.cleanup()

    def test_profile(self):
        fields = read_sfo(sfo())
        check_profile(fields)
        self.assertEqual(fields['DISC_VERSION'], '1.00')
        with self.assertRaisesRegex(ValueError, 'USA PSP'):
            check_profile(read_sfo(sfo('ULES00000')))

    def test_sfo_bounds(self):
        data = bytearray(sfo())
        struct.pack_into('<I', data, 20 + 12, 0xffffffff)
        with self.assertRaisesRegex(ValueError, 'offsets'):
            read_sfo(data)

    def test_iso_extract_and_preserve_source(self):
        source = self.root / 'dump.iso'
        iso_file(source)
        before = source.read_bytes()
        image = IsoDump(source)
        image.validate()
        output = self.root / 'Game With Spaces'
        image.extract(output, report=lambda message: None)
        self.assertEqual(extracted_root(output / 'PSP_GAME'), output.resolve())
        self.assertEqual((output / 'PSP_GAME/SYSDIR/EBOOT.BIN').read_bytes(), b'TEST')
        self.assertEqual(source.read_bytes(), before)

    def test_iso_path_traversal(self):
        source = self.root / 'bad.iso'
        iso_file(source, filename='..\\escape')
        with self.assertRaisesRegex(ValueError, 'unsafe'):
            IsoDump(source)
        self.assertFalse((self.root / 'escape').exists())

    def test_iso_truncated_extent(self):
        source = self.root / 'bad.iso'
        iso_file(source, extent=0xffffff)
        with self.assertRaisesRegex(ValueError, 'truncated'):
            IsoDump(source)

    def test_invalid_iso(self):
        source = self.root / 'bad.iso'
        source.write_bytes(b'CISO')
        with self.assertRaisesRegex(ValueError, 'uncompressed'):
            IsoDump(source)

    def test_copy_only_game_data(self):
        source = self.root / 'dump.iso'
        iso_file(source)
        dump = self.root / 'dump'
        IsoDump(source).extract(dump, report=lambda message: None)
        (dump / 'personal.txt').write_text('local user file')
        output = self.root / 'output'
        copy_extracted(dump, output)
        self.assertTrue((output / 'PSP_GAME/SYSDIR/EBOOT.BIN').exists())
        self.assertFalse((output / 'personal.txt').exists())
        with self.assertRaisesRegex(ValueError, 'outside'):
            copy_extracted(dump, dump / 'output')

    def test_archive_path_traversal(self):
        source = self.root / 'bad.zip'
        with zipfile.ZipFile(source, 'w') as bundle:
            bundle.writestr('../escape', b'bad')
        with self.assertRaisesRegex(ValueError, 'invalid path'):
            extract_zip(source, self.root / 'output')
        self.assertFalse((self.root / 'escape').exists())


if __name__ == '__main__':
    unittest.main()
