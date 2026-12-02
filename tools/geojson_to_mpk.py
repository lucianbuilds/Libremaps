#!/usr/bin/env python3
"""Stream OSM GeoJSON into compact MPK2 map packs and an offline search index.

No third-party Python packages are required. See tools/MAP_GENERATION.md.
"""
from __future__ import annotations

import argparse
import csv
import json
import itertools
import math
import shutil
import sqlite3
import struct
import sys
import tempfile
import time
from collections import OrderedDict
from contextlib import contextmanager
from pathlib import Path

HEADER = struct.Struct("<4sHiiiiI")
FEATURE_V1 = struct.Struct("<BBBB")
FEATURE = struct.Struct("<BBBBBB")
POINT = struct.Struct("<ii")
MAX_RECORD_POINTS = 96
GEOMETRY_POINT, GEOMETRY_LINE, GEOMETRY_POLYGON = 0, 1, 2
FEATURE_START, FEATURE_END, RING_START, RING_END, RING_HOLE = 1, 2, 4, 8, 16
METERS_PER_DEGREE = 111320.0
TYPES = {
    "major_road": 1, "road": 2, "trail": 3, "river": 4, "water": 5,
    "park": 6, "contour": 7, "boundary": 8, "mountain": 9, "summit": 10,
    "railway": 11, "building": 12, "poi": 13, "hazard": 14,
}


def as_type(properties: dict, geometry_type=None) -> str | None:
    explicit = str(properties.get("map_type", "")).lower()
    if explicit in TYPES:
        return explicit
    if (properties.get("hazard") or properties.get("natural") in {"cliff", "bare_rock"}
            or properties.get("avalanche") or properties.get("landslide")
            or properties.get("burn_area") or properties.get("ford") in {"yes", "stepping_stones"}
            or properties.get("slope_class") in {"steep", "avalanche"}):
        return "hazard"
    highway = str(properties.get("highway", "")).lower()
    if highway and geometry_type in {"Point", "MultiPoint"}:
        if highway == "trailhead" or (properties.get("name") and highway in {
                "bus_stop", "platform", "motorway_junction", "elevator"}):
            return "poi"
        return None  # Traffic controls/lights are not roads or useful map icons.
    if highway in {"path", "footway", "track", "cycleway", "bridleway", "steps"}:
        return "trail"
    if highway in {"motorway", "trunk", "primary", "secondary",
                   "motorway_link", "trunk_link", "primary_link", "secondary_link"}:
        return "major_road"
    if highway:
        return "road"
    if properties.get("railway"):
        if geometry_type in {"Point", "MultiPoint"}:
            return "poi" if properties.get("railway") in {"station", "halt", "tram_stop"} else None
        return "railway"
    if properties.get("waterway"):
        if geometry_type in {"Point", "MultiPoint"}:
            return "poi" if properties.get("name") or properties.get("waterway") in {"weir", "dam"} else None
        return "river"
    if properties.get("water") or properties.get("natural") == "water":
        return "water"
    if (properties.get("leisure") in {"park", "nature_reserve"}
            or properties.get("boundary") == "protected_area"
            or properties.get("landuse") in {"forest", "recreation_ground"}):
        return "park"
    if properties.get("boundary") or properties.get("access") == "private":
        return "boundary"
    if properties.get("building"):
        return "building"
    natural = str(properties.get("natural", "")).lower()
    if natural in {"spring", "waterfall"}:
        return "poi"
    if natural == "peak":
        return "summit"
    if natural in {"mountain_range", "ridge"}:
        return "mountain"
    if properties.get("contour") is not None:
        return "contour"
    if properties.get("name") or properties.get("amenity") or properties.get("tourism"):
        return "poi"
    return None  # Omit untagged utility nodes and unsupported unnamed objects.


def zoom_for(type_name: str) -> int:
    return {"major_road": 1, "water": 1, "park": 2, "road": 3,
            "river": 3, "railway": 3, "trail": 4, "boundary": 3,
            "contour": 4, "building": 5, "poi": 4, "mountain": 3,
            "summit": 4, "hazard": 3}[type_name]


def clean_name(value) -> str:
    # The firmware CSV parser does not support CSV quotes or embedded commas.
    text = " ".join(str(value or "").replace(",", " ").replace('"', " ").split())
    return text.encode("utf-8", "replace")[:47].decode("utf-8", "ignore")


