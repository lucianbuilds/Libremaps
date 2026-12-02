import heapq
import sqlite3
import struct
import tempfile
import unittest
from pathlib import Path
import osm_to_routing as routing


def source_xml(restriction="", extra=""):
    return f'''<osm version="0.6">
      <node id="1" lat="37" lon="-122"/><node id="2" lat="37" lon="-121.999"/>
      <node id="3" lat="37.001" lon="-121.999"/><node id="4" lat="37.0012" lon="-122"/>
      <way id="10"><nd ref="1"/><nd ref="2"/><tag k="highway" v="residential"/><tag k="name" v="First"/></way>
      <way id="20"><nd ref="2"/><nd ref="3"/><tag k="highway" v="residential"/><tag k="name" v="Second"/></way>
      <way id="30"><nd ref="1"/><nd ref="4"/><nd ref="3"/><tag k="highway" v="residential"/><tag k="name" v="Detour"/></way>
      {restriction}{extra}</osm>'''


def restriction(rule="no_left_turn", via='<member type="node" ref="2" role="via"/>', extra=""):
    return f'''<relation id="100"><member type="way" ref="10" role="from"/>{via}
      <member type="way" ref="20" role="to"/><tag k="type" v="restriction"/>
      <tag k="restriction" v="{rule}"/>{extra}</relation>'''


def decode(data):
    magic, version, nn, ne, nb, ns, profile, checksum = struct.unpack_from("<4s7I", data)
    assert magic == b"RNG1" and version == 1
    nodes = [struct.unpack_from("<iiII", data, 32+16*i) for i in range(nn)]
    edges = [struct.unpack_from("<IfII", data, 32+16*nn+16*i) for i in range(ne)]
    base = 32+16*(nn+ne)
    bans = {struct.unpack_from("<II", data, base+8*i) for i in range(nb)}
    return nodes, edges, bans


def shortest(data, start=0, goal=2):
    nodes, edges, bans = decode(data)
    queue, best = [(0, -1, start, [start])], {-1: 0}
    while queue:
        cost, incoming, node, path = heapq.heappop(queue)
        if cost != best[incoming]:
            continue
        if node == goal:
            return path
        first, count = nodes[node][2:]
        for edge in range(first, first+count):
            if (incoming, edge) in bans:
                continue
            to, length, _, _ = edges[edge]
            value = cost+length
            if value < best.get(edge, float("inf")):
                best[edge] = value
                heapq.heappush(queue, (value, edge, to, path+[to]))
    return None


