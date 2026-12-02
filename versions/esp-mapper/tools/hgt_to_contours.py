#!/usr/bin/env python3
"""Generate bounded, streamed contour GeoJSON from SRTM HGT grids (stdlib only)."""
from __future__ import annotations
import argparse
import csv
import json
import math
import mmap
import re
import sqlite3
import struct
import tempfile
import time
from pathlib import Path
from geojson_to_mpk import clipped_parts

VOID = -32768


def tile_corner(path):
    match=re.fullmatch(r"([NS])(\d{2})([EW])(\d{3})\.hgt",Path(path).name,re.I)
    if not match:
        raise ValueError("HGT filename must identify its southwest corner, e.g. N37W123.hgt")
    ns,lat,ew,lon=match.groups()
    south=int(lat)*(-1 if ns.upper()=='S' else 1)
    west=int(lon)*(-1 if ew.upper()=='W' else 1)
    if not -90<=south<90 or not -180<=west<180:
        raise ValueError("Invalid HGT tile coordinate")
    return south,west


def cell_segments(heights, level):
    """Corners TL,TR,BR,BL; return pairs of crossed edges T,R,B,L.

    The asymptotic decider resolves the two saddle configurations using the
    bilinear surface, not an arbitrary diagonal. Equal corners use >= so a
    shared edge is consistently owned. Flat/void cells do not invent contours.
    """
    if any(z == VOID or not -12000 <= z <= 12000 for z in heights):
        return ()
    signs = [z >= level for z in heights]
    crossed = [i for i in range(4) if signs[i] != signs[(i + 1) % 4]]
    if len(crossed) == 2:
        return (tuple(crossed),)
    if len(crossed) == 4:
        a, b, c, d = (z - level for z in heights)
        return ((0, 1), (2, 3)) if a*c - b*d >= 0 else ((0, 3), (1, 2))
    return ()


class HgtGrid:
    def __init__(self, path):
        self.path = Path(path)
        self.south,self.west=tile_corner(self.path)
        size = self.path.stat().st_size
        self.n = next((n for n in (1201, 3601) if size == n*n*2), None)
        if self.n is None:
            raise ValueError("HGT must be a complete 1201x1201 or 3601x3601 signed big-endian grid")
        self.file = self.path.open('rb')
        try:
            self.data = mmap.mmap(self.file.fileno(), 0, access=mmap.ACCESS_READ)
        except BaseException:
            self.file.close()
            raise

    def close(self):
        self.data.close()
        self.file.close()

    def height(self, row, col):
        return struct.unpack_from('>h', self.data, 2*(row*self.n+col))[0]

    def coordinate(self, edge, level):
        node, vertical = divmod(edge, 2)
        row, col = divmod(node, self.n)
        a = self.height(row, col)
        b = self.height(row+vertical, col+(not vertical))
        fraction = (level-a)/(b-a)
        return [self.west+(col+(fraction if not vertical else 0))/(self.n-1),
                self.south+1-(row+(fraction if vertical else 0))/(self.n-1)]


def coverage(index, bounds):
    if bounds:
        west, south, east, north = bounds
        if not all(math.isfinite(v) for v in bounds) or not (-180 <= west < east <= 180 and -90 <= south < north <= 90):
            raise ValueError("Bounds must be finite west south east north; split dateline regions first")
        return [(west, south, east, north)]
    regions = []
    with Path(index).open(encoding='utf-8', newline='') as source:
        for row in csv.reader(source):
            if not row or row[0].startswith('#'):
                continue
            if len(row) != 5 or len(regions) >= 4096:
                raise ValueError("Invalid/oversized map coverage index")
            south, west, north, east = (int(v)/1e6 for v in row[1:])
            if not (-180 <= west < east <= 180 and -90 <= south < north <= 90):
                raise ValueError("Invalid map coverage bounds")
            regions.append((west, south, east, north))
    if not regions:
        raise ValueError("Map index has no coverage")
    return regions


def columns(grid, row, regions):
    north = grid.south+1-row/(grid.n-1)
    south = north-1/(grid.n-1)
    intervals = []
    for west, low, east, high in regions:
        if north <= low or south >= high:
            continue
        first = max(0, math.floor((west-grid.west)*(grid.n-1)))
        last = min(grid.n-1, math.ceil((east-grid.west)*(grid.n-1)))
        if first < last:
            intervals.append((first, last))
    end = -1
    for first, last in sorted(intervals):
        first = max(first, end)
        if first < last:
            yield from range(first, last)
        end = max(end, last)