def coordinate(value) -> tuple[float, float]:
    if not isinstance(value, (list, tuple)) or len(value) < 2:
        raise ValueError("Invalid GeoJSON coordinate")
    try:
        lon, lat = float(value[0]), float(value[1])
    except (TypeError, ValueError) as error:
        raise ValueError("GeoJSON coordinates must be numeric longitude/latitude") from error
    if not math.isfinite(lat) or not math.isfinite(lon) or abs(lat) > 90 or abs(lon) > 180:
        raise ValueError("Coordinates must be finite WGS84 longitude/latitude")
    return lat, lon


def geometry_parts(geometry: dict):
    """Yield separate coordinate sequences; MultiPoint must not become a line."""
    if not isinstance(geometry, dict):
        raise ValueError("Feature geometry must be an object or null")
    kind, coords = geometry.get("type"), geometry.get("coordinates")
    if kind == "GeometryCollection":
        for child in geometry.get("geometries", []):
            yield from geometry_parts(child)
        return
    if not coords:
        return
    if kind == "Point":
        yield [coordinate(coords)]
    elif kind == "MultiPoint":
        for point in coords:
            yield [coordinate(point)]
    elif kind == "LineString":
        yield [coordinate(point) for point in coords]
    elif kind in {"Polygon", "MultiLineString"}:
        for line in coords:
            yield [coordinate(point) for point in line]
    elif kind == "MultiPolygon":
        for polygon in coords:
            for ring in polygon:
                yield [coordinate(point) for point in ring]
    else:
        raise ValueError(f"Unsupported GeoJSON geometry: {kind!r}")


def geometries(geometry):
    if not isinstance(geometry, dict):
        raise ValueError("Feature geometry must be an object or null")
    if geometry.get("type") == "GeometryCollection":
        for child in geometry.get("geometries", []):
            yield from geometries(child)
    else:
        yield geometry


def geometry_polygons(geometry):
    coordinates = geometry.get("coordinates") or []
    polygons = [coordinates] if geometry.get("type") == "Polygon" else coordinates
    for polygon in polygons:
        rings = []
        for raw_ring in polygon:
            # Preserve ring topology; independent Douglas-Peucker can cross holes.
            ring = simplify([coordinate(point) for point in raw_ring], 0)
            if ring and ring[0] != ring[-1]:
                ring.append(ring[0])
            if len(ring) < 4:
                raise ValueError("A polygon ring needs three distinct vertices and closure")
            rings.append(ring)
        if rings:
            yield rings


def in_ring(point, ring):
    """Even/odd containment, independent of clockwise/counterclockwise winding."""
    lat, lon = point
    inside = False
    for a, b in zip(ring, ring[1:]):
        if (a[0] > lat) != (b[0] > lat):
            crossing_lon = a[1] + (b[1] - a[1]) * (lat - a[0]) / (b[0] - a[0])
            if lon < crossing_lon:
                inside = not inside
    return inside


def in_polygon(point, rings):
    return in_ring(point, rings[0]) and not any(in_ring(point, hole) for hole in rings[1:])


def polygon_intersects_tile(rings, bounds):
    # Include wholly interior cells, and exclude cells wholly inside a hole.
    center = ((bounds[0] + bounds[2]) / 2, (bounds[1] + bounds[3]) / 2)
    if in_polygon(center, rings):
        return True
    for ring in rings:
        for a, b in zip(ring, ring[1:]):
            if clip_segment(a, b, bounds) is not None:
                return True
    return False


def representative_polygon_point(rings):
    """Area centroid when it is in the polygon; boundary fallback for concavity."""
    ring = rings[0]
    twice_area = lat_sum = lon_sum = 0.0
    # Translate first to avoid cancellation at large absolute longitudes.
    lat_origin, lon_origin = ring[0]
    for a, b in zip(ring, ring[1:]):
        alat, alon = a[0] - lat_origin, a[1] - lon_origin
        blat, blon = b[0] - lat_origin, b[1] - lon_origin
        cross = alon * blat - blon * alat
        twice_area += cross
        lat_sum += (alat + blat) * cross
        lon_sum += (alon + blon) * cross
    if twice_area:
        center = lat_origin + lat_sum / (3 * twice_area), lon_origin + lon_sum / (3 * twice_area)
        if in_polygon(center, rings):
            return center
    return ring[0]


