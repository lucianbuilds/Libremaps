#!/usr/bin/env python3
"""Build bounded RNG1 offline driving/walking graphs from ORIGINAL OSM data.

No geometry snapping: only shared OSM node IDs are junctions (bridges stay apart).
SQLite stages source nodes on disk. No dependency is needed for .osm/.osm.bz2;
optional pyosmium handles .osm.pbf. This does NOT read a drawing-only GeoJSON.
"""
import argparse
import bz2
import contextlib
import hashlib
import json
import math
from pathlib import Path
import sqlite3
import struct
import tempfile
import xml.etree.ElementTree as ET

CAR_ROADS = set("motorway motorway_link trunk trunk_link primary primary_link secondary secondary_link tertiary tertiary_link unclassified residential living_street service".split())
FOOT_ROADS = CAR_ROADS | set("track path footway pedestrian steps bridleway crossing corridor".split())
ALLOW = {"yes", "designated", "permissive", "official"}
ROUNDABOUT = {"roundabout", "circular"}
ACCESS_KEYS = {"access", "vehicle", "motor_vehicle", "motorcar", "foot", "oneway"}


def access(tags, profile, direction=None):
    keys = ["motorcar", "motor_vehicle", "vehicle", "access"] if profile == "driving" else ["foot", "access"]
    for key in keys:
        if direction and key + ":" + direction in tags:
            return tags[key + ":" + direction] in ALLOW
        if key in tags:
            return tags[key] in ALLOW
    return True


def directions(tags, profile):
    road = tags.get("highway", "")
    if road not in (CAR_ROADS if profile == "driving" else FOOT_ROADS):
        return ()
    # Time/permit/size/season conditions cannot be evaluated on this device.
    # Close the affected way instead of silently ignoring a restriction.
    relevant = ACCESS_KEYS if profile == "driving" else {"access", "foot", "oneway:foot"}
    if any(":conditional" in key and any(key == k + ":conditional" or key.startswith(k + ":") for k in relevant) for key in tags):
        return ()
    if tags.get("area") == "yes" or tags.get("impassable") == "yes" or tags.get("status") == "impassable":
        return ()
    if profile == "walking" and road in {"motorway", "motorway_link", "trunk", "trunk_link"} and tags.get("foot") not in ALLOW:
        return ()
    if not access(tags, profile):
        return ()
    if profile == "driving":
        # Ordinary passenger car, not a hazmat/HGV/emergency/4x4 profile.
        # Unknown clearance/weight/width limits are conservatively excluded.
        if any(k.startswith(("maxheight", "maxwidth", "maxlength", "maxweight", "maxaxleload")) and v not in {"none", "default"} for k, v in tags.items()):
            return ()
        oneway = tags.get("oneway:motorcar", tags.get("oneway:motor_vehicle", tags.get("oneway", "yes" if tags.get("junction") in ROUNDABOUT or road == "motorway" else "no")))
    else:
        oneway = tags.get("oneway:foot", "no")
    if oneway not in {"yes", "1", "true", "-1", "reverse", "no", "0", "false"}:
        return ()  # reversible/alternating/unknown must not become two-way.
    result = []
    if oneway not in {"-1", "reverse"} and access(tags, profile, "forward"):
        result.append(1)
    if oneway not in {"yes", "1", "true"} and access(tags, profile, "backward"):
        result.append(-1)
    return tuple(result)


def blocked_node(tags, profile):
    if any(":conditional" in k and k.split(":")[0] in ACCESS_KEYS for k in tags):
        return True
    if not access(tags, profile):
        return True
    barrier = tags.get("barrier", "")
    if not barrier or barrier == "no":
        return False
    explicit = tags.get("motorcar", tags.get("motor_vehicle", tags.get("vehicle", tags.get("access")))) if profile == "driving" else tags.get("foot", tags.get("access"))
    if explicit in ALLOW:
        return False
    return not (profile == "walking" and barrier in {"bollard", "cycle_barrier", "stile", "kissing_gate", "entrance"})


