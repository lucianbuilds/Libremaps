#!/usr/bin/env python3
"""Fetch validated SRTM3 HGT tiles for the offline elevation reader.

Uses only Python's standard library. Downloads are bounded; existing terrain
files are never replaced by a partial download. Source: ArduPilot terrain mirror.
"""
import argparse
import hashlib
import io
from pathlib import Path
import re
import tempfile
import urllib.request
import zipfile

BASE = "https://terrain.ardupilot.org/SRTM3/North_America/"
HGT_BYTES = 1201 * 1201 * 2
MAX_ZIP_BYTES = 4 * 1024 * 1024


def fetch(name, output):
    if not re.fullmatch(r"N\d{2}W\d{3}", name):
        raise ValueError("This mirror helper accepts North America names such as N37W123")
    latitude, longitude = int(name[1:3]), int(name[4:7])
    if not 0 <= latitude < 90 or not 0 < longitude <= 180:
        raise ValueError("Invalid terrain tile coordinate")
    target = output / (name + ".hgt")
    if target.exists():
        if target.stat().st_size != HGT_BYTES:
            raise ValueError(f"Existing {target} is not a 1201x1201 HGT; preserve/check it before retrying")
        print(f"Keeping existing {target}")
        return
    url = BASE + name + ".hgt.zip"
    print(f"Downloading {name} terrain")
    request = urllib.request.Request(url, headers={"User-Agent": "OfflineMapNavigator/1.0"})
    with urllib.request.urlopen(request, timeout=45) as response:
        archive = response.read(MAX_ZIP_BYTES + 1)
    if len(archive) > MAX_ZIP_BYTES:
        raise ValueError("Terrain archive exceeds the download limit")
    with zipfile.ZipFile(io.BytesIO(archive)) as compressed:
        candidates = [entry for entry in compressed.infolist()
                      if Path(entry.filename).name.upper() == name + ".HGT"]
        if len(candidates) != 1 or candidates[0].file_size != HGT_BYTES:
            raise ValueError("Terrain archive has an unexpected filename or grid size")
        # Read exactly the named member, never extract arbitrary archive paths.
        terrain = compressed.read(candidates[0])  # ZIP CRC is checked here.
    if len(terrain) != HGT_BYTES:
        raise ValueError("Incomplete elevation grid")
    output.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(dir=output, prefix=".hgt-", suffix=".tmp", delete=False) as staged:
        staged.write(terrain)
        temporary = Path(staged.name)
    try:
        # A second invocation cannot clobber a file that appeared during download.
        if target.exists():
            raise FileExistsError(f"{target} appeared while fetching terrain")
        temporary.rename(target)
    finally:
        temporary.unlink(missing_ok=True)
    print(f"Saved {target} ({HGT_BYTES:,} bytes; SHA256 {hashlib.sha256(terrain).hexdigest()})")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("tiles", nargs="+", help="HGT southwest-corner names, e.g. N37W123 N37W122")
    parser.add_argument("--output", type=Path, default=Path("sdcard/elevation"))
    args = parser.parse_args()
    for tile in dict.fromkeys(args.tiles):
        fetch(tile.upper().removesuffix(".HGT"), args.output)


if __name__ == "__main__":
    main()