def feature_name(properties):
    supplied = properties.get("name") or properties.get("ref")
    if supplied:
        return clean_name(supplied)
    for tag, names in (
            ("amenity", {"drinking_water": "Drinking water", "toilets": "Toilets",
                         "shelter": "Shelter", "parking": "Parking"}),
            ("tourism", {"camp_site": "Campsite", "picnic_site": "Picnic site",
                         "viewpoint": "Viewpoint"}),
            ("highway", {"trailhead": "Trailhead"}),
            ("natural", {"spring": "Spring", "waterfall": "Waterfall"}),
            ("railway", {"station": "Station", "halt": "Station", "tram_stop": "Tram stop"})):
        if properties.get(tag) in names:
            return names[properties[tag]]
    return ""


def feature_keywords(properties):
    words = []
    for key in ("map_type", "amenity", "tourism", "highway", "natural", "waterway",
                "water", "leisure", "landuse", "railway", "boundary", "hazard", "ford"):
        value = properties.get(key)
        if value and isinstance(value, (str, int, float)):
            words.append(str(value))
    text = " ".join(" ".join(words).replace(",", " ").replace('"', " ").split())
    return text.encode("utf-8", "replace")[:79].decode("utf-8", "ignore")


def chunks(points, size=MAX_RECORD_POINTS):
    """Split finitely, retaining exactly one shared endpoint between records."""
    if size < 2:
        raise ValueError("A line record needs at least two points")
    for start in range(0, max(1, len(points) - 1), size - 1):
        yield points[start:start + size]


def simplify(points, tolerance_m):
    """Iterative Douglas-Peucker in a local metric plane, with closed-ring guard."""
    unique = []
    previous = None
    for point in points:
        encoded = (round(point[0] * 1e6), round(point[1] * 1e6))
        if encoded != previous:
            unique.append(point)
            previous = encoded
    if len(unique) <= 2 or tolerance_m == 0:
        return unique
    closed = unique[0] == unique[-1]
    longitude_scale = METERS_PER_DEGREE * max(0.01, math.cos(math.radians(unique[0][0])))
    origin_lat, origin_lon = unique[0]
    xy = [((lon - origin_lon) * longitude_scale,
           (lat - origin_lat) * METERS_PER_DEGREE) for lat, lon in unique]
    keep = {0, len(unique) - 1}
    stack = [(0, len(unique) - 1)]
    squared_tolerance = tolerance_m * tolerance_m
    while stack:
        start, end = stack.pop()
        ax, ay = xy[start]
        bx, by = xy[end]
        dx, dy = bx - ax, by - ay
        length = dx * dx + dy * dy
        farthest, distance = None, squared_tolerance
        for index in range(start + 1, end):
            px, py = xy[index]
            along = max(0.0, min(1.0, ((px - ax) * dx + (py - ay) * dy) / length)) if length else 0
            candidate = (px - ax - along * dx) ** 2 + (py - ay - along * dy) ** 2
            if candidate > distance:
                farthest, distance = index, candidate
        if farthest is not None:
            keep.add(farthest)
            stack.extend(((start, farthest), (farthest, end)))
    result = [unique[index] for index in sorted(keep)]
    return unique if closed and len(result) < 4 else result


def tile_longitude_size(row, size_km):
    # Every coordinate in one latitude band uses exactly the same longitude grid.
    latitude = (row + 0.5) * size_km / 111.32
    return size_km / (111.32 * max(0.2, math.cos(math.radians(latitude))))


def tile_key(lat, lon, size_km):
    row = math.floor(lat / (size_km / 111.32))
    return row, math.floor(lon / tile_longitude_size(row, size_km))


def tile_bounds(key, size_km):
    lat_size = size_km / 111.32
    lon_size = tile_longitude_size(key[0], size_km)
    return (max(-90.0, key[0] * lat_size), max(-180.0, key[1] * lon_size),
            min(90.0, (key[0] + 1) * lat_size), min(180.0, (key[1] + 1) * lon_size))


