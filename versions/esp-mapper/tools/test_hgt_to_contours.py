import json
import math
import sqlite3
import struct
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

from hgt_to_contours import HgtGrid, cell_segments, columns, generate, lines, make_graph, clipped_lines, VOID
from geojson_to_mpk import convert
from test_geojson_to_mpk import read_records


class Grid:
    coordinate=HgtGrid.coordinate
    def __init__(self, heights):
        self.values=heights
        self.n=len(heights)
        self.south=37
        self.west=-123
        self.path=Path('N37W123.hgt')
    def height(self,row,col):
        return self.values[row][col]
    def close(self):
        pass


class ContourTests(unittest.TestCase):
    def graph(self,grid,interval=20):
        db=sqlite3.connect(':memory:')
        self.addCleanup(db.close)
        counts=make_graph(db,grid,[(-123,37,-122,38)],interval,100000,100000)
        return db,counts

    def test_flat_void_invalid_and_linear_cells(self):
        self.assertEqual(cell_segments((10,10,10,10),10),())
        self.assertEqual(cell_segments((VOID,10,30,50),20),())
        self.assertEqual(cell_segments((13000,10,30,50),20),())
        self.assertEqual(cell_segments((0,40,40,0),20),((0,2),))
        self.assertEqual(cell_segments((0,0,40,40),20),((1,3),))

    def test_saddle_decider_and_sign_symmetry(self):
        self.assertEqual(cell_segments((10,-1,10,-1),0),((0,1),(2,3)))
        self.assertEqual(cell_segments((1,-10,1,-10),0),((0,3),(1,2)))
        self.assertEqual(cell_segments((-10,1,-10,1),0),((0,1),(2,3)))

    def test_open_contours_follow_analytic_plane_without_segment_loss(self):
        grid=Grid([[10*c for c in range(9)] for _ in range(9)])
        db,(_,count)=self.graph(grid)
        contours=list(lines(db,grid,max_points=3))
        self.assertEqual(sum(len(points)-1 for _,points in contours),count)
        self.assertTrue(all(2<=len(points)<=3 for _,points in contours))
        self.assertEqual(db.execute('SELECT COUNT(*) FROM edges WHERE used=0').fetchone()[0],0)
        for level,points in contours:
            for lon,lat in points:
                self.assertAlmostEqual(lon,-123+level/80)
                self.assertTrue(37<=lat<=38)

    def test_closed_hill_and_small_chunk_limit(self):
        grid=Grid([[0,0,0],[0,100,0],[0,0,0]])
        db,(_,count)=self.graph(grid)
        contours=list(lines(db,grid))
        self.assertEqual(len(contours),4)
        self.assertTrue(all(points[0]==points[-1] for _,points in contours))
        self.assertEqual(sum(len(points)-1 for _,points in contours),count)
        db.execute('UPDATE edges SET used=0')
        contours=list(lines(db,grid,2))
        self.assertTrue(all(len(points)==2 for _,points in contours))
        self.assertEqual(sum(len(points)-1 for _,points in contours),count)

    def test_void_does_not_bridge_missing_terrain(self):
        grid=Grid([[0,40,80],[VOID,VOID,VOID],[0,40,80]])
        _,(_,count)=self.graph(grid)
        self.assertEqual(count,0)

    def test_coverage_merges_overlaps_without_duplicate_cells(self):
        grid=Grid([[0]*5 for _ in range(5)])
        self.assertEqual(list(columns(grid,1,[(-123,37,-122,38),(-122.8,37.5,-122.2,37.9)])),[0,1,2,3])
        self.assertEqual(list(columns(grid,1,[(-124,37,-123,38)])),[])
        self.assertEqual(list(columns(grid,1,[(-122,37,-121,38)])),[])

    def test_file_size_name_and_big_endian_orientation(self):
        with tempfile.TemporaryDirectory() as temporary:
            root=Path(temporary)
            bad=root/'unknown.hgt';bad.write_bytes(b'\0'*18)
            with self.assertRaises(ValueError):HgtGrid(bad)
            bad=root/'N37W123.hgt';bad.write_bytes(b'\0'*18)
            with self.assertRaises(ValueError):HgtGrid(bad)
            with bad.open('wb') as target:
                target.write(struct.pack('>h',123))
                target.seek(1201*1201*2-2)
                target.write(struct.pack('>h',-25))
            grid=HgtGrid(bad)
            try:
                self.assertEqual(grid.height(0,0),123)
                self.assertEqual(grid.height(1200,1200),-25)
                self.assertEqual((grid.south,grid.west),(37,-123))
            finally:grid.close()

    def test_finished_lines_are_clipped_not_expanded_by_cell_size(self):
        parts=list(clipped_lines([[-123,37.5],[-122,37.5]],[(-122.8,37.1,-122.2,37.9)]))
        self.assertEqual(parts,[[[-122.8,37.5],[-122.2,37.5]]])
        self.assertEqual(list(clipped_lines([[-123,36],[-122,36]],[(-122.8,37.1,-122.2,37.9)])),[])

    def test_generation_limits_and_nonreplacement(self):
        with tempfile.TemporaryDirectory() as temporary:
            output=Path(temporary)/'contours.geojson'
            with patch('hgt_to_contours.HgtGrid',side_effect=lambda _:Grid([[0,100,0],[0,100,0],[0,0,0]])):
                for limits in ({'max_cells':1},{'max_segments':1}):
                    with self.assertRaises(ValueError):generate(['N37W123.hgt'],output,bounds=(-123,37,-122,38),**limits)
                    self.assertFalse(output.exists())
                stats=generate(['N37W123.hgt'],output,bounds=(-123,37,-122,38))
                self.assertGreater(stats['segments'],0)
                original=output.read_bytes()
                with self.assertRaises(FileExistsError):generate(['N37W123.hgt'],output,bounds=(-123,37,-122,38))
                self.assertEqual(output.read_bytes(),original)
                self.assertEqual(list(output.parent.glob('.contours-*')),[])

    def test_missing_or_duplicated_grid_coverage_fails_without_output(self):
        with tempfile.TemporaryDirectory() as temporary:
            output=Path(temporary)/'contours.geojson'
            with self.assertRaisesRegex(ValueError,'Missing terrain grids'):
                generate(['N37W123.hgt'],output,bounds=(-123,37,-121.5,38))
            with self.assertRaisesRegex(ValueError,'Duplicate terrain coverage'):
                generate(['N37W123.hgt','other/N37W123.hgt'],output,bounds=(-123,37,-122,38))
            self.assertFalse(output.exists())

    def test_contour_overlay_keeps_roads_and_out_of_place_search(self):
        with tempfile.TemporaryDirectory() as temporary:
            root=Path(temporary);base=root/'roads.geojson';overlay=root/'contours.geojson'
            base.write_text(json.dumps(dict(type='FeatureCollection',features=[dict(type='Feature',
                properties=dict(name='Trail',highway='path'),geometry=dict(type='LineString',coordinates=[[-122.99,37.01],[-122.98,37.02]]))])))
            overlay.write_text(json.dumps(dict(type='FeatureCollection',features=[dict(type='Feature',
                properties=dict(name='20 m',map_type='contour',contour_interval_m=20),geometry=dict(type='LineString',coordinates=[[-122.99,37.01],[-122.98,37.01]]))])))
            card=root/'card';convert(base,card,overlays=[overlay])
            records=[record for path in (card/'maps').glob('*.mpk') for record in read_records(path)[1]]
            self.assertEqual({r[0] for r in records},{3,7})
            self.assertIn('contour_interval_m=20',(card/'maps/metadata.cfg').read_text())
            self.assertNotIn('20 m',(card/'search/places.csv').read_text())
            with self.assertRaises(ValueError):convert(base,card,overlays=[card/'maps/metadata.cfg'])
            original=(card/'maps/metadata.cfg').read_bytes()
            with self.assertRaises(ValueError):convert(base,card,overlays=[overlay],contour_interval=10)
            self.assertEqual((card/'maps/metadata.cfg').read_bytes(),original)


if __name__=='__main__':
    unittest.main()