def read_source(source, db, metadata=None):
    ways, restrictions = {}, []
    retained_refs = 0
    def node(node_id, lat, lon, tags):
        if not math.isfinite(lat) or not math.isfinite(lon) or abs(lat)>90 or abs(lon)>180:
            raise ValueError(f"Invalid OSM coordinates at node {node_id}")
        db.execute("INSERT OR REPLACE INTO nodes VALUES(?,?,?,?,?)", (node_id, round(lat * 1e6), round(lon * 1e6), int(blocked_node(tags, "driving")), int(blocked_node(tags, "walking"))))
    def way(way_id, refs, tags):
        nonlocal retained_refs
        if tags.get("highway") in FOOT_ROADS:
            retained_refs += len(refs)
            if retained_refs > 1500000:
                raise ValueError("Source region is too large for this device; download a city/neighborhood extract, not a state/country")
            ways[way_id] = (refs, tags)
    def relation(members, tags):
        if tags.get("type", "").startswith("restriction"):
            restrictions.append((members, tags))
    if str(source).endswith(".pbf"):
        try:
            import osmium
        except ImportError as exc:
            raise ValueError("PBF input requires: py -m pip install osmium; alternatively export OSM XML (.osm)") from exc
        class Reader(osmium.SimpleHandler):
            def node(self, obj):
                if obj.location.valid():
                    node(obj.id, obj.location.lat, obj.location.lon, dict(obj.tags))
            def way(self, obj):
                way(obj.id, [n.ref for n in obj.nodes], dict(obj.tags))
            def relation(self, obj):
                relation([(str(m.type), m.ref, m.role) for m in obj.members], dict(obj.tags))
        Reader().apply_file(str(source))
    else:
        opener = bz2.open if str(source).endswith(".bz2") else open
        with opener(source, "rb") as stream:
            parser = ET.iterparse(stream, events=("start", "end"))
            event, root = next(parser)
            if root.tag != "osm":
                raise ValueError("Expected an OSM XML export, not GeoJSON or an Overpass JSON response")
            if metadata is not None:
                metadata.update(osm_version=root.get("version"), generator=root.get("generator"))
            for event, element in parser:
                if event == "end" and element.tag == "remark":
                    raise ValueError("Overpass reported an error/partial result: "+(element.text or "unknown error").strip()[:240])
                if event == "end" and element.tag == "meta" and metadata is not None:
                    metadata["osm_base"]=element.get("osm_base")
                if event != "end" or element.tag not in {"node", "way", "relation"}:
                    continue
                tags = {t.get("k"): t.get("v", "") for t in element.findall("tag")}
                if element.tag == "node":
                    node(int(element.get("id")), float(element.get("lat")), float(element.get("lon")), tags)
                elif element.tag == "way":
                    way(int(element.get("id")), [int(n.get("ref")) for n in element.findall("nd")], tags)
                else:
                    relation([(m.get("type")[0], int(m.get("ref")), m.get("role")) for m in element.findall("member")], tags)
                root.clear()  # release completed top-level objects, not their live children.
    db.commit()
    return ways, restrictions


def distance(a, b):
    lat1, lon1, lat2, lon2 = map(math.radians, (a[0] / 1e6, a[1] / 1e6, b[0] / 1e6, b[1] / 1e6))
    value = math.sin((lat2-lat1)/2)**2 + math.cos(lat1)*math.cos(lat2)*math.sin((lon2-lon1)/2)**2
    return 12742017.6 * math.asin(min(1, math.sqrt(value)))


def relevant_restriction(tags, profile):
    # A mode-specific rule supersedes the generic motor-vehicle restriction.
    if profile == "walking":
        return tags.get("restriction:foot", tags.get("restriction") if tags.get("type") == "restriction:foot" else None), any(k.startswith("restriction:foot:") for k in tags)
    if tags.get("type") == "restriction:foot":
        return None, False
    exceptions = {x.strip() for x in tags.get("except", "").split(";")}
    if exceptions & {"motorcar", "motor_vehicle", "vehicle"}:
        return None, False
    rule = tags.get("restriction:motorcar", tags.get("restriction:motor_vehicle", tags.get("restriction")))
    conditional = any(k in tags for k in ("restriction:conditional", "restriction:motorcar:conditional", "restriction:motor_vehicle:conditional"))
    return rule, conditional


