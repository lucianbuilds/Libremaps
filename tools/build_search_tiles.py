"""Build category-specific geographic search shards from the complete SD feature index."""
import argparse
import csv
from collections import defaultdict
import io
import math
from pathlib import Path
import struct
import zlib

TYPES = {'major_road': 1, 'road': 2, 'trail': 3, 'river': 4, 'water': 5,
         'park': 6, 'contour': 7, 'boundary': 8, 'mountain': 9, 'summit': 10,
         'railway': 11, 'building': 12, 'poi': 13, 'hazard': 14}

def build(source):
    raw = Path(source).read_bytes()
    buckets = defaultdict(list)
    for row in csv.reader(io.StringIO(raw.decode('utf-8-sig'))):
        if not row or row[0].startswith('#'):
            continue
        if len(row) not in (4, 5) or not row[0] or not row[1]:
            raise ValueError('Each search record needs name,type,latitudeE6,longitudeE6[,keywords]')
        lat, lon = int(row[2]), int(row[3])
        if not -90000000 <= lat <= 90000000 or not -180000000 <= lon <= 180000000:
            raise ValueError('Invalid indexed coordinate')
        if lon == 180000000:
            lon = -180000000
        row[3] = str(lon)
        # Runtime CSV deliberately has no quoting: converter sanitizes commas.
        if any(',' in value or '\n' in value or '\r' in value for value in row):
            raise ValueError('Search fields cannot contain commas or line breaks')
        encoded = (','.join(row) + '\n').encode('utf-8')
        if len(encoded) > 255:
            raise ValueError('Search record exceeds device line limit')
        key = min(8999, math.floor(lat / 10000)), math.floor(lon / 10000), TYPES.get(row[1].lower(), 13)
        buckets[key].append(encoded)
    if len(buckets) > 32768:
        raise ValueError('Search pack exceeds 32768 geographic/category shards; split into regional packs')
    data = bytearray()
    directory = bytearray()
    count = 0
    for (lat, lon, kind), rows in sorted(buckets.items()):
        body = b''.join(rows)
        directory += struct.pack('<hhB3xIIII', lat, lon, kind, len(data), len(body), zlib.crc32(body), len(rows))
        data += body
        count += len(rows)
    header = struct.pack('<8sIIIII', b'FMSEAR02', len(raw), zlib.crc32(raw), len(data), len(buckets), count)
    return header + directory, bytes(data)

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--sd-root', type=Path, required=True)
    args = parser.parse_args()
    try:
        folder = args.sd_root / 'search'
        index, data = build(folder / 'places.csv')
        # Publish data first, index last. Per-shard CRC and size checks reject a mixed pair.
        for name, payload in [('spatial.csv', data), ('spatial.idx', index)]:
            temporary = folder / (name + '.tmp')
            temporary.write_bytes(payload)
            temporary.replace(folder / name)
        print(f'Built {len(data)} bytes of categorized nearest-first search data in {folder}')
    except (ValueError, OSError, UnicodeError) as error:
        parser.exit(1, f'Search shard build failed: {error}\n')

if __name__ == '__main__':
    main()
