/*
 * MPK2 map-pack builder: a browser port of tools/geojson_to_mpk.py.
 * Given a GeoJSON FeatureCollection it returns the same tile packs, maps/index.csv,
 * maps/metadata.cfg and search/places.csv that the Python converter writes.
 * No dependencies. Format reference: tools/MAP_PACK_FORMAT.md.
 */
(function (global) {
  'use strict';

  const MAX_RECORD_POINTS = 96;
  const GEOMETRY_POINT = 0, GEOMETRY_LINE = 1, GEOMETRY_POLYGON = 2;
  const FEATURE_START = 1, FEATURE_END = 2, RING_START = 4, RING_END = 8, RING_HOLE = 16;
  const METERS_PER_DEGREE = 111320.0;
  const DEG_TO_RAD = Math.PI / 180; // same constant CPython uses for math.radians
  const TYPES = {
    major_road: 1, road: 2, trail: 3, river: 4, water: 5, park: 6, contour: 7,
    boundary: 8, mountain: 9, summit: 10, railway: 11, building: 12, poi: 13, hazard: 14
  };
  const ZOOM = {
    major_road: 1, water: 1, park: 2, road: 3, river: 3, railway: 3, trail: 4,
    boundary: 3, contour: 4, building: 5, poi: 4, mountain: 3, summit: 4, hazard: 3
  };
  // Drawing order: backgrounds first, points last (matches the Python converter).
  const LAYER_ORDER = { 6: 0, 5: 1, 12: 2, 8: 3, 14: 4, 11: 5, 4: 6, 2: 7, 1: 8, 3: 9, 7: 10, 9: 11, 10: 12, 13: 13 };
  const FILLED = new Set(['water', 'park', 'building', 'poi']);
  const KEYWORD_KEYS = ['map_type', 'amenity', 'tourism', 'highway', 'natural', 'waterway',
    'water', 'leisure', 'landuse', 'railway', 'boundary', 'hazard', 'ford'];
  const NAME_FALLBACKS = [
    ['amenity', { drinking_water: 'Drinking water', toilets: 'Toilets', shelter: 'Shelter', parking: 'Parking' }],
    ['tourism', { camp_site: 'Campsite', picnic_site: 'Picnic site', viewpoint: 'Viewpoint' }],
    ['highway', { trailhead: 'Trailhead' }],
    ['natural', { spring: 'Spring', waterfall: 'Waterfall' }],
    ['railway', { station: 'Station', halt: 'Station', tram_stop: 'Tram stop' }]
  ];

  const enc = new TextEncoder();
  const dec = new TextDecoder();

  class LimitError extends Error {}

  // ---------- small helpers that mirror Python semantics ----------

  // Python's round() rounds half to even.
  function pyRound(x) {
    const f = Math.floor(x);
    const d = x - f;
    if (d > 0.5) return f + 1;
    if (d < 0.5) return f;
    return f % 2 === 0 ? f : f + 1;
  }
  const e6 = (v) => pyRound(v * 1e6);
  const radians = (d) => d * DEG_TO_RAD;
  const has = (obj, key) => Object.prototype.hasOwnProperty.call(obj, key);
  const same = (a, b) => a[0] === b[0] && a[1] === b[1];

  function truthy(v) {
    return v !== undefined && v !== null && v !== false && v !== '' && v !== 0 &&
      !(Array.isArray(v) && v.length === 0);
  }
  function lower(v) {
    return v === undefined || v === null ? '' : String(v).toLowerCase();
  }
  function cleanText(text) {
    return String(text).replace(/,/g, ' ').replace(/"/g, ' ').split(/\s+/).filter(Boolean).join(' ');
  }
  function truncateUtf8(text, maxBytes) {
    const bytes = enc.encode(text);
    if (bytes.length <= maxBytes) return text;
    let end = maxBytes;
    if ((bytes[end] & 0xc0) === 0x80) {
      while (end > 0 && (bytes[end] & 0xc0) === 0x80) end--;
    }
    return dec.decode(bytes.slice(0, end));
  }
  const cleanName = (value) => truncateUtf8(cleanText(value === undefined || value === null ? '' : String(value)), 47);

  // ---------- feature classification (mirrors as_type) ----------

  function asType(p, geometryKind) {
    const explicit = lower(p.map_type);
    if (has(TYPES, explicit)) return explicit;
    if (truthy(p.hazard) || ['cliff', 'bare_rock'].includes(p.natural) || truthy(p.avalanche) ||
        truthy(p.landslide) || truthy(p.burn_area) || ['yes', 'stepping_stones'].includes(p.ford) ||
        ['steep', 'avalanche'].includes(p.slope_class)) {
      return 'hazard';
    }
    const highway = lower(p.highway);
    const isPoint = geometryKind === 'Point' || geometryKind === 'MultiPoint';
    if (highway && isPoint) {
      if (highway === 'trailhead' || (truthy(p.name) &&
          ['bus_stop', 'platform', 'motorway_junction', 'elevator'].includes(highway))) return 'poi';
      return null;
    }
    if (['path', 'footway', 'track', 'cycleway', 'bridleway', 'steps'].includes(highway)) return 'trail';
    if (['motorway', 'trunk', 'primary', 'secondary', 'motorway_link', 'trunk_link',
      'primary_link', 'secondary_link'].includes(highway)) return 'major_road';
    if (highway) return 'road';
    if (truthy(p.railway)) {
      if (isPoint) return ['station', 'halt', 'tram_stop'].includes(p.railway) ? 'poi' : null;
      return 'railway';
    }
    if (truthy(p.waterway)) {
      if (isPoint) return (truthy(p.name) || ['weir', 'dam'].includes(p.waterway)) ? 'poi' : null;
      return 'river';
    }
    if (truthy(p.water) || p.natural === 'water') return 'water';
    if (['park', 'nature_reserve'].includes(p.leisure) || p.boundary === 'protected_area' ||
        ['forest', 'recreation_ground'].includes(p.landuse)) return 'park';
    if (truthy(p.boundary) || p.access === 'private') return 'boundary';
    if (truthy(p.building)) return 'building';
    const natural = lower(p.natural);
    if (['spring', 'waterfall'].includes(natural)) return 'poi';
    if (natural === 'peak') return 'summit';
    if (['mountain_range', 'ridge'].includes(natural)) return 'mountain';
    if (p.contour !== undefined && p.contour !== null) return 'contour';
    if (truthy(p.name) || truthy(p.amenity) || truthy(p.tourism)) return 'poi';
    return null;
  }

  function featureName(p) {
    const supplied = truthy(p.name) ? p.name : (truthy(p.ref) ? p.ref : null);
    if (supplied) return cleanName(supplied);
    for (const [tag, names] of NAME_FALLBACKS) {
      if (has(names, p[tag])) return names[p[tag]];
    }
    return '';
  }

  function featureKeywords(p) {
    const words = [];
    for (const key of KEYWORD_KEYS) {
      const value = p[key];
      if (truthy(value) && (typeof value === 'string' || typeof value === 'number')) words.push(String(value));
    }
    return truncateUtf8(cleanText(words.join(' ')), 79);
  }

  // ---------- geometry ----------

  // Converts a GeoJSON [lon, lat] pair to our internal [lat, lon] pair.
  function coordinate(v) {
    if (!Array.isArray(v) || v.length < 2) throw new Error('Invalid GeoJSON coordinate');
    const lon = Number(v[0]), lat = Number(v[1]);
    if (!Number.isFinite(lat) || !Number.isFinite(lon) || Math.abs(lat) > 90 || Math.abs(lon) > 180) {
      throw new Error('Coordinates must be finite WGS84 longitude/latitude');
    }
    return [lat, lon];
  }

  function flattenGeometry(g, out = []) {
    if (g === null || g === undefined) return out;
    if (typeof g !== 'object') throw new Error('Feature geometry must be an object or null');
    if (g.type === 'GeometryCollection') {
      for (const child of g.geometries || []) flattenGeometry(child, out);
    } else {
      out.push(g);
    }
    return out;
  }

  // Separate coordinate sequences; MultiPoint members stay single points.
  function geometryParts(g) {
    const out = [];
    const c = g.coordinates;
    if (!c || (Array.isArray(c) && c.length === 0)) return out;
    switch (g.type) {
      case 'Point': out.push([coordinate(c)]); break;
      case 'MultiPoint': for (const p of c) out.push([coordinate(p)]); break;
      case 'LineString': out.push(c.map(coordinate)); break;
      case 'Polygon':
      case 'MultiLineString': for (const line of c) out.push(line.map(coordinate)); break;
      case 'MultiPolygon':
        for (const polygon of c) for (const ring of polygon) out.push(ring.map(coordinate));
        break;
      default: throw new Error('Unsupported GeoJSON geometry: ' + g.type);
    }
    return out;
  }

  // Each polygon is an array of rings (outer first, then holes), closed and in [lat, lon].
  function geometryPolygons(g) {
    const c = g.coordinates || [];
    const polygons = g.type === 'Polygon' ? [c] : c;
    const result = [];
    for (const polygon of polygons) {
      const rings = [];
      for (const rawRing of polygon) {
        const ring = simplify(rawRing.map(coordinate), 0);
        if (ring.length && !same(ring[0], ring[ring.length - 1])) ring.push(ring[0]);
        if (ring.length < 4) throw new Error('A polygon ring needs three distinct vertices and closure');
        rings.push(ring);
      }
      if (rings.length) result.push(rings);
    }
    return result;
  }

  // Even/odd containment; p and ring points are [lat, lon].
  function inRing(p, ring) {
    const lat = p[0], lon = p[1];
    let inside = false;
    for (let i = 0; i < ring.length - 1; i++) {
      const a = ring[i], b = ring[i + 1];
      if ((a[0] > lat) !== (b[0] > lat)) {
        const crossing = a[1] + (b[1] - a[1]) * (lat - a[0]) / (b[0] - a[0]);
        if (lon < crossing) inside = !inside;
      }
    }
    return inside;
  }
  function inPolygon(p, rings) {
    return inRing(p, rings[0]) && !rings.slice(1).some((hole) => inRing(p, hole));
  }

  function polygonIntersectsTile(rings, bounds) {
    const center = [(bounds[0] + bounds[2]) / 2, (bounds[1] + bounds[3]) / 2];
    if (inPolygon(center, rings)) return true;
    for (const ring of rings) {
      for (let i = 0; i < ring.length - 1; i++) {
        if (clipSegment(ring[i], ring[i + 1], bounds) !== null) return true;
      }
    }
    return false;
  }

  function representativePolygonPoint(rings) {
    const ring = rings[0];
    const [originLat, originLon] = ring[0];
    let twiceArea = 0, latSum = 0, lonSum = 0;
    for (let i = 0; i < ring.length - 1; i++) {
      const aLat = ring[i][0] - originLat, aLon = ring[i][1] - originLon;
      const bLat = ring[i + 1][0] - originLat, bLon = ring[i + 1][1] - originLon;
      const cross = aLon * bLat - bLon * aLat;
      twiceArea += cross;
      latSum += (aLat + bLat) * cross;
      lonSum += (aLon + bLon) * cross;
    }
    if (twiceArea) {
      const center = [originLat + latSum / (3 * twiceArea), originLon + lonSum / (3 * twiceArea)];
      if (inPolygon(center, rings)) return center;
    }
    return ring[0];
  }

  // Iterative Douglas-Peucker in a local metric plane, with the closed-ring guard.
  function simplify(points, toleranceM) {
    const unique = [];
    let previous = null;
    for (const p of points) {
      const encoded = [e6(p[0]), e6(p[1])];
      if (!previous || encoded[0] !== previous[0] || encoded[1] !== previous[1]) {
        unique.push(p);
        previous = encoded;
      }
    }
    if (unique.length <= 2 || toleranceM === 0) return unique;
    const closed = same(unique[0], unique[unique.length - 1]);
    const lonScale = METERS_PER_DEGREE * Math.max(0.01, Math.cos(radians(unique[0][0])));
    const originLat = unique[0][0], originLon = unique[0][1];
    const xy = unique.map(([lat, lon]) => [(lon - originLon) * lonScale, (lat - originLat) * METERS_PER_DEGREE]);
    const keep = new Set([0, unique.length - 1]);
    const stack = [[0, unique.length - 1]];
    const squared = toleranceM * toleranceM;
    while (stack.length) {
      const [start, end] = stack.pop();
      const [ax, ay] = xy[start], [bx, by] = xy[end];
      const dx = bx - ax, dy = by - ay;
      const length = dx * dx + dy * dy;
      let farthest = null, distance = squared;
      for (let i = start + 1; i < end; i++) {
        const px = xy[i][0], py = xy[i][1];
        const along = length ? Math.max(0, Math.min(1, ((px - ax) * dx + (py - ay) * dy) / length)) : 0;
        const candidate = (px - ax - along * dx) ** 2 + (py - ay - along * dy) ** 2;
        if (candidate > distance) { farthest = i; distance = candidate; }
      }
      if (farthest !== null) {
        keep.add(farthest);
        stack.push([start, farthest], [farthest, end]);
      }
    }
    const result = [...keep].sort((a, b) => a - b).map((i) => unique[i]);
    return closed && result.length < 4 ? unique : result;
  }

  // ---------- tiling (same grid as the Python converter) ----------

  function tileLonSize(row, sizeKm) {
    const latitude = (row + 0.5) * sizeKm / 111.32;
    return sizeKm / (111.32 * Math.max(0.2, Math.cos(radians(latitude))));
  }
  function tileKey(lat, lon, sizeKm) {
    const row = Math.floor(lat / (sizeKm / 111.32));
    return [row, Math.floor(lon / tileLonSize(row, sizeKm))];
  }
  function tileBounds(key, sizeKm) {
    const latSize = sizeKm / 111.32;
    const lonSize = tileLonSize(key[0], sizeKm);
    return [
      Math.max(-90, key[0] * latSize), Math.max(-180, key[1] * lonSize),
      Math.min(90, (key[0] + 1) * latSize), Math.min(180, (key[1] + 1) * lonSize)
    ];
  }
  function candidateTiles(points, sizeKm, limit) {
    let minLat = Infinity, maxLat = -Infinity, minLon = Infinity, maxLon = -Infinity;
    for (const [lat, lon] of points) {
      if (lat < minLat) minLat = lat;
      if (lat > maxLat) maxLat = lat;
      if (lon < minLon) minLon = lon;
      if (lon > maxLon) maxLon = lon;
    }
    if (maxLon - minLon > 180) {
      throw new Error('Antimeridian-crossing geometry is not supported');
    }
    const firstRow = tileKey(minLat, minLon, sizeKm)[0];
    const lastRow = tileKey(maxLat, maxLon, sizeKm)[0];
    const keys = [];
    for (let row = firstRow; row <= lastRow; row++) {
      const lonSize = tileLonSize(row, sizeKm);
      const firstCol = Math.floor(minLon / lonSize), lastCol = Math.floor(maxLon / lonSize);
      if (keys.length + (lastCol - firstCol + 1) > limit) {
        throw new Error(`One geometry spans over ${limit} tiles; it was skipped`);
      }
      for (let col = firstCol; col <= lastCol; col++) keys.push([row, col]);
    }
    return keys;
  }

  // Liang-Barsky clipping on [lat, lon] pairs.
  function clipSegment(a, b, bounds) {
    const [minLat, minLon, maxLat, maxLon] = bounds;
    const dlat = b[0] - a[0], dlon = b[1] - a[1];
    let lower = 0, upper = 1;
    const tests = [
      [-dlat, a[0] - minLat], [dlat, maxLat - a[0]],
      [-dlon, a[1] - minLon], [dlon, maxLon - a[1]]
    ];
    for (const [direction, distance] of tests) {
      if (direction === 0) {
        if (distance < 0) return null;
      } else if (direction < 0) {
        lower = Math.max(lower, distance / direction);
      } else {
        upper = Math.min(upper, distance / direction);
      }
      if (lower > upper) return null;
    }
    return [
      [a[0] + lower * dlat, a[1] + lower * dlon],
      [a[0] + upper * dlat, a[1] + upper * dlon]
    ];
  }

  function clippedParts(points, bounds) {
    const out = [];
    if (points.length === 1) {
      const [lat, lon] = points[0];
      if (bounds[0] <= lat && lat <= bounds[2] && bounds[1] <= lon && lon <= bounds[3]) out.push(points);
      return out;
    }
    let current = [];
    for (let i = 0; i < points.length - 1; i++) {
      const clipped = clipSegment(points[i], points[i + 1], bounds);
      if (clipped === null) {
        if (current.length) { out.push(current); current = []; }
        continue;
      }
      const [start, end] = clipped;
      if (current.length) {
        const last = current[current.length - 1];
        if (Math.abs(last[0] - start[0]) > 1e-10 || Math.abs(last[1] - start[1]) > 1e-10) {
          out.push(current);
          current = [];
        }
      }
      if (!current.length) current.push(start);
      const tail = current[current.length - 1];
      if (!(end[0] === tail[0] && end[1] === tail[1])) current.push(end);
    }
    if (current.length) out.push(current);
    return out;
  }

  function chunks(points, size = MAX_RECORD_POINTS) {
    // Consecutive records share exactly one endpoint.
    const out = [];
    const step = size - 1;
    const stop = Math.max(1, points.length - 1);
    for (let start = 0; start < stop; start += step) out.push(points.slice(start, start + size));
    return out;
  }

  // ---------- pack writer ----------

  class PackWriter {
    constructor(tileKm, maxTiles, maxOutputBytes) {
      this.tileKm = tileKm;
      this.maxTiles = maxTiles;
      this.maxOutputBytes = maxOutputBytes;
      this.tiles = new Map();
      this.totalBytes = 0;
      this.totalRecords = 0;
    }

    write(key, typeCode, minZoom, name, points, geometry, flags) {
      if (!(points.length >= 1 && points.length <= MAX_RECORD_POINTS)) throw new Error('Invalid MPK2 record point count');
      if (geometry === GEOMETRY_POINT && points.length !== 1) throw new Error('A point record needs exactly one point');
      if (geometry !== GEOMETRY_POINT && points.length < 2) throw new Error('An edge record needs at least two points');
      const nameBytes = enc.encode(cleanName(name));
      const recordBytes = 6 + nameBytes.length + 8 * points.length;
      const id = key[0] + ',' + key[1];
      let added = recordBytes;
      if (!this.tiles.has(id)) {
        if (this.tiles.size >= this.maxTiles) throw new LimitError('Area exceeds the tile limit; use a smaller radius');
        added += 26;
      }
      if (this.totalBytes + added > this.maxOutputBytes) {
        throw new LimitError('Generated maps exceed the output size limit; use a smaller radius or lower detail');
      }
      if (!this.tiles.has(id)) {
        this.tiles.set(id, { key, bounds: tileBounds(key, this.tileKm), count: 0, buckets: new Map() });
      }
      const tile = this.tiles.get(id);
      const bucket = LAYER_ORDER[typeCode];
      const buf = new Uint8Array(recordBytes);
      const view = new DataView(buf.buffer);
      buf[0] = typeCode;
      buf[1] = minZoom;
      buf[2] = points.length;
      buf[3] = nameBytes.length;
      buf[4] = geometry;
      buf[5] = flags;
      buf.set(nameBytes, 6);
      let offset = 6 + nameBytes.length;
      for (const [lat, lon] of points) {
        view.setInt32(offset, e6(lat), true);
        view.setInt32(offset + 4, e6(lon), true);
        offset += 8;
      }
      if (!tile.buckets.has(bucket)) tile.buckets.set(bucket, []);
      tile.buckets.get(bucket).push(buf);
      tile.count++;
      this.totalRecords++;
      this.totalBytes += added;
    }

    // Returns the finished pack files sorted like the Python index.
    finish() {
      const tiles = [...this.tiles.values()].sort((a, b) => (a.key[0] - b.key[0]) || (a.key[1] - b.key[1]));
      const packs = [];
      const indexRows = [];
      for (const tile of tiles) {
        const bounds = tile.bounds.map(e6);
        const name = `tile_${tile.key[0]}_${tile.key[1]}.mpk`;
        const records = [];
        for (const [, list] of [...tile.buckets.entries()].sort((a, b) => a[0] - b[0])) records.push(...list);
        const bodyLength = records.reduce((sum, r) => sum + r.length, 0);
        const out = new Uint8Array(26 + bodyLength);
        const view = new DataView(out.buffer);
        out.set(enc.encode('MPK2'), 0);
        view.setUint16(4, 2, true);
        view.setInt32(6, bounds[0], true);
        view.setInt32(10, bounds[1], true);
        view.setInt32(14, bounds[2], true);
        view.setInt32(18, bounds[3], true);
        view.setUint32(22, tile.count, true);
        let offset = 26;
        for (const r of records) { out.set(r, offset); offset += r.length; }
        packs.push({ path: 'maps/' + name, data: out });
        indexRows.push([name, ...bounds].join(','));
      }
      return { packs, indexRows };
    }
  }

  function writeLineGroup(writer, key, typeName, name, points, geometry) {
    if (geometry === GEOMETRY_LINE) {
      // Rectangle tangencies and sub-E6 segments can produce singleton edges.
      points = simplify(points, 0);
      if (points.length < 2) return;
    }
    const segments = chunks(points);
    segments.forEach((segment, index) => {
      let flags = index === 0 ? FEATURE_START : 0;
      if (index * (MAX_RECORD_POINTS - 1) + MAX_RECORD_POINTS >= points.length) flags |= FEATURE_END;
      if (segment.length) writer.write(key, TYPES[typeName], ZOOM[typeName], name, segment, geometry, flags);
    });
  }

  function writePolygonGroup(writer, key, typeName, name, rings) {
    rings.forEach((ring, ringIndex) => {
      const segments = chunks(ring);
      segments.forEach((segment, index) => {
        const last = index * (MAX_RECORD_POINTS - 1) + MAX_RECORD_POINTS >= ring.length;
        let flags = ringIndex ? RING_HOLE : 0;
        if (index === 0) {
          flags |= RING_START;
          if (ringIndex === 0) flags |= FEATURE_START;
        }
        if (last) {
          flags |= RING_END;
          if (ringIndex === rings.length - 1) flags |= FEATURE_END;
        }
        writer.write(key, TYPES[typeName], ZOOM[typeName], name, segment, GEOMETRY_POLYGON, flags);
      });
    });
  }

  // ---------- per-feature planning, then writing ----------

  // Computes every tile placement first, so a bad feature never half-writes.
  function planFeature(feature, tileKm, simplifyM) {
    if (!feature || typeof feature !== 'object' || feature.type !== 'Feature') {
      throw new Error('Each entry must be a GeoJSON Feature');
    }
    let props = feature.properties === undefined || feature.properties === null ? {} : feature.properties;
    if (typeof props !== 'object' || Array.isArray(props)) throw new Error('Feature properties must be an object or null');
    // Some exports keep OSM tags in a nested "tags" object.
    if (props.tags && typeof props.tags === 'object' && !Array.isArray(props.tags)) props = { ...props, ...props.tags };

    const name = featureName(props);
    const ops = [];
    let place = null, placeType = null, used = false;
    for (const g of flattenGeometry(feature.geometry)) {
      const kind = g.type;
      const typeName = asType(props, kind);
      if (!typeName) continue;
      used = true;
      if ((kind === 'Polygon' || kind === 'MultiPolygon') && FILLED.has(typeName)) {
        for (const rings of geometryPolygons(g)) {
          const representative = representativePolygonPoint(rings);
          if (!place) { place = representative; placeType = typeName; }
          if (typeName === 'poi') {
            // An amenity footprint becomes one pin, not one per boundary vertex.
            ops.push({ kind: 'line', key: tileKey(representative[0], representative[1], tileKm), typeName, name,
              points: [representative], geometry: GEOMETRY_POINT });
          } else {
            for (const key of candidateTiles(rings[0], tileKm, 4096)) {
              if (polygonIntersectsTile(rings, tileBounds(key, tileKm))) {
                ops.push({ kind: 'poly', key, typeName, name, rings });
              }
            }
          }
        }
      } else {
        for (const part of geometryParts(g)) {
          if (!place && part.length) { place = part[Math.floor(part.length / 2)]; placeType = typeName; }
          const points = simplify(part, simplifyM);
          if (!points.length) continue;
          const geometry = part.length === 1 ? GEOMETRY_POINT : GEOMETRY_LINE;
          for (const key of candidateTiles(points, tileKm, 4096)) {
            for (const clipped of clippedParts(points, tileBounds(key, tileKm))) {
              ops.push({ kind: 'line', key, typeName, name, points: clipped, geometry });
            }
          }
        }
      }
    }
    return { ops, name, place, placeType, used, keywords: featureKeywords(props) };
  }

  const TEXT = (s) => enc.encode(s);

  /**
   * Builds SD map files from a GeoJSON FeatureCollection.
   * options: { tileKm, simplifyM, maxOutputMb }
   * Returns { files: [{path, data}], stats }. Paths are relative to the SD root.
   */
  function buildSdMaps(geojson, options = {}) {
    const tileKm = options.tileKm ?? 2;
    const simplifyM = options.simplifyM ?? 2;
    const maxOutputBytes = (options.maxOutputMb ?? 256) * 1048576;
    if (!(tileKm >= 0.1 && tileKm <= 100)) throw new Error('Tile size must be between 0.1 and 100 km');
    if (!(simplifyM >= 0 && simplifyM <= 1000)) throw new Error('Simplification must be between 0 and 1000 m');
    if (!geojson || geojson.type !== 'FeatureCollection' || !Array.isArray(geojson.features)) {
      throw new Error('Input must be a GeoJSON FeatureCollection');
    }

    const writer = new PackWriter(tileKm, 4096, maxOutputBytes);
    const places = new Map();
    const stats = { features: geojson.features.length, skipped: 0, unmapped: 0, warnings: [] };
    const warn = (message) => { if (stats.warnings.length < 8) stats.warnings.push(message); };

    geojson.features.forEach((feature, index) => {
      if (options.onProgress && index % 500 === 0) options.onProgress(index, geojson.features.length);
      let plan;
      try {
        plan = planFeature(feature, tileKm, simplifyM);
      } catch (error) {
        stats.skipped++;
        warn(`Feature ${index + 1} skipped: ${error.message}`);
        return;
      }
      if (!plan.used) { stats.unmapped++; return; }
      for (const op of plan.ops) {
        if (op.kind === 'poly') writePolygonGroup(writer, op.key, op.typeName, op.name, op.rings);
        else writeLineGroup(writer, op.key, op.typeName, op.name, op.points, op.geometry);
      }
      if (plan.name && plan.place && plan.placeType !== 'contour') {
        const id = [plan.name, plan.placeType, e6(plan.place[0]), e6(plan.place[1])].join('\t');
        if (!places.has(id)) {
          places.set(id, { name: plan.name, type: plan.placeType, lat: e6(plan.place[0]),
            lon: e6(plan.place[1]), keywords: plan.keywords });
        }
      }
    });

    if (!writer.totalRecords) throw new Error('No usable map geometry was found in this area.');

    const { packs, indexRows } = writer.finish();
    const placeRows = [...places.values()].sort((a, b) =>
      (a.name < b.name ? -1 : a.name > b.name ? 1 : 0) || (a.lat - b.lat) || (a.lon - b.lon) ||
      (a.type < b.type ? -1 : a.type > b.type ? 1 : 0));

    const indexText = ['# filename,minLatE6,minLonE6,maxLatE6,maxLonE6', ...indexRows].join('\r\n') + '\r\n';
    const placesText = ['# name,type,latE6,lonE6,keywords',
      ...placeRows.map((r) => [r.name, r.type, r.lat, r.lon, r.keywords].join(','))].join('\r\n') + '\r\n';
    const metadataText = ['format=MPK2', 'source=GeoJSON', `tile_km=${tileKm}`,
      `simplify_m=${simplifyM}`, 'contour_interval_m=0', ''].join('\r\n');

    // The firmware searches geographic shards (spatial.idx/csv) built from places.csv.
    const shards = global.SearchShards.buildSpatialShards(placesText);
    const files = [
      ...packs,
      { path: 'maps/index.csv', data: TEXT(indexText) },
      { path: 'maps/metadata.cfg', data: TEXT(metadataText) },
      { path: 'search/places.csv', data: TEXT(placesText) },
      { path: 'search/spatial.csv', data: shards.data },
      { path: 'search/spatial.idx', data: shards.index }
    ];
    stats.tiles = packs.length;
    stats.records = writer.totalRecords;
    stats.bytes = writer.totalBytes;
    stats.places = placeRows.length;
    return { files, stats };
  }

  global.MPK = { buildSdMaps, LimitError, TYPES, pyRound };
  if (typeof module !== 'undefined' && module.exports) module.exports = global.MPK;
})(typeof window !== 'undefined' ? window : globalThis);
