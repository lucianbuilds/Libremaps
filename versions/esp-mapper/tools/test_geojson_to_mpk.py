"""Regressions for finite geometry splitting, readable output and safe publication."""
import itertools
import csv
import json
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

from geojson_to_mpk import (FEATURE, FEATURE_V1, HEADER, POINT, PackWriter, chunks, convert,
                           geometry_parts, publish, staging_directory, PublicationRecoveryError,
                           tile_bounds, tile_key, as_type, GEOMETRY_POINT, GEOMETRY_LINE,
                           GEOMETRY_POLYGON, FEATURE_START, FEATURE_END, RING_START, RING_END, RING_HOLE,
                           write_polygon_group, polygon_intersects_tile, in_polygon)
from geojson_to_mpk import write_line_group


def read_records(path, with_metadata=False):
    with path.open("rb") as source:
        header = HEADER.unpack(source.read(HEADER.size))
        if header[:2] not in {(b"MPK1", 1), (b"MPK2", 2)}:
            raise AssertionError("Unreadable map pack header")
        records = []
        for _ in range(header[-1]):
            if header[1] == 2:
                kind, zoom, count, name_size, geometry, flags = FEATURE.unpack(source.read(FEATURE.size))
            else:
                kind, zoom, count, name_size = FEATURE_V1.unpack(source.read(FEATURE_V1.size))
                geometry, flags = (GEOMETRY_POINT if count == 1 else GEOMETRY_LINE), FEATURE_START | FEATURE_END
            name = source.read(name_size).decode("utf-8")
            points = [POINT.unpack(source.read(POINT.size)) for _ in range(count)]
            if not 1 <= count <= 96:
                raise AssertionError("Firmware point limit exceeded")
            record = (kind, zoom, name, points, geometry, flags) if with_metadata else (kind, zoom, name, points)
            records.append(record)
        if source.read(1):
            raise AssertionError("Trailing bytes do not match the advertised feature count")
        return header, records


