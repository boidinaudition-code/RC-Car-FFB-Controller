"""Limites du binaire combiné : exercices en mémoire, sans clé ni carte."""
from contextlib import redirect_stdout
import io
from pathlib import Path
import runpy
import struct
import unittest

check = runpy.run_path(str(Path(__file__).resolve().parents[1] / 'tools' / 'controle_image.py'))
LIMIT = 0x49000


def fixture(size):
    # Segments nuls ; sommes XOR = 0xef. CRC avant insertion des deux mots.
    data = bytearray(size)
    struct.pack_into('<BBBBI', data, 0, 0xe9, 2, 2, 0x90, 0x4010f480)
    for pos in (8, 20):
        struct.pack_into('<II', data, pos, 0x40100000, 4)
    data[47] = 0xef
    struct.pack_into('<BBBBI', data, 0x1000, 0xe9, 5, 2, 0x90, 0x401000c0)
    pos = 0x1008
    for n in (size - 0x1000 - 8 - 5*8 - 4*4 - 16, 4, 4, 4, 4):
        struct.pack_into('<II', data, pos, 0x40201010, n)
        pos += 8 + n
    data[pos | 15] = 0xef
    struct.pack_into('<II', data, 0x1010, size, check['crc8266'](data))
    return data


class ImageTest(unittest.TestCase):
    def test_limit_includes_eboot(self):
        with redirect_stdout(io.StringIO()):
            check['verify'](fixture(LIMIT))
            with self.assertRaisesRegex(ValueError, '0x49000'):
                check['verify'](fixture(LIMIT + 16))

    def test_rounding(self):
        for size in (0x48000, 0x48001, LIMIT - 1, LIMIT):
            self.assertEqual(check['sector_end'](size), 0x48000 if size == 0x48000 else LIMIT)
        for size in (LIMIT + 1, 306688):
            with self.assertRaisesRegex(ValueError, '0x49000'):
                check['verify'](bytes(size))

    def test_integrity(self):
        data = fixture(0x1100)
        data[-1] ^= 1
        with self.assertRaisesRegex(ValueError, 'CRC32'):
            check['verify'](data)
        data[0x1010:0x1018] = bytes(8)
        struct.pack_into('<II', data, 0x1010, len(data), check['crc8266'](data))
        with self.assertRaisesRegex(ValueError, 'Somme de segment'):
            check['verify'](data)


if __name__ == '__main__':
    unittest.main()