def build_graph(db, ways, relations, profile, memory_limit=6*1024*1024):
    candidates = {wid: (refs, tags, directions(tags, profile)) for wid, (refs, tags) in ways.items() if directions(tags, profile)}
    supported, closed = [], set()
    for members, tags in relations:
        rule, conditional = relevant_restriction(tags, profile)
        if not rule and not conditional:
            continue
        from_ways = [ref for kind, ref, role in members if kind in {"w", "way"} and role == "from"]
        to_ways = [ref for kind, ref, role in members if kind in {"w", "way"} and role == "to"]
        via = [(kind, ref) for kind, ref, role in members if role == "via"]
        if conditional or len(via) != 1 or via[0][0] not in {"n", "node"} or len(from_ways) != 1 or len(to_ways) != 1 or not rule or not rule.startswith(("no_", "only_")):
            closed.update(from_ways)
            continue
        supported.append((from_ways[0], to_ways[0], via[0][1], rule))
    for wid in closed:
        candidates.pop(wid, None)
    needed = {ref for refs, _, _ in candidates.values() for ref in refs}
    points = {}
    for ref in sorted(needed):
        row = db.execute("SELECT lat,lon,car,foot FROM nodes WHERE id=?", (ref,)).fetchone()
        if row:
            points[ref] = row
    edges = []
    names, offsets = bytearray(b"\0"), {"": 0}
    def name_id(text):
        # UI uses bounded UTF-8 names; retain full multibyte boundaries.
        text = text.encode("utf-8")[:63].decode("utf-8", "ignore")
        if text not in offsets:
            offsets[text] = len(names)
            names.extend(text.encode("utf-8") + b"\0")
        return offsets[text]
    missing_ways = 0
    for wid, (refs, tags, direction) in candidates.items():
        if any(ref not in points for ref in refs):
            missing_ways += 1
            continue  # incomplete ways are NOT joined across missing nodes.
        name = name_id(tags.get("name", tags.get("ref", tags["highway"])))
        flags = int(tags.get("junction") in ROUNDABOUT)
        for a, b in zip(refs, refs[1:]):
            if points[a][2 if profile == "driving" else 3] or points[b][2 if profile == "driving" else 3]:
                continue
            meters = distance(points[a], points[b])
            if a == b or meters < .05:
                continue
            for d in direction:
                u, v = (a, b) if d == 1 else (b, a)
                edges.append((u, v, meters, name, flags, wid))
    edges.sort(key=lambda e: (e[0], e[1], e[5]))
    used = sorted({e[0] for e in edges} | {e[1] for e in edges})
    if len(used) < 2 or not edges:
        raise ValueError(f"No routable {profile} roads in the input")
    node_ids = {ref: i for i, ref in enumerate(used)}
    incoming, outgoing = {}, {}
    for i, e in enumerate(edges):
        incoming.setdefault((e[5], e[1]), []).append(i)
        outgoing.setdefault(e[0], []).append(i)
    bans = set()
    if profile == "driving":
        # Local default U-turn legality varies. Never invent permission from
        # absence of an OSM relation. Passenger-car routes avoid all immediate
        # reversals, including dead-end turnarounds (conservative, not optimal).
        for before, edge in enumerate(edges):
            for after in outgoing.get(edge[1], []):
                if edges[after][1] == edge[0]:
                    bans.add((before, after))
    for from_way, to_way, via, rule in supported:
        for before in incoming.get((from_way, via), []):
            for after in outgoing.get(via, []):
                matches = edges[after][5] == to_way
                if rule.endswith("u_turn") and from_way == to_way:
                    matches = matches and edges[before][0] == edges[after][1]
                if (rule.startswith("no_") and matches) or (rule.startswith("only_") and not matches):
                    bans.add((before, after))
    peak = 16*len(used) + 32*len(edges) + 8*len(bans) + len(names) + 16
    geometry_reserve = min(len(edges)+1, 16000)*16 + len(names)
    peak_with_geometry = peak + geometry_reserve
    if peak_with_geometry > memory_limit or len(names) > 256*1024 or len(used) > 120000 or len(edges) > 240000 or len(bans) > 500000:
        raise ValueError(f"{profile}: region needs up to {peak_with_geometry/1048576:.2f} MiB routing memory including route geometry (limit {memory_limit/1048576:.2f}); export a smaller area. No partial graph was written.")
    payload = bytearray()
    first = 0
    for ref in used:
        count = len(outgoing.get(ref, []))
        if count > 64:
            raise ValueError("Unsupported junction degree >64")
        payload.extend(struct.pack("<iiII", points[ref][0], points[ref][1], first, count))
        first += count
    for _, target, meters, name, flags, _ in edges:
        payload.extend(struct.pack("<IfII", node_ids[target], meters, name, flags))
    for before, after in sorted(bans):
        payload.extend(struct.pack("<II", before, after))
    payload.extend(names)
    checksum = 2166136261
    for byte in payload:
        checksum = ((checksum ^ byte) * 16777619) & 0xffffffff
    header = struct.pack("<4s7I", b"RNG1", 1, len(used), len(edges), len(bans), len(names), 1 if profile == "driving" else 2, checksum)
    bounds=dict(min_lat_e6=min(points[n][0] for n in used),max_lat_e6=max(points[n][0] for n in used),
                min_lon_e6=min(points[n][1] for n in used),max_lon_e6=max(points[n][1] for n in used))
    report = dict(profile=profile, nodes=len(used), directed_edges=len(edges), forbidden_turns=len(bans), conservatively_closed_ways=len(closed & ways.keys()), incomplete_ways=missing_ways, file_bytes=len(header)+len(payload), search_memory_bytes=peak, peak_memory_bytes=peak_with_geometry, route_geometry_reserve_bytes=geometry_reserve, routing_memory_limit_bytes=memory_limit, graph_bounds=bounds, attribution="© OpenStreetMap contributors; ODbL 1.0", limitations="Shortest-distance passenger-car / walking routes; no live closures, traffic, speed advice or lane guidance. Conditional, via-way and unsupported restrictions close affected approach ways. Driving also prohibits immediate U-turns, even at dead ends.")
    return header + payload, report