class ConverterTests(unittest.TestCase):
    def test_long_geometry_chunks_stop_and_keep_only_shared_endpoints(self):
        for count in (1, 2, 95, 96, 97, 191, 192, 201, 5000):
            points = [(index, index) for index in range(count)]
            expected = max(1, (count - 2) // 95 + 1)
            # Bounded iteration makes the former infinite-loop regression fail promptly.
            pieces = list(itertools.islice(chunks(points), expected + 1))
            self.assertEqual(len(pieces), expected)
            restored = pieces[0] + [point for piece in pieces[1:] for point in piece[1:]]
            self.assertEqual(restored, points)
            self.assertTrue(all(1 <= len(piece) <= 96 for piece in pieces))

    def test_long_geojson_produces_small_complete_pack(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            bounds = tile_bounds(tile_key(37.82, -122.26, 10), 10)
            lat, lon = (bounds[0] + bounds[2]) / 2, (bounds[1] + bounds[3]) / 2
            coords = [[lon + index * 0.00001, lat + (index % 2) * 0.00003] for index in range(201)]
            source = root / "long.geojson"
            source.write_text(json.dumps({"type": "FeatureCollection", "features": [
                {"type": "Feature", "properties": {"highway": "path", "name": 'Camp, "Trail"'},
                 "geometry": {"type": "LineString", "coordinates": coords}}]}), encoding="utf-8")
            output = root / "card"
            stats = convert(source, output, simplify_m=0)
            self.assertEqual(stats["records"], 3)
            self.assertEqual(stats["places"], 1)  # One entry per feature, not per chunk/tile.
            self.assertLess(stats["bytes"], 2500)
            header, records = read_records(next((output / "maps").glob("*.mpk")))
            self.assertEqual(header[:2], (b"MPK2", 2))
            self.assertEqual(header[-1], 3)
            self.assertEqual(records[0][2], "Camp Trail")
            self.assertIn("contour_interval_m=0", (output / "maps/metadata.cfg").read_text())

    def test_crossing_geometry_written_to_both_sides_of_tile_edge(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            key = tile_key(37.82, -122.26, 10)
            bounds = tile_bounds(key, 10)
            latitude, edge = (bounds[0] + bounds[2]) / 2, bounds[3]
            source = root / "crossing.geojson"
            source.write_text(json.dumps({"type": "FeatureCollection", "features": [
                {"type": "Feature", "properties": {"highway": "path"},
                 "geometry": {"type": "LineString", "coordinates": [
                     [edge - 0.01, latitude], [edge + 0.01, latitude]]}}]}), encoding="utf-8")
            stats = convert(source, root / "card")
            self.assertEqual(stats["tiles"], 2)
            for path in (root / "card/maps").glob("*.mpk"):
                header, records = read_records(path)
                for _, _, _, points in records:
                    for lat, lon in points:
                        self.assertTrue(header[2] <= lat <= header[4])
                        self.assertTrue(header[3] <= lon <= header[5])

    def test_multi_point_does_not_connect_unrelated_pins(self):
        parts = list(geometry_parts({"type": "MultiPoint", "coordinates": [[1, 2], [3, 4]]}))
        self.assertEqual(parts, [[(2, 1)], [(4, 3)]])

    def test_traffic_controls_are_omitted_but_trailheads_and_stations_survive(self):
        for highway in ("crossing", "traffic_signals", "stop", "street_lamp", "turning_circle"):
            self.assertIsNone(as_type({"highway": highway}, "Point"))
        self.assertEqual(as_type({"highway": "trailhead"}, "Point"), "poi")
        self.assertEqual(as_type({"railway": "station"}, "Point"), "poi")
        self.assertIsNone(as_type({"railway": "signal"}, "Point"))
        self.assertEqual(as_type({"highway": "primary_link"}, "LineString"), "major_road")

    def test_unnamed_outdoor_points_have_names_and_category_keywords(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            source = root / "outdoors.geojson"
            properties = [{"amenity": "drinking_water"}, {"tourism": "camp_site"},
                          {"highway": "trailhead"}, {"natural": "spring"},
                          {"unrelated": "utility"}]
            source.write_text(json.dumps({"type": "FeatureCollection", "features": [
                {"type": "Feature", "properties": props,
                 "geometry": {"type": "Point", "coordinates": [-122.26 + index * 0.001, 37.82]}}
                for index, props in enumerate(properties)]}))
            stats = convert(source, root / "card")
            self.assertEqual(stats["skipped"], 1)
            self.assertEqual(stats["places"], 4)
            with (root / "card/search/places.csv").open(newline="") as places:
                rows = list(csv.reader(places))[1:]
            results = {row[0]: row for row in rows}
            self.assertIn("drinking_water", results["Drinking water"][4])
            self.assertIn("camp_site", results["Campsite"][4])
            self.assertIn("trailhead", results["Trailhead"][4])
            self.assertIn("spring", results["Spring"][4])
            self.assertTrue(all(row[1] == "poi" and len(row) == 5 for row in rows))

    def test_polygon_cells_inside_area_are_covered_and_inside_hole_are_not(self):
        rings = [[(0, 0), (0, 1), (1, 1), (1, 0), (0, 0)],
                 [(0.4, 0.4), (0.4, 0.6), (0.6, 0.6), (0.6, 0.4), (0.4, 0.4)]]
        self.assertTrue(polygon_intersects_tile(rings, (0.1, 0.1, 0.2, 0.2)))
        self.assertFalse(polygon_intersects_tile(rings, (0.45, 0.45, 0.55, 0.55)))
        self.assertTrue(polygon_intersects_tile(rings, (0.35, 0.45, 0.45, 0.55)))
        self.assertFalse(polygon_intersects_tile(rings, (1.1, 0, 1.2, 0.1)))

    def test_long_ring_and_holes_have_complete_streaming_flags(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            outer = [(index * 0.00001, (index % 2) * 0.000001) for index in range(200)]
            outer += [(0.00199, 0.01), (0, 0.01), outer[0]]
            hole = [(0.0005, 0.003), (0.0005, 0.005), (0.001, 0.005),
                    (0.001, 0.003), (0.0005, 0.003)]
            writer = PackWriter(root, 10)
            write_polygon_group(writer, (0, 0), "water", "Test lake", [outer, hole])
            writer.finish()
            _, records = read_records(next(root.glob("*.mpk")), with_metadata=True)
            self.assertEqual(len(records), 4)
            self.assertTrue(records[0][5] & FEATURE_START)
            self.assertFalse(any(record[5] & FEATURE_START for record in records[1:]))
            self.assertTrue(records[-1][5] & FEATURE_END)
            self.assertFalse(any(record[5] & FEATURE_END for record in records[:-1]))
            self.assertEqual(sum(bool(record[5] & RING_START) for record in records), 2)
            self.assertEqual(sum(bool(record[5] & RING_END) for record in records), 2)
            self.assertTrue(records[-1][5] & RING_HOLE)
            self.assertTrue(all(record[4] == GEOMETRY_POLYGON for record in records))

    def test_background_layers_finish_before_roads_and_full_ring_is_retained(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            writer = PackWriter(root, 10)
            writer.write((0, 0), 2, 3, "Road", [(0.01, 0.01), (0.02, 0.02)])
            outer = [(-0.2, -0.2), (-0.2, 0.2), (0.2, 0.2), (0.2, -0.2), (-0.2, -0.2)]
            write_polygon_group(writer, (0, 0), "water", "Lake", [outer])
            writer.finish()
            header, records = read_records(next(root.glob("*.mpk")), with_metadata=True)
            self.assertEqual([record[0] for record in records], [5, 2])
            self.assertEqual(records[0][3], [(round(lat * 1e6), round(lon * 1e6)) for lat, lon in outer])
            self.assertTrue(any(lat < header[2] or lon < header[3] for lat, lon in records[0][3]))
            self.assertFalse((root / ".parts").exists())

    def test_polygon_hole_survives_full_conversion(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            key = tile_key(37.82, -122.26, 2)
            bounds = tile_bounds(key, 2)
            lat = (bounds[0] + bounds[2]) / 2
            lon = (bounds[1] + bounds[3]) / 2
            def square(radius):
                return [[lon - radius, lat - radius], [lon + radius, lat - radius],
                        [lon + radius, lat + radius], [lon - radius, lat + radius],
                        [lon - radius, lat - radius]]
            source = root / "hole.geojson"
            source.write_text(json.dumps({"type": "FeatureCollection", "features": [
                {"type": "Feature", "properties": {"natural": "water", "name": "Island lake"},
                 "geometry": {"type": "Polygon", "coordinates": [square(0.015), square(0.003)]}}]}))
            stats = convert(source, root / "card", tile_km=2, simplify_m=100)
            self.assertGreater(stats["tiles"], 1)
            _, records = read_records(root / "card/maps" / f"tile_{key[0]}_{key[1]}.mpk", with_metadata=True)
            self.assertEqual(len(records), 2)
            self.assertEqual(records[1][5], FEATURE_END | RING_START | RING_END | RING_HOLE)
            rings = [[(lat / 1e6, lon / 1e6) for lat, lon in record[3]] for record in records]
            self.assertFalse(in_polygon((lat, lon), rings))
            self.assertTrue(in_polygon((lat + 0.008, lon), rings))

    def test_tile_bounds_do_not_change_with_feature_latitude(self):
        key = tile_key(37.82, -122.26, 10)
        bounds = tile_bounds(key, 10)
        for fraction in (0.01, 0.5, 0.99):
            point = bounds[0] + (bounds[2] - bounds[0]) * fraction, (bounds[1] + bounds[3]) / 2
            self.assertEqual(tile_key(*point, 10), key)
        self.assertAlmostEqual(bounds[3], tile_bounds((key[0], key[1] + 1), 10)[1])

    def test_invalid_input_preserves_existing_maps_and_tracks(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            output = root / "card"
            for name in ("maps", "search", "tracks"):
                (output / name).mkdir(parents=True)
                (output / name / "saved.txt").write_text(name)
            source = root / "invalid.geojson"
            source.write_text('{"type":"FeatureCollection","features":[] } trailing-garbage')
            with self.assertRaises(ValueError):
                convert(source, output)
            for name in ("maps", "search", "tracks"):
                self.assertEqual((output / name / "saved.txt").read_text(), name)
            self.assertFalse(list(output.glob(".map-convert-*")))

    def test_publish_rollback_restores_both_old_folders(self):
        with tempfile.TemporaryDirectory() as temporary:
            output = Path(temporary)
            stage = output / ".map-convert-test"
            stage.mkdir()
            for name in ("maps", "search"):
                (output / name).mkdir()
                (output / name / "old.txt").write_text("old")
                (stage / name).mkdir()
                (stage / name / "new.txt").write_text("new")
            rename = Path.rename
            def fail_search(source, target):
                if source == stage / "search":
                    raise OSError("Simulated destination failure")
                return rename(source, target)
            with patch.object(Path, "rename", fail_search):
                with self.assertRaises(OSError):
                    publish(stage, output)
            for name in ("maps", "search"):
                self.assertEqual((output / name / "old.txt").read_text(), "old")
                self.assertFalse((output / name / "new.txt").exists())

    def test_output_limit_stops_before_growth(self):
        with tempfile.TemporaryDirectory() as temporary:
            writer = PackWriter(Path(temporary), 10, max_output_bytes=50)
            with self.assertRaises(ValueError):
                writer.write((0, 0), 3, 4, "trail", [(0, 0)] * 96)
            self.assertEqual(writer.total_bytes, 0)
            self.assertFalse(list(Path(temporary).glob("*.mpk")))

    def test_quantized_or_tangent_line_singletons_are_dropped(self):
        with tempfile.TemporaryDirectory() as temporary:
            writer = PackWriter(Path(temporary), 2)
            write_line_group(writer, (0, 0), "trail", "", [(0.0000011, 0.0000011)])
            write_line_group(writer, (0, 0), "trail", "", [(0.0000011, 0.0000011),
                                                          (0.0000012, 0.0000012)])
            self.assertEqual(writer.total_records, 0)
            self.assertFalse(writer.info)
            with self.assertRaises(ValueError):
                writer.write((0, 0), 3, 4, "", [(0, 0)], GEOMETRY_LINE)

    def test_failed_rollback_preserves_original_map_backups(self):
        with tempfile.TemporaryDirectory() as temporary:
            output = Path(temporary)
            for name in ("maps", "search"):
                (output / name).mkdir()
                (output / name / "old.txt").write_text(name)
            rename = Path.rename
            kept_stage = None
            with self.assertRaises(PublicationRecoveryError):
                with staging_directory(output) as stage:
                    kept_stage = stage
                    for name in ("maps", "search"):
                        (stage / name).mkdir()
                    def fail_publication_and_restore(source, target):
                        if source == stage / "search" or source == output / "maps":
                            if source == output / "maps" and Path(target).name == "previous_maps":
                                return rename(source, target)
                            raise OSError("Simulated media failure")
                        return rename(source, target)
                    with patch.object(Path, "rename", fail_publication_and_restore):
                        publish(stage, output)
            self.assertTrue(kept_stage.is_dir())
            self.assertEqual((kept_stage / "previous_maps/old.txt").read_text(), "maps")
            self.assertEqual((kept_stage / "previous_search/old.txt").read_text(), "search")


if __name__ == "__main__":
    unittest.main()
