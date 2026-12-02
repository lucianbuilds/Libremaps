"""Build explicit offline driving data and camera CRC indexes; never invent road limits."""
import argparse
import datetime as dt
import json
import math
from pathlib import Path
import struct
import time
import zlib

def point(value):
    lat, lon = float(value['latitude']), float(value['longitude'])
    if not math.isfinite(lat) or not math.isfinite(lon) or not -90 <= lat <= 90 or not -180 <= lon <= 180:
        raise ValueError('Invalid WGS84 coordinate')
    if lon == 180:
        lon = -180
    return round(lat * 1e6), round(lon * 1e6)

def label(value):
    if not isinstance(value, str) or not value or '\0' in value:
        raise ValueError('Names must be nonempty text without nulls')
    return value.encode('ascii', errors='replace')[:31]

def build_limits(rows):
    if not isinstance(rows, list) or not 0 < len(rows) <= 4096:
        raise ValueError('Supply 1..4096 speed-limit segments')
    output = bytearray(struct.pack('<8sI', b'FMSPD001', len(rows)))
    for row in rows:
        a, b = point(row['a']), point(row['b'])
        limit = float(row['limit_kmph'])
        if a == b or not math.isfinite(limit) or not 5 <= limit <= 160:
            raise ValueError('Each road segment needs distinct endpoints and an explicit 5..160 km/h limit')
        oneway = row.get('oneway', False)
        if not isinstance(oneway, bool):
            raise ValueError('oneway must be true or false')
        output += struct.pack('<iiiifI32s', *a, *b, limit, oneway, label(row['name']))
    return bytes(output)

def build_fences(rows):
    if not isinstance(rows, list) or not 0 < len(rows) <= 32:
        raise ValueError('Supply 1..32 geofence reminders')
    output = bytearray(b'FMFENC01')
    for row in rows:
        radius = float(row.get('radius_m', 250))
        if not math.isfinite(radius) or not 25 <= radius <= 10000:
            raise ValueError('Reminder radius must be 25..10000 metres')
        output += struct.pack('<iif32s', *point(row), radius, label(row['name']))
    return bytes(output)

def camera_health(root, source_date=None):
    root = Path(root).resolve()
    records = []
    coordinates = []
    total = 0
    for namespace in ('cameras', 'speed-cameras'):
        for tile in sorted((root / namespace / 'v1').rglob('*.bin')):
            if not tile.resolve().is_relative_to(root):
                raise ValueError('Camera file escapes SD root')
            data = tile.read_bytes()
            if data[:8] != b'FLCAM001' or (len(data) - 8) % 48:
                raise ValueError(f'Invalid camera tile: {tile}')
            for lat, lon, name in struct.iter_unpack('<dd32s', data[8:]):
                p = point(dict(latitude=lat, longitude=lon))
                expected_lat = min(899, math.floor(lat * 10))
                if tile.parent.name != str(expected_lat) or tile.stem != str(math.floor(lon * 10)) or lon == 180:
                    raise ValueError(f'Misplaced camera coordinate: {tile}')
                coordinates.append(p)
            path = ('/' + tile.relative_to(root).as_posix()).encode('ascii')
            if len(path) >= 80:
                raise ValueError('Tile path exceeds device index capacity')
            records.append(struct.pack('<80sII', path, len(data), zlib.crc32(data)))
            total += (len(data) - 8) // 48
    if len(records) > 10000:
        raise ValueError('Camera health index exceeds 10000 tiles')
    southwest = tuple(min(p[i] for p in coordinates) for i in range(2)) if coordinates else (0, 0)
    northeast = tuple(max(p[i] for p in coordinates) for i in range(2)) if coordinates else (0, 0)
    source = int(dt.datetime.combine(dt.date.fromisoformat(source_date), dt.time(), dt.timezone.utc).timestamp()) if source_date else 0
    header = struct.pack('<8sIIIIiiii', b'FMDATA01', source, int(time.time()), len(records), total, *southwest, *northeast)
    return header + b''.join(records)

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest='command', required=True)
    health = sub.add_parser('health', help='Index every supplied ALPR/speed-camera tile with CRC32')
    health.add_argument('--sd-root', type=Path, required=True)
    health.add_argument('--source-date', help='YYYY-MM-DD only if the actual camera source date is known')
    pack = sub.add_parser('pack', help='Build named geofences and explicitly supplied road speed limits')
    pack.add_argument('--limits', type=Path)
    pack.add_argument('--geofences', type=Path)
    pack.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    try:
        if args.command == 'health':
            data = camera_health(args.sd_root, args.source_date)
            target = args.sd_root / 'drive' / 'camera-health.bin'
            target.parent.mkdir(parents=True, exist_ok=True)
            temporary = target.with_suffix('.tmp')
            temporary.write_bytes(data)
            temporary.replace(target)
            print(f'Wrote {target}; source date is {args.source_date or "unknown"}')
        else:
            if not args.limits and not args.geofences:
                parser.error('Supply --limits and/or --geofences')
            payloads = {}
            if args.limits:
                payloads['speed-limits.bin'] = build_limits(json.loads(args.limits.read_text(encoding='utf-8-sig')))
            if args.geofences:
                payloads['geofences.bin'] = build_fences(json.loads(args.geofences.read_text(encoding='utf-8-sig')))
            if args.output.exists() and any(args.output.iterdir()):
                raise ValueError('Output must be a new or empty directory')
            target = args.output / 'drive'
            target.mkdir(parents=True, exist_ok=True)
            for name, data in payloads.items():
                (target / name).write_bytes(data)
            print(f'Wrote {target}; copy only the intended files to your SD card')
    except (ValueError, KeyError, TypeError, OSError) as error:
        parser.exit(1, f'Driving data build failed: {error}\n')

if __name__ == '__main__':
    main()