def convert(source, output, profiles=("driving", "walking")):
    source=Path(source);metadata={"file_name":source.name,"file_bytes":source.stat().st_size}
    digest=hashlib.sha256()
    with source.open("rb") as stream:
        for chunk in iter(lambda:stream.read(1024*1024),b""):digest.update(chunk)
    metadata["sha256"]=digest.hexdigest()
    with tempfile.TemporaryDirectory(prefix="offlinemaps-routing-") as temporary:
        with contextlib.closing(sqlite3.connect(str(Path(temporary)/"nodes.sqlite"))) as db:
            db.execute("PRAGMA journal_mode=OFF")
            db.execute("PRAGMA synchronous=OFF")
            db.execute("CREATE TABLE nodes(id INTEGER PRIMARY KEY,lat INTEGER,lon INTEGER,car INTEGER,foot INTEGER)")
            print("Reading original OSM nodes, roads and turn restrictions...", flush=True)
            ways, relations = read_source(source, db, metadata)
            packs = [build_graph(db, ways, relations, profile) for profile in profiles]
    # All requested profiles must validate before publishing any new pack.
    folder = Path(output)/"routing"
    folder.mkdir(parents=True, exist_ok=True)
    for data, report in packs:
        report["source"]=metadata
        target = folder/(report["profile"]+".rng")
        staged = target.with_suffix(".rng.tmp")
        staged.write_bytes(data)
        staged.replace(target)
        (folder/(report["profile"]+".json")).write_text(json.dumps(report, indent=2), encoding="utf-8")
        print(f"{target}: {len(data)/1048576:.2f} MiB; {report['nodes']:,} nodes; {report['forbidden_turns']:,} forbidden turns; {report['conservatively_closed_ways']:,} conservatively closed ways", flush=True)
    return [report for _, report in packs]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("osm", type=Path, help="Original .osm, .osm.bz2 or .osm.pbf, including restriction relations")
    parser.add_argument("sdcard", type=Path)
    parser.add_argument("--profile", choices=("both", "driving", "walking"), default="both")
    args = parser.parse_args()
    try:
        convert(args.osm, args.sdcard, ("driving", "walking") if args.profile == "both" else (args.profile,))
    except (ValueError, OSError, ET.ParseError) as error:
        parser.exit(1, f"Routing export failed: {error}\n")


if __name__ == "__main__":
    main()
