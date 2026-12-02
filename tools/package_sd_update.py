"""Package application SD assets without personal waypoints, journals, or reminders."""
import argparse
from pathlib import Path
import zipfile

def package(root, output):
    root = Path(root).resolve()
    output = Path(output)
    relative = [Path('search') / name for name in ('places.csv', 'spatial.csv', 'spatial.idx')]
    relative += [Path('audio') / (name + '.wav') for name in ('alpr_camera', 'speed_camera', 'geofence', 'speed_limit')]
    relative += [Path('drive/camera-health.bin')]
    for folder in ('cameras', 'speed-cameras'):
        relative += [p.relative_to(root) for p in sorted((root / folder).rglob('*')) if p.is_file()]
    for name in relative:
        path = (root / name).resolve()
        if not path.is_relative_to(root) or not path.is_file():
            raise ValueError(f'Missing or unsafe SD asset: {name}')
    output.parent.mkdir(parents=True, exist_ok=True)
    temporary = output.with_suffix('.tmp.zip')
    with zipfile.ZipFile(temporary, 'w', zipfile.ZIP_DEFLATED) as archive:
        for name in relative:
            archive.write(root / name, name.as_posix())
    with zipfile.ZipFile(temporary) as archive:
        if archive.testzip():
            raise ValueError('Generated SD archive failed its CRC check')
    temporary.replace(output)
    return len(relative)

def main():
    root = Path(__file__).resolve().parents[1]
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--sd-root', type=Path, default=root / 'sdcard')
    parser.add_argument('--output', type=Path, default=root / 'release/FlockMapper-sd-update.zip')
    args = parser.parse_args()
    print(f'Packaged {package(args.sd_root, args.output)} assets in {args.output}')

if __name__ == '__main__':
    main()