def candidate_tiles(points, size_km, limit):
    min_lat, max_lat = min(p[0] for p in points), max(p[0] for p in points)
    min_lon, max_lon = min(p[1] for p in points), max(p[1] for p in points)
    if max_lon - min_lon > 180:
        raise ValueError("Antimeridian-crossing geometry needs to be split before conversion")
    first_row = tile_key(min_lat, min_lon, size_km)[0]
    last_row = tile_key(max_lat, max_lon, size_km)[0]
    candidates = 0
    for row in range(first_row, last_row + 1):
        lon_size = tile_longitude_size(row, size_km)
        first_col, last_col = math.floor(min_lon / lon_size), math.floor(max_lon / lon_size)
        candidates += last_col - first_col + 1
        if candidates > limit:
            raise ValueError(f"One geometry spans over {limit} tiles; crop the export or increase --max-feature-tiles")
        for col in range(first_col, last_col + 1):
            yield row, col


def clip_segment(a, b, bounds):
    """Liang-Barsky segment clipping, using (latitude, longitude) throughout."""
    min_lat, min_lon, max_lat, max_lon = bounds
    dlat, dlon = b[0] - a[0], b[1] - a[1]
    lower, upper = 0.0, 1.0
    for direction, distance in ((-dlat, a[0] - min_lat), (dlat, max_lat - a[0]),
                                (-dlon, a[1] - min_lon), (dlon, max_lon - a[1])):
        if direction == 0:
            if distance < 0:
                return None
        elif direction < 0:
            lower = max(lower, distance / direction)
        else:
            upper = min(upper, distance / direction)
        if lower > upper:
            return None
    return ((a[0] + lower * dlat, a[1] + lower * dlon),
            (a[0] + upper * dlat, a[1] + upper * dlon))


def clipped_parts(points, bounds):
    if len(points) == 1:
        lat, lon = points[0]
        if bounds[0] <= lat <= bounds[2] and bounds[1] <= lon <= bounds[3]:
            yield points
        return
    current = []
    for a, b in zip(points, points[1:]):
        clipped = clip_segment(a, b, bounds)
        if clipped is None:
            if current:
                yield current
                current = []
            continue
        start, end = clipped
        if current and (abs(current[-1][0] - start[0]) > 1e-10 or abs(current[-1][1] - start[1]) > 1e-10):
            yield current
            current = []
        if not current:
            current.append(start)
        if end != current[-1]:
            current.append(end)
    if current:
        yield current


class JsonFeatureStream:
    """Bound input buffering to one feature rather than the whole collection."""

    def __init__(self, path, max_feature_bytes=16 * 1024 * 1024):
        self.file = path.open("r", encoding="utf-8-sig")
        self.decoder = json.JSONDecoder()
        self.buffer = ""
        self.position = 0
        self.eof = False
        self.max_feature_bytes = max_feature_bytes

    def close(self):
        self.file.close()

    def _fill(self):
        if self.position:
            self.buffer = self.buffer[self.position:]
            self.position = 0
        if len(self.buffer) > self.max_feature_bytes:
            raise ValueError("A JSON value exceeds --max-feature-mb or the input is malformed")
        chunk = self.file.read(256 * 1024)
        if chunk:
            self.buffer += chunk
        else:
            self.eof = True

    def _space(self):
        while True:
            while self.position < len(self.buffer) and self.buffer[self.position].isspace():
                self.position += 1
            if self.position < len(self.buffer) or self.eof:
                return
            self._fill()

    def _expect(self, expected):
        self._space()
        if self.position >= len(self.buffer) or self.buffer[self.position] != expected:
            raise ValueError(f"Expected {expected!r} in GeoJSON")
        self.position += 1

    def _value(self):
        while True:
            self._space()
            try:
                value, end = self.decoder.raw_decode(self.buffer, self.position)
                if end - self.position > self.max_feature_bytes:
                    raise ValueError("A JSON value exceeds --max-feature-mb")
                self.position = end
                return value
            except json.JSONDecodeError:
                if self.eof:
                    raise
                self._fill()

    def features(self):
        self._expect("{")
        found = False
        collection_type = None
        while True:
            key = self._value()
            if not isinstance(key, str):
                raise ValueError("GeoJSON object keys must be strings")
            self._expect(":")
            if key == "features":
                if found:
                    raise ValueError("Duplicate GeoJSON features array")
                found = True
                self._expect("[")
                self._space()
                if self.position < len(self.buffer) and self.buffer[self.position] != "]":
                    while True:
                        feature = self._value()
                        if not isinstance(feature, dict) or feature.get("type") != "Feature":
                            raise ValueError("Each entry must be a GeoJSON Feature")
                        yield feature
                        self._space()
                        if self.position < len(self.buffer) and self.buffer[self.position] == "]":
                            break
                        self._expect(",")
                self._expect("]")
            else:
                value = self._value()
                if key == "type":
                    collection_type = value
            self._space()
            if self.position < len(self.buffer) and self.buffer[self.position] == "}":
                self.position += 1
                break
            self._expect(",")
        self._space()
        if self.position != len(self.buffer) or not self.eof:
            raise ValueError("Unexpected data after the GeoJSON collection")
        if not found or collection_type != "FeatureCollection":
            raise ValueError("Input must be a GeoJSON FeatureCollection")


