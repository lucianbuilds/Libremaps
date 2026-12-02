import csv
import io
import math
from pathlib import Path
import struct
import tempfile
import unittest
import zlib
from drive_data import build_limits, build_fences, camera_health
from build_search_tiles import build

class DriveDataTests(unittest.TestCase):
    def test_explicit_limits_and_fences(self):
        a = dict(latitude=37.8, longitude=-122.25)
        b = dict(latitude=37.81, longitude=-122.25)
        limit = build_limits([dict(a=a, b=b, limit_kmph=50, name='Known road', oneway=True)])
        self.assertEqual(len(limit), 68)
        self.assertEqual(struct.unpack_from('<fI', limit, 28), (50, 1))
        fence = build_fences([dict(**a, radius_m=250, name='Reminder')])
        self.assertEqual(len(fence), 52)
        for speed in (float('nan'), 0, 200):
            with self.assertRaises(ValueError):
                build_limits([dict(a=a, b=b, limit_kmph=speed, name='Invalid')])
        with self.assertRaises(ValueError):
            build_limits([dict(a=a, b=a, limit_kmph=50, name='Zero length')])
        with self.assertRaises(ValueError):
            build_fences([dict(**a, radius_m=0, name='Invalid')])

    def test_health_crc_and_unknown_date(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            tile = root / 'cameras/v1/378/-1223.bin'
            tile.parent.mkdir(parents=True)
            raw = b'FLCAM001' + struct.pack('<dd32s', 37.81, -122.25, b'Test')
            tile.write_bytes(raw)
            index = camera_health(root)
            self.assertEqual(len(index), 128)
            self.assertEqual(struct.unpack_from('<I', index, 8)[0], 0)
            self.assertEqual(struct.unpack_from('<II', index, 16), (1, 1))
            self.assertEqual(struct.unpack_from('<II', index, 120), (56, zlib.crc32(raw)))
            tile.write_bytes(b'corrupt')
            with self.assertRaises(ValueError):
                camera_health(root)

    def test_spatial_directory_and_complete_records(self):
        with tempfile.TemporaryDirectory() as folder:
            source = Path(folder) / 'places.csv'
            source.write_text('Far,water,37010000,-122250000\nNear,water,37810000,-122250000\nPark,park,37810000,-122250000\n', encoding='utf8')
            index, data = build(source)
            magic, source_size, source_crc, size, cells, records = struct.unpack_from('<8sIIIII', index)
            self.assertEqual((magic, size, cells, records), (b'FMSEAR02', len(data), 3, 3))
            self.assertEqual(source_size, source.stat().st_size)
            self.assertEqual(source_crc, zlib.crc32(source.read_bytes()))
            offset = 0
            for n in range(cells):
                lat, lon, kind, start, length, crc, count = struct.unpack_from('<hhB3xIIII', index, 28+n*24)
                self.assertEqual(start, offset)
                self.assertEqual(crc, zlib.crc32(data[start:start+length]))
                self.assertEqual(count, 1)
                offset += length
            self.assertEqual(offset, len(data))

if __name__ == '__main__':
    unittest.main()