def make_graph(db, grid, regions, interval, max_cells, max_segments):
    db.execute('CREATE TABLE edges(id INTEGER PRIMARY KEY, level INTEGER, a INTEGER, b INTEGER, used INTEGER DEFAULT 0)')
    cells = segments = 0
    last_report = time.monotonic()
    for row in range(grid.n-1):
        for col in columns(grid, row, regions):
            cells += 1
            if cells > max_cells:
                raise ValueError("Contour cell limit exceeded; reduce coverage or increase --max-cells")
            heights = (grid.height(row,col), grid.height(row,col+1),
                       grid.height(row+1,col+1), grid.height(row+1,col))
            if any(z == VOID or not -12000 <= z <= 12000 for z in heights):
                continue
            low = math.floor(min(heights)/interval)+1
            high = math.floor(max(heights)/interval)
            if high-low > 256:
                raise ValueError("Too many contour levels in one cell; increase interval/check source")
            edges = (2*(row*grid.n+col), 2*(row*grid.n+col+1)+1,
                     2*((row+1)*grid.n+col), 2*(row*grid.n+col)+1)
            for multiplier in range(low, high+1):
                level = multiplier*interval
                for first, second in cell_segments(heights, level):
                    a, b = edges[first], edges[second]
                    if grid.coordinate(a,level) == grid.coordinate(b,level):
                        continue
                    segments += 1
                    if segments > max_segments:
                        raise ValueError("Contour segment limit exceeded; increase interval/reduce coverage")
                    db.execute('INSERT INTO edges(level,a,b) VALUES(?,?,?)', (level,a,b))
        if row % 50 == 0:
            db.commit()
        if time.monotonic()-last_report >= 5:
            print(f"{grid.path.name}: {cells:,} cells / {segments:,} contour segments", flush=True)
            last_report = time.monotonic()
    db.execute('CREATE INDEX edge_a ON edges(level,a,used)')
    db.execute('CREATE INDEX edge_b ON edges(level,b,used)')
    db.execute('CREATE INDEX edge_unused ON edges(used,id)')
    db.commit()
    return cells, segments


def lines(db, grid, max_points=4096):
    """Walk each segment once. Disk graph avoids unbounded in-memory stitching.

    An interior starting edge splits an open contour into two joined lines;
    long lines split at max_points with a shared endpoint. Closed loops remain
    closed geometrically. No source segment is silently omitted or joined
    across a void. The graph vertex IDs identify exact shared raster edges.
    """
    if max_points < 2:
        raise ValueError("Contour line point limit must be at least two")
    while True:
        seed = db.execute('SELECT id,level,a,b FROM edges WHERE used=0 ORDER BY id LIMIT 1').fetchone()
        if seed is None:
            break
        ident, level, a, b = seed
        db.execute('UPDATE edges SET used=1 WHERE id=?', (ident,))
        for origin, current, include_seed in ((a,b,True), (a,a,False)):
            points = [grid.coordinate(origin,level)]
            if include_seed:
                points.append(grid.coordinate(current,level))
                if len(points)>=max_points:
                    yield level,points
                    points=[points[-1]]
            while True:
                edge = db.execute('SELECT id,a,b FROM edges WHERE level=? AND a=? AND used=0 LIMIT 1', (level,current)).fetchone()
                if edge is None:
                    edge = db.execute('SELECT id,a,b FROM edges WHERE level=? AND b=? AND used=0 LIMIT 1', (level,current)).fetchone()
                if edge is None:
                    break
                ident, start, end = edge
                db.execute('UPDATE edges SET used=1 WHERE id=?', (ident,))
                current = end if start == current else start
                points.append(grid.coordinate(current,level))
                if len(points) >= max_points:
                    yield level, points
                    points = [points[-1]]
            if len(points) >= 2:
                yield level, points


def clipped_lines(points, regions):
    # Raster cells straddle requested boundaries. Clip the finished line so
    # mask edges do not grow the coverage by a full 90 m SRTM cell.
    latlon=[(lat,lon) for lon,lat in points]
    south=min(p[0] for p in latlon);north=max(p[0] for p in latlon)
    west=min(p[1] for p in latlon);east=max(p[1] for p in latlon)
    for low_lon,low_lat,high_lon,high_lat in regions:
        if east<low_lon or west>high_lon or north<low_lat or south>high_lat:
            continue
        for part in clipped_parts(latlon,(low_lat,low_lon,high_lat,high_lon)):
            if len(part)>=2 and any(p!=part[0] for p in part[1:]):
                yield [[lon,lat] for lat,lon in part]


