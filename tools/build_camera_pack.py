"""Build explicitly typed ALPR or speed-camera tiles from a JSON array."""
import argparse
import json
from pathlib import Path
from build_sd_database import build_database

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kind', required=True, choices=['alpr', 'speed'])
    parser.add_argument('--input', required=True, type=Path)
    parser.add_argument('--output', required=True, type=Path)
    args = parser.parse_args()
    cameras = json.loads(args.input.read_text(encoding='utf-8-sig'))
    if not isinstance(cameras, list) or not cameras:
        parser.error('Input must be a nonempty JSON array of name, latitude, longitude records')
    manifest = build_database(cameras, args.output)
    if args.kind == 'speed':
        (args.output / 'cameras').rename(args.output / 'speed-cameras')
        (args.output / 'cameras.flock').unlink()  # Avoid an ALPR uploader misclassifying this pack.
    print(f"Built {manifest['records']} {args.kind} cameras in {args.output}")

if __name__ == '__main__':
    main()