class PackWriter:
    """Bound open handles, tiles and output bytes; write records directly to disk."""

    def __init__(self, maps_dir, tile_km, max_tiles=4096, max_output_bytes=256 * 1024 * 1024):
        self.maps_dir = maps_dir
        self.tile_km = tile_km
        self.max_tiles = max_tiles
        self.max_output_bytes = max_output_bytes
        self.total_bytes = 0
        self.total_records = 0
        self.info = {}
        self.open_files = OrderedDict()
        self.parts_dir = maps_dir / ".parts"
        self.parts_dir.mkdir()

    def write(self, key, type_code, min_zoom, name, points,
              geometry=GEOMETRY_LINE, flags=FEATURE_START | FEATURE_END):
        if not 1 <= len(points) <= MAX_RECORD_POINTS:
            raise ValueError("Invalid MPK2 record point count")
        if geometry not in {GEOMETRY_POINT, GEOMETRY_LINE, GEOMETRY_POLYGON} or flags & ~31:
            raise ValueError("Invalid MPK2 geometry or group flags")
        if geometry == GEOMETRY_POINT and len(points) != 1:
            raise ValueError("An MPK2 point record needs exactly one point")
        if geometry in {GEOMETRY_LINE, GEOMETRY_POLYGON} and len(points) < 2:
            raise ValueError("An MPK2 edge record needs at least two points")
        encoded = clean_name(name).encode("utf-8")
        added_bytes = FEATURE.size + len(encoded) + POINT.size * len(points)
        if key not in self.info:
            if len(self.info) >= self.max_tiles:
                raise ValueError("Export exceeds --max-tiles; crop the export")
            added_bytes += HEADER.size
        if self.total_bytes + added_bytes > self.max_output_bytes:
            raise ValueError("Generated maps exceed --max-output-mb; crop the export or increase the limit")
        if key not in self.info:
            path = self.maps_dir / f"tile_{key[0]}_{key[1]}.mpk"
            self.info[key] = {"path": path, "bounds": tile_bounds(key, self.tile_km), "count": 0, "parts": {}}
        entry = self.info[key]
        # Geographic features stay contiguous within each bucket. Backgrounds are
        # published first even when GeoJSON mixes road ways and area relations.
        layer_order = {6: 0, 5: 1, 12: 2, 8: 3, 14: 4, 11: 5,
                       4: 6, 2: 7, 1: 8, 3: 9, 7: 10, 9: 11, 10: 12, 13: 13}
        bucket = layer_order[type_code]
        part_key = key, bucket
        output = self.open_files.pop(part_key, None)
        if output is None:
            part_path = self.parts_dir / f"{key[0]}_{key[1]}_{bucket}.bin"
            entry["parts"][bucket] = part_path
            output = part_path.open("ab")
        output.write(FEATURE.pack(type_code, min_zoom, len(points), len(encoded), geometry, flags))
        output.write(encoded)
        for lat, lon in points:
            output.write(POINT.pack(round(lat * 1e6), round(lon * 1e6)))
        entry["count"] += 1
        self.total_records += 1
        self.total_bytes += added_bytes
        self.open_files[part_key] = output
        if len(self.open_files) > 24:
            _, old_file = self.open_files.popitem(last=False)
            old_file.close()

    def close(self):
        for output in self.open_files.values():
            output.close()
        self.open_files.clear()

    def finish(self):
        self.close()
        with (self.maps_dir / "index.csv").open("w", newline="", encoding="utf-8") as index:
            rows = csv.writer(index)
            rows.writerow(["# filename", "minLatE6", "minLonE6", "maxLatE6", "maxLonE6"])
            for _, entry in sorted(self.info.items()):
                bounds = [round(v * 1e6) for v in entry["bounds"]]
                with entry["path"].open("wb") as output:
                    output.write(HEADER.pack(b"MPK2", 2, *bounds, entry["count"]))
                    for _, part_path in sorted(entry["parts"].items()):
                        with part_path.open("rb") as part:
                            shutil.copyfileobj(part, output, length=64 * 1024)
                rows.writerow([entry["path"].name, *bounds])
        if self.parts_dir.resolve().parent != self.maps_dir.resolve():
            raise ValueError("Invalid temporary map record directory")
        shutil.rmtree(self.parts_dir)


