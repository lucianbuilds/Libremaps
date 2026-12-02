"""Build camera tiles from coordinates.h, a JSON camera array, or Overpass JSON."""

import argparse
from collections import defaultdict
import json
import math
from pathlib import Path
import re
import struct
import zlib

MAGIC = b"FLCAM001"
RECORD = struct.Struct("<dd32s")


def tile_key(latitude, longitude):
    return min(899, math.floor(latitude * 10)), math.floor(longitude * 10)


def read_cameras(path):
    text = path.read_text(encoding="utf-8-sig")
    if path.suffix.lower() == ".json":
        cameras = json.loads(text)
        if isinstance(cameras, dict) and isinstance(cameras.get("elements"), list):
            cameras = read_overpass(cameras["elements"])
    else:
        text = re.sub(r"/\*.*?\*/|//[^\n]*", "", text, flags=re.S)
        initializer = re.search(r"waypoints\[\]\s*=\s*\{(.*?)\};", text, re.S)
        if not initializer:
            raise ValueError("No waypoints[] initializer found")
        pattern = re.compile(r'\{\s*("(?:[^"\\]|\\.)*")\s*,\s*'
                             r'([-+\d.eE]+)\s*,\s*([-+\d.eE]+)\s*\}')
        body = initializer.group(1)
        if pattern.sub("", body).strip(" \t\r\n,"):
            raise ValueError("Unsupported waypoint syntax; use plain name/latitude/longitude entries")
        cameras = [{"name": json.loads(m[1]), "latitude": float(m[2]),
                    "longitude": float(m[3])} for m in pattern.finditer(body)]
    if not isinstance(cameras, list) or not cameras:
        raise ValueError("Camera input must be a nonempty array")
    return cameras


def read_overpass(elements):
    cameras = []
    for element in elements:
        tags = element.get("tags", {})
        if tags.get("surveillance:type", "").upper() != "ALPR":
            continue
        location = element if "lat" in element and "lon" in element else element.get("center", {})
        if "lat" not in location or "lon" not in location:
            raise ValueError(f"OSM {element.get('type')} {element.get('id')} has no coordinates. "
                             "Export again with 'out center;' in your Overpass query.")
        manufacturer = tags.get("manufacturer")
        name = tags.get("name") or (f"{manufacturer} ALPR" if manufacturer else "ALPR camera")
        cameras.append({"name": name, "latitude": location["lat"], "longitude": location["lon"]})
    if not cameras:
        raise ValueError("No ALPR cameras found in this Overpass export.")
    return cameras


def build_database(cameras, output):
    tiles = defaultdict(list)
    seen = set()
    for camera in cameras:
        latitude = float(camera["latitude"])
        longitude = float(camera["longitude"])
        name = camera["name"]
        if (not math.isfinite(latitude) or not math.isfinite(longitude) or
                not -90 <= latitude <= 90 or not -180 <= longitude <= 180):
            raise ValueError("Invalid latitude/longitude")
        if not isinstance(name, str) or not name or "\0" in name:
            raise ValueError("Camera name must be nonempty text without null characters")
        # The OLED font is ASCII. Reserve one byte for the null terminator.
        encoded_name = name.encode("ascii", errors="replace")[:31]
        if longitude == 180:
            longitude = -180.0
        identity = (latitude, longitude)
        if identity in seen:
            continue
        seen.add(identity)
        tiles[tile_key(latitude, longitude)].append(
            RECORD.pack(latitude, longitude, encoded_name))
    if output.exists() and any(output.iterdir()):
        raise ValueError("Output must be a new or empty directory; existing card data is never erased")
    root = output / "cameras" / "v1"
    root.mkdir(parents=True, exist_ok=True)
    for (lat_tile, lon_tile), records in sorted(tiles.items()):
        directory = root / str(lat_tile)
        directory.mkdir(exist_ok=True)
        (directory / f"{lon_tile}.bin").write_bytes(MAGIC + b"".join(records))
    manifest = {"format": "FLCAM001", "grid_degrees": 0.1,
                "records": len(seen), "tiles": len(tiles)}
    # The same records can be uploaded over Wi-Fi; firmware builds fresh tiles
    # in a staging directory and only activates a completely received bundle.
    with (output / "cameras.flock").open("wb") as bundle:
        checksum = 0
        for key in sorted(tiles):
            for record in tiles[key]:
                checksum = zlib.crc32(record, checksum)
        bundle.write(struct.pack("<8sII", b"FLCUP001", len(seen), checksum))
        for key in sorted(tiles):
            for record in tiles[key]:
                bundle.write(record)
    (output / "cameras" / "manifest.json").write_text(
        json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    return manifest


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--input", type=Path,
                        default=Path(__file__).resolve().parents[1] /
                        "flockalert/esp32/coordinates.h")
    parser.add_argument("--output", type=Path, default=Path("sdcard"))
    args = parser.parse_args()
    try:
        manifest = build_database(read_cameras(args.input), args.output)
    except (ValueError, OSError, KeyError, TypeError) as error:
        parser.exit(1, f"Database build failed: {error}\n")
    print(f"Wrote {manifest['records']} cameras in {manifest['tiles']} tiles to {args.output}")


if __name__ == "__main__":
    main()