class RoutingTests(unittest.TestCase):
    def graph(self, xml=None, profile="driving", limit=6*1024*1024):
        with tempfile.TemporaryDirectory() as temporary:
            source = Path(temporary)/"source.osm"
            source.write_text(xml or source_xml(), encoding="utf-8")
            with sqlite3.connect(":memory:") as db:
                db.execute("CREATE TABLE nodes(id INTEGER PRIMARY KEY,lat,lon,car,foot)")
                ways, relations = routing.read_source(source, db)
                return routing.build_graph(db, ways, relations, profile, limit)

    def test_directed_access_profiles(self):
        base = {"highway": "residential"}
        self.assertEqual(routing.directions(base, "driving"), (1, -1))
        self.assertEqual(routing.directions({**base, "oneway": "yes"}, "driving"), (1,))
        self.assertEqual(routing.directions({**base, "oneway": "-1"}, "driving"), (-1,))
        self.assertEqual(routing.directions({**base, "oneway": "yes"}, "walking"), (1, -1))
        self.assertEqual(routing.directions({**base, "oneway:foot": "yes"}, "walking"), (1,))
        self.assertEqual(routing.directions({**base, "oneway": "alternating"}, "driving"), ())
        self.assertEqual(routing.directions({"highway": "motorway"}, "walking"), ())
        self.assertEqual(routing.directions({"highway": "path"}, "driving"), ())
        self.assertEqual(routing.directions({**base, "access": "private"}, "driving"), ())
        self.assertEqual(routing.directions({**base, "access": "private", "foot": "yes"}, "walking"), (1, -1))
        self.assertEqual(routing.directions({**base, "motor_vehicle:conditional": "no @ wet"}, "driving"), ())
        self.assertEqual(routing.directions({**base, "vehicle:forward": "no"}, "driving"), (-1,))
        self.assertEqual(routing.directions({**base, "junction": "roundabout"}, "driving"), (1,))
        self.assertEqual(routing.directions({**base, "maxheight": "2"}, "driving"), ())

    def test_node_barriers(self):
        self.assertTrue(routing.blocked_node({"barrier": "gate"}, "driving"))
        self.assertFalse(routing.blocked_node({"barrier": "gate", "motor_vehicle": "yes"}, "driving"))
        self.assertTrue(routing.blocked_node({"barrier": "fence"}, "walking"))
        self.assertFalse(routing.blocked_node({"barrier": "stile"}, "walking"))

    def test_direct_route_and_checksum(self):
        data, report = self.graph()
        self.assertEqual(shortest(data), [0, 1, 2])
        checksum = 2166136261
        for byte in data[32:]:
            checksum = ((checksum ^ byte)*16777619) & 0xffffffff
        self.assertEqual(checksum, struct.unpack_from("<I", data, 28)[0])
        self.assertEqual(report["nodes"], 4)
        self.assertEqual(report["file_bytes"], len(data))

    def test_no_left_turn_requires_detour(self):
        data, report = self.graph(source_xml(restriction()))
        self.assertEqual(shortest(data), [0, 3, 2])
        self.assertGreaterEqual(report["forbidden_turns"], 1)

    def test_only_turn_excludes_other_outgoing(self):
        data, report = self.graph(source_xml(restriction("only_left_turn")))
        self.assertEqual(shortest(data), [0, 1, 2])
        self.assertGreaterEqual(report["forbidden_turns"], 1)

    def test_foot_does_not_inherit_car_turn_rules(self):
        data, _ = self.graph(source_xml(restriction()), "walking")
        self.assertEqual(shortest(data), [0, 1, 2])

    def test_explicit_motorcar_exception(self):
        data, _ = self.graph(source_xml(restriction(extra='<tag k="except" v="motorcar"/>')))
        self.assertEqual(shortest(data), [0, 1, 2])

    def test_conditional_closes_approach(self):
        data, report = self.graph(source_xml(restriction(extra='<tag k="restriction:conditional" v="no_left_turn @ wet"/>')))
        self.assertEqual(report["conservatively_closed_ways"], 1)
        self.assertEqual(shortest(data), [0, 3, 2])

    def test_via_way_closes_approach(self):
        data, report = self.graph(source_xml(restriction(via='<member type="way" ref="30" role="via"/>')))
        self.assertEqual(report["conservatively_closed_ways"], 1)
        self.assertEqual(shortest(data), [0, 3, 2])

    def test_missing_nodes_do_not_join_segments(self):
        xml = source_xml().replace('<nd ref="1"/><nd ref="2"/>', '<nd ref="1"/><nd ref="999"/><nd ref="2"/>')
        data, report = self.graph(xml)
        self.assertEqual(report["incomplete_ways"], 1)
        self.assertEqual(shortest(data), [0, 3, 2])

    def test_coordinate_crossing_is_not_junction(self):
        xml = source_xml(extra='''<node id="50" lat="37" lon="-121.999"/><node id="51" lat="37.002" lon="-121.998"/>
          <way id="50"><nd ref="50"/><nd ref="51"/><tag k="highway" v="residential"/></way>''')
        data, _ = self.graph(xml)
        self.assertIsNone(shortest(data, 0, 5))

    def test_budget_refuses_not_truncates(self):
        with self.assertRaisesRegex(ValueError, "smaller area"):
            self.graph(limit=100)
        _, report=self.graph()
        self.assertGreater(report["peak_memory_bytes"],report["search_memory_bytes"])
        with self.assertRaisesRegex(ValueError,"route geometry"):
            self.graph(limit=report["search_memory_bytes"])

    def test_overpass_partial_result_is_not_published(self):
        with tempfile.TemporaryDirectory() as temporary:
            root=Path(temporary);source=root/"bad.osm"
            source.write_text(source_xml(extra='<remark>runtime error: query timed out</remark>'),encoding="utf-8")
            (root/"sdcard/routing").mkdir(parents=True)
            saved=root/"sdcard/routing/driving.rng";saved.write_bytes(b"existing-user-data")
            with self.assertRaisesRegex(ValueError,"partial result"):
                routing.convert(source,root/"sdcard")
            self.assertEqual(saved.read_bytes(),b"existing-user-data")
            self.assertFalse((root/"sdcard/routing/walking.rng").exists())

    def test_bad_source_coordinates_are_rejected(self):
        with self.assertRaisesRegex(ValueError,"Invalid OSM coordinates"):
            self.graph(source_xml().replace('lat="37"','lat="91"',1))

    def test_convert_separate_folder_and_profiles(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            source = root/"source.osm"
            source.write_text(source_xml(restriction()), encoding="utf-8")
            (root/"sdcard"/"maps").mkdir(parents=True)
            regular = root/"sdcard"/"maps"/"existing.mpk"
            regular.write_bytes(b"untouched")
            reports = routing.convert(source, root/"sdcard")
            self.assertEqual(len(reports), 2)
            self.assertEqual(reports[0]["source"]["file_bytes"],source.stat().st_size)
            self.assertEqual(len(reports[0]["source"]["sha256"]),64)
            self.assertLessEqual(reports[0]["peak_memory_bytes"],reports[0]["routing_memory_limit_bytes"])
            self.assertEqual(regular.read_bytes(), b"untouched")
            self.assertEqual(shortest((root/"sdcard"/"routing"/"driving.rng").read_bytes()), [0, 3, 2])
            self.assertEqual(shortest((root/"sdcard"/"routing"/"walking.rng").read_bytes()), [0, 1, 2])


if __name__ == "__main__":
    import sys
    if len(sys.argv) == 3 and sys.argv[1] == "--fixture-output":
        folder = Path(sys.argv[2])
        folder.mkdir(parents=True, exist_ok=True)
        source = folder/"source.osm"
        source.write_text(source_xml(restriction()), encoding="utf-8")
        routing.convert(source, folder)
    else:
        unittest.main()