def write_line_group(writer, key, type_name, name, points, geometry=GEOMETRY_LINE):
    if geometry == GEOMETRY_LINE:
        # Rectangle tangencies and sub-E6 segments can become singleton edges.
        # Keep their source type semantics rather than inventing point icons.
        points = simplify(points, 0)
        if len(points) < 2:
            return
    for index, segment in enumerate(chunks(points)):
        flags = FEATURE_START if index == 0 else 0
        if index * (MAX_RECORD_POINTS - 1) + MAX_RECORD_POINTS >= len(points):
            flags |= FEATURE_END
        if segment:
            writer.write(key, TYPES[type_name], zoom_for(type_name), name, segment, geometry, flags)


def write_polygon_group(writer, key, type_name, name, rings):
    for ring_index, ring in enumerate(rings):
        for index, segment in enumerate(chunks(ring)):
            last = index * (MAX_RECORD_POINTS - 1) + MAX_RECORD_POINTS >= len(ring)
            flags = RING_HOLE if ring_index else 0
            if index == 0:
                flags |= RING_START
                if ring_index == 0:
                    flags |= FEATURE_START
            if last:
                flags |= RING_END
                if ring_index == len(rings) - 1:
                    flags |= FEATURE_END
            writer.write(key, TYPES[type_name], zoom_for(type_name), name, segment,
                         GEOMETRY_POLYGON, flags)


class PublicationRecoveryError(OSError):
    """Staged backups must remain available when publication cannot roll back."""


@contextmanager
def staging_directory(output):
    stage = Path(tempfile.mkdtemp(prefix=".map-convert-", dir=output)).resolve()
    if stage.parent != output.resolve():
        raise ValueError("Invalid staging path")
    preserve = False
    try:
        yield stage
    except PublicationRecoveryError:
        preserve = True
        raise
    finally:
        if not preserve:
            # Only this freshly-created, validated child directory is removed.
            if stage.resolve().parent != output.resolve():
                raise ValueError("Staging directory moved outside the output root")
            shutil.rmtree(stage)


def publish(stage, output):
    """Only replace maps/search after conversion completes; roll back move errors."""
    moved_old, moved_new = [], []
    for name in ("maps", "search"):
        target = output / name
        if target.is_symlink() or target.resolve().parent != output.resolve():
            raise ValueError(f"Refusing to replace linked output folder: {target}")
        if target.exists() and not target.is_dir():
            raise ValueError(f"Output target is not a directory: {target}")
    try:
        for name in ("maps", "search"):
            target = output / name
            if target.exists():
                target.rename(stage / f"previous_{name}")
                moved_old.append(name)
            (stage / name).rename(target)
            moved_new.append(name)
    except BaseException as publication_error:
        try:
            for name in reversed(moved_new):
                (output / name).rename(stage / name)
            for name in reversed(moved_old):
                (stage / f"previous_{name}").rename(output / name)
        except BaseException as rollback_error:
            raise PublicationRecoveryError(
                f"Could not restore map folders after {publication_error}. "
                f"Backups have been kept at {stage}; restore previous_maps/previous_search manually. "
                f"Restore error: {rollback_error}") from rollback_error
        raise


