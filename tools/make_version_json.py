#!/usr/bin/env python3
"""Writes version.json, the public manifest the device reads for update checks.

The version comes from kFirmwareVersion in arduino/OfflineMapNavigator/NetCheck.h.
The commit is the short git hash of this repository, or "unknown" outside git.
Optionally pass the built firmware to record its SHA-256, so a later manual flash
can confirm it has the expected file. The manifest must stay under 2 KB, because
the device reads at most that many bytes.

Usage:
  python tools/make_version_json.py --out version.json
  python tools/make_version_json.py --firmware build/OfflineMapNavigator.ino.bin --out version.json
"""
import argparse
import datetime
import hashlib
import json
import pathlib
import re
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
HEADER = ROOT / "arduino" / "OfflineMapNavigator" / "NetCheck.h"
MAX_BYTES = 2048


def firmware_version():
    text = HEADER.read_text(encoding="utf-8")
    match = re.search(r'kFirmwareVersion\s*=\s*"(\d+\.\d+\.\d+)"', text)
    if not match:
        sys.exit("kFirmwareVersion not found in NetCheck.h")
    return match.group(1)


def short_commit():
    try:
        return subprocess.check_output(["git", "rev-parse", "--short", "HEAD"],
                                       cwd=ROOT, text=True).strip()
    except (OSError, subprocess.CalledProcessError):
        return "unknown"


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--firmware", type=pathlib.Path, help="built .bin to hash")
    parser.add_argument("--out", type=pathlib.Path, help="output file (default: stdout)")
    args = parser.parse_args()

    manifest = {
        "project": "Libremaps",
        "version": firmware_version(),
        "commit": short_commit(),
        "built": datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
    }
    if args.firmware:
        digest = hashlib.sha256(args.firmware.read_bytes()).hexdigest()
        manifest["firmware_sha256"] = digest

    text = json.dumps(manifest, indent=2) + "\n"
    if len(text.encode("utf-8")) >= MAX_BYTES:
        sys.exit("manifest exceeds the 2 KB device limit")
    if args.out:
        args.out.write_text(text, encoding="utf-8")
    else:
        sys.stdout.write(text)


if __name__ == "__main__":
    main()