def generate(tiles, output, *, bounds=None, map_index=None, interval=20,
             max_cells=2000000, max_segments=500000, max_output_mb=64):
    if not isinstance(interval,int) or not 1 <= interval <= 1000:
        raise ValueError("Contour interval must be an integer between 1 and 1000 meters")
    if bool(bounds) == bool(map_index):
        raise ValueError("Choose exactly one of --bounds or --map-index")
    if min(max_cells,max_segments,max_output_mb) <= 0:
        raise ValueError("Contour limits must be positive")
    regions = coverage(map_index,bounds)
    output = Path(output).resolve()
    if output.exists():
        raise FileExistsError(f"Output already exists; preserve it or choose a new path: {output}")
    tiles = list(dict.fromkeys(Path(tile).resolve() for tile in tiles))
    if not tiles or len(tiles) > 64:
        raise ValueError("Supply between 1 and 64 terrain grids")
    supplied={tile_corner(tile) for tile in tiles}
    if len(supplied)!=len(tiles):
        raise ValueError("Duplicate terrain coverage; supply only one grid per southwest corner")
    required=set()
    for west,south,east,north in regions:
        for lat in range(math.floor(south),math.ceil(north)):
            for lon in range(math.floor(west),math.ceil(east)):
                required.add((lat,lon))
                if len(required)>64:
                    raise ValueError("Coverage needs more than 64 terrain grids; reduce region")
    missing=required-supplied
    if missing:
        names=[f"{'S' if lat<0 else 'N'}{abs(lat):02d}{'W' if lon<0 else 'E'}{abs(lon):03d}.hgt" for lat,lon in sorted(missing)]
        raise ValueError("Missing terrain grids for requested coverage: "+', '.join(names))
    output.parent.mkdir(parents=True,exist_ok=True)
    stats = dict(cells=0,segments=0,features=0,bytes=0)
    with tempfile.TemporaryDirectory(prefix='.contours-',dir=output.parent) as temporary:
        stage = Path(temporary)
        staged = stage/'contours.geojson'
        with staged.open('wb') as target:
            target.write(b'{"type":"FeatureCollection","features":[')
            for number, tile in enumerate(tiles):
                grid = HgtGrid(tile)
                db = sqlite3.connect(stage/f'{number}.sqlite3')
                try:
                    db.execute('PRAGMA cache_size=-4096')
                    db.execute('PRAGMA temp_store=FILE')
                    db.execute('PRAGMA journal_mode=OFF')
                    cells, segments = make_graph(db,grid,regions,interval,
                        max_cells-stats['cells'], max_segments-stats['segments'])
                    stats['cells'] += cells
                    stats['segments'] += segments
                    for level, points in lines(db,grid):
                        for part in clipped_lines(points,regions):
                            feature = dict(type='Feature',properties=dict(map_type='contour',
                                name=f'{level} m',ele=level,contour_interval_m=interval,
                                source=f'SRTM {tile.name}'),geometry=dict(type='LineString',coordinates=part))
                            data = (',' if stats['features'] else '').encode()+json.dumps(feature,separators=(',',':')).encode()
                            if target.tell()+len(data)+2 > max_output_mb*1048576:
                                raise ValueError("Contour GeoJSON exceeds output size limit")
                            target.write(data)
                            stats['features'] += 1
                    db.commit()
                finally:
                    db.close()
                    grid.close()
            target.write(b']}')
        stats['bytes'] = staged.stat().st_size
        if not stats['features']:
            raise ValueError("No contour segments in this coverage; check tiles/bounds/interval")
        staged.rename(output) # Refuse replacement of an existing output on Windows.
    print(f"Saved {stats['features']:,} contour lines ({stats['bytes']/1048576:.2f} MiB) to {output}",flush=True)
    return stats


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('tiles',nargs='+',type=Path)
    parser.add_argument('--output',required=True,type=Path)
    area = parser.add_mutually_exclusive_group(required=True)
    area.add_argument('--bounds',nargs=4,type=float,metavar=('WEST','SOUTH','EAST','NORTH'))
    area.add_argument('--map-index',type=Path)
    parser.add_argument('--interval',type=int,default=20)
    parser.add_argument('--max-cells',type=int,default=2000000)
    parser.add_argument('--max-segments',type=int,default=500000)
    parser.add_argument('--max-output-mb',type=int,default=64)
    args = parser.parse_args()
    try:
        generate(**vars(args))
    except (OSError,ValueError,sqlite3.Error) as error:
        parser.exit(1,f'Contour generation failed: {error}\n')
    except KeyboardInterrupt:
        parser.exit(130,'Cancelled; no incomplete contour file was published.\n')


if __name__ == '__main__':
    main()