def convert(geojson, output, *, tile_km=10.0, simplify_m=2.0, max_feature_mb=16,
            max_feature_tiles=4096, max_tiles=4096, max_output_mb=256, progress_every=5000,
            contour_interval=0, overlays=()):
    geojson, output = Path(geojson).resolve(), Path(output).resolve()
    sources = list(dict.fromkeys([geojson]+[Path(source).resolve() for source in overlays]))
    if len(sources)>65:
        raise ValueError("Too many GeoJSON overlay inputs")
    for source in sources:
        if not source.is_file():
            raise ValueError(f"Input GeoJSON not found: {source}")
    for folder in (output / "maps", output / "search"):
        if any(source.is_relative_to(folder) for source in sources):
            raise ValueError("Move the input GeoJSON outside maps/search before conversion")
    if not math.isfinite(tile_km) or not 0.1 <= tile_km <= 100:
        raise ValueError("--tile-km must be between 0.1 and 100")
    if not math.isfinite(simplify_m) or not 0 <= simplify_m <= 1000:
        raise ValueError("--simplify-m must be between 0 and 1000")
    if min(max_feature_mb, max_feature_tiles, max_tiles, max_output_mb, progress_every) <= 0:
        raise ValueError("Size limits and progress interval must be positive")
    if not math.isfinite(contour_interval) or contour_interval < 0:
        raise ValueError("--contour-interval must be zero (unknown) or positive meters")
    output.mkdir(parents=True, exist_ok=True)
    started = time.monotonic()
    stats = {"features": 0, "records": 0, "places": 0, "tiles": 0, "bytes": 0,
             "input_points": 0, "simplified_points": 0, "skipped": 0}
    print(f"Reading {geojson.name} ({geojson.stat().st_size / 1048576:.1f} MiB); "
          f"{tile_km:g} km tiles, {simplify_m:g} m simplification", flush=True)
    with staging_directory(output) as stage:
        maps_dir, search_dir = stage / "maps", stage / "search"
        maps_dir.mkdir()
        search_dir.mkdir()
        writer = PackWriter(maps_dir, tile_km, max_tiles, max_output_mb * 1048576)
        streams = []
        db = sqlite3.connect(stage / "places.sqlite3")
        db.execute("PRAGMA temp_store=FILE")
        db.execute("PRAGMA cache_size=-4096")
        db.execute("PRAGMA journal_mode=OFF")
        db.execute("""CREATE TABLE places (
            name TEXT NOT NULL, type TEXT NOT NULL, lat INTEGER NOT NULL, lon INTEGER NOT NULL,
            keywords TEXT NOT NULL,
            PRIMARY KEY (name, type, lat, lon)) WITHOUT ROWID""")
        last_progress = time.monotonic()
        try:
            for source in sources:
                streams.append(JsonFeatureStream(source,max_feature_mb*1048576))
            for feature in itertools.chain.from_iterable(stream.features() for stream in streams):
                stats["features"] += 1
                props = feature.get("properties") or {}
                if not isinstance(props, dict):
                    raise ValueError("Feature properties must be an object or null")
                # Some GIS exports preserve OSM tags in a nested 'tags' object.
                if isinstance(props.get("tags"), dict):
                    props = {**props, **props["tags"]}
                if str(props.get('map_type','')).lower()=='contour' and 'contour_interval_m' in props:
                    try:
                        supplied_interval=float(props['contour_interval_m'])
                    except (TypeError,ValueError) as error:
                        raise ValueError("Contour source interval must be numeric meters") from error
                    if not math.isfinite(supplied_interval) or supplied_interval<=0:
                        raise ValueError("Contour source interval must be positive meters")
                    if contour_interval and contour_interval!=supplied_interval:
                        raise ValueError("Conflicting contour intervals; use one consistent source interval")
                    contour_interval=supplied_interval
                name = feature_name(props)
                place = None
                place_type = None
                used = False
                for geometry in geometries(feature.get("geometry") or {}):
                    kind = geometry.get("type")
                    type_name = as_type(props, kind)
                    if type_name is None:
                        continue
                    used = True
                    if kind in {"Polygon", "MultiPolygon"} and type_name in {"water", "park", "building", "poi"}:
                        for rings in geometry_polygons(geometry):
                            source_points = sum(len(ring) for ring in rings)
                            stats["input_points"] += source_points
                            stats["simplified_points"] += source_points
                            representative = representative_polygon_point(rings)
                            if place is None:
                                place, place_type = representative, type_name
                            if type_name == "poi":
                                # An amenity footprint represents one POI, not a
                                # marker on every final vertex of its boundary.
                                key = tile_key(*representative, tile_km)
                                write_line_group(writer, key, type_name, name, [representative], GEOMETRY_POINT)
                            else:
                                for key in candidate_tiles(rings[0], tile_km, max_feature_tiles):
                                    if polygon_intersects_tile(rings, tile_bounds(key, tile_km)):
                                        write_polygon_group(writer, key, type_name, name, rings)
                    else:
                        for part in geometry_parts(geometry):
                            stats["input_points"] += len(part)
                            if place is None and part:
                                place, place_type = part[len(part) // 2], type_name
                            points = simplify(part, simplify_m)
                            stats["simplified_points"] += len(points)
                            if not points:
                                continue
                            for key in candidate_tiles(points, tile_km, max_feature_tiles):
                                for clipped in clipped_parts(points, tile_bounds(key, tile_km)):
                                    write_line_group(writer, key, type_name, name, clipped,
                                                     GEOMETRY_POINT if len(part) == 1 else GEOMETRY_LINE)
                if not used:
                    stats["skipped"] += 1
                if name and place is not None and place_type != 'contour':
                    db.execute("INSERT OR IGNORE INTO places VALUES (?, ?, ?, ?, ?)",
                               (name, place_type, round(place[0] * 1e6), round(place[1] * 1e6),
                                feature_keywords(props)))
                now = time.monotonic()
                if stats["features"] % progress_every == 0 or now - last_progress >= 5:
                    db.commit()
                    print(f"Processed {stats['features']:,} features; {writer.total_records:,} records; "
                          f"{len(writer.info):,} tiles; {writer.total_bytes / 1048576:.1f} MiB", flush=True)
                    last_progress = now
            writer.finish()
            db.commit()
            stats["places"] = db.execute("SELECT COUNT(*) FROM places").fetchone()[0]
            with (search_dir / "places.csv").open("w", newline="", encoding="utf-8") as search:
                csv_writer = csv.writer(search)
                csv_writer.writerow(["# name", "type", "latE6", "lonE6", "keywords"])
                for row in db.execute("SELECT name, type, lat, lon, keywords FROM places ORDER BY name, lat, lon"):
                    csv_writer.writerow(row)
            from build_search_tiles import build as build_search_shards
            search_index, search_data = build_search_shards(search_dir / "places.csv")
            (search_dir / "spatial.csv").write_bytes(search_data)
            (search_dir / "spatial.idx").write_bytes(search_index)
            with (maps_dir / "metadata.cfg").open("w", encoding="utf-8") as metadata:
                metadata.write(f"format=MPK2\nsource=GeoJSON\ntile_km={tile_km:g}\n"
                               f"simplify_m={simplify_m:g}\ncontour_interval_m={contour_interval:g}\n")
            stats.update(records=writer.total_records, tiles=len(writer.info), bytes=writer.total_bytes)
            if not stats["records"]:
                raise ValueError("No usable geometry found; existing maps have been preserved")
            publish(stage, output)
        finally:
            for stream in streams:
                stream.close()
            writer.close()
            db.close()
    stats["seconds"] = time.monotonic() - started
    print(f"Finished in {stats['seconds']:.1f}s: {stats['features']:,} features, {stats['records']:,} records, "
          f"{stats['tiles']:,} map packs ({stats['bytes'] / 1048576:.2f} MiB), "
          f"{stats['places']:,} search entries. Saved to {output}", flush=True)
    return stats


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("geojson", type=Path)
    parser.add_argument("output", type=Path, help="SD root; successful conversion replaces maps/ and search/ only")
    parser.add_argument("--tile-km", type=float, default=10.0, help="tile width (default 10 km; 2–5 km for dense cities)")
    parser.add_argument("--simplify-m", type=float, default=2.0, help="geometry tolerance in meters; 0 keeps all vertices")
    parser.add_argument("--max-feature-mb", type=int, default=16, help="maximum individual JSON value size")
    parser.add_argument("--max-feature-tiles", type=int, default=4096)
    parser.add_argument("--max-tiles", type=int, default=4096)
    parser.add_argument("--max-output-mb", type=int, default=256, help="hard limit on map pack output bytes")
    parser.add_argument("--progress-every", type=int, default=5000)
    parser.add_argument("--contour-interval", type=float, default=0, help="known source contour interval in meters; 0 means unknown")
    parser.add_argument("--overlay", dest="overlays", type=Path, action="append", default=[], help="additional contour/hazard GeoJSON; repeat for multiple overlays")
    args = parser.parse_args()
    try:
        convert(**vars(args))
    except KeyboardInterrupt:
        print("\nCancelled; incomplete conversion was not published.", file=sys.stderr)
        return 130
    except (OSError, ValueError, sqlite3.Error) as error:
        print(f"Conversion failed: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
