/*
 * Overpass helpers: builds the query for a circular area, runs it, and turns the
 * response (nodes, ways with inline geometry, multipolygon relations) into the
 * GeoJSON FeatureCollection that js/mpk.js expects.
 */
(function (global) {
  'use strict';

  const ENDPOINTS = [
    { label: 'overpass-api.de (default)', url: 'https://overpass-api.de/api/interpreter' },
    { label: 'overpass.kumi.systems', url: 'https://overpass.kumi.systems/api/interpreter' },
    { label: 'maps.mail.ru', url: 'https://maps.mail.ru/osm/tools/overpass/api/interpreter' }
  ];

  const MAJOR_ROADS = 'motorway|trunk|primary|secondary|tertiary|unclassified|residential|motorway_link|trunk_link|primary_link|secondary_link|tertiary_link|living_street|service|road';

  const TRAIL_HIGHWAYS = 'path|footway|track|cycleway|bridleway|steps';

  // Feature groups for the checkbox list. Each selector is one Overpass union member.
  // The area beyond 30 km uses exactly one of BEYOND_CHOICES below.
  const GROUPS = {
    base: {
      label: 'Base',
      hint: 'Main roads, rivers and lakes, parks and reserves, peaks, camp/water/toilet/viewpoint points, trailheads',
      selectors: [
        `way["highway"~"^(${MAJOR_ROADS})$"]`,
        'way["waterway"~"^(river|canal)$"]',
        'nwr["natural"="water"]',
        'nwr["water"]',
        'nwr["leisure"~"^(park|nature_reserve)$"]',
        'nwr["boundary"="protected_area"]',
        'nwr["amenity"~"^(drinking_water|toilets|shelter|parking)$"]',
        'nwr["tourism"~"^(camp_site|picnic_site|viewpoint)$"]',
        'nwr["natural"="peak"]',
        'node["highway"="trailhead"]'
      ]
    },
    trails: {
      label: 'Trails',
      hint: 'Paths, footways, tracks, cycleways, bridleways, steps',
      selectors: [`way["highway"~"^(${TRAIL_HIGHWAYS})$"]`]
    },
    minorRoads: {
      label: 'Minor roads',
      hint: 'Other roads not listed under Base',
      selectors: [`way["highway"]["highway"!~"^(${MAJOR_ROADS}|${TRAIL_HIGHWAYS})$"]`]
    },
    streams: {
      label: 'Streams and waterways',
      hint: 'Streams, drains and other waterways',
      selectors: ['way["waterway"]', 'nwr["natural"~"^(spring|waterfall)$"]']
    },
    buildings: {
      label: 'Buildings',
      hint: 'Building outlines (large in cities)',
      selectors: ['nwr["building"]']
    },
    railways: {
      label: 'Railways',
      hint: 'Rail lines, tram and subway lines, stations',
      selectors: [
        'way["railway"~"^(rail|light_rail|subway|tram|narrow_gauge)$"]',
        'nwr["railway"~"^(station|halt|tram_stop)$"]'
      ]
    },
    terrain: {
      label: 'Cliffs and ridges',
      hint: 'Cliffs, ridges, mountain ranges, bare rock',
      selectors: ['nwr["natural"~"^(cliff|ridge|mountain_range|bare_rock)$"]']
    },
    boundaries: {
      label: 'Boundaries and private land',
      hint: 'Protected areas, national parks, private-access ways',
      selectors: [
        'nwr["boundary"~"^(protected_area|national_park)$"]',
        'way["access"="private"]'
      ]
    },
    landcover: {
      label: 'Forests and landuse',
      hint: 'Forest, recreation ground, woods, scrub, grassland',
      selectors: [
        'nwr["landuse"~"^(forest|recreation_ground)$"]',
        'nwr["natural"~"^(wood|scrub|grassland)$"]'
      ]
    },
    amenities: {
      label: 'All named amenities',
      hint: 'Every amenity and tourism point, not just the Base set',
      selectors: ['nwr["amenity"]', 'nwr["tourism"]']
    }
  };

  const GROUP_ORDER = ['base', 'trails', 'minorRoads', 'streams', 'buildings', 'railways',
    'terrain', 'boundaries', 'landcover', 'amenities'];

  // Radius beyond which only the chosen beyond-30 km layer is requested.
  const FULL_DETAIL_KM = 30;
  const BEYOND_CHOICES = {
    base: { label: 'Base', groups: ['base'] },
    trails: { label: 'Trails', groups: ['trails'] }
  };

  function selectorsFor(groups) {
    const seen = new Set();
    for (const key of groups) {
      if (!GROUPS[key]) throw new Error('Unknown feature group: ' + key);
      for (const s of GROUPS[key].selectors) seen.add(s);
    }
    return [...seen];
  }

  function buildQuery({ lat, lon, radiusM, groups, timeoutS = 180 }) {
    const around = `(around:${Math.round(radiusM)},${lat},${lon})`;
    const selectors = selectorsFor(groups).map((s) => `  ${s}${around};`);
    return `[out:json][timeout:${timeoutS}];\n(\n${selectors.join('\n')}\n);\nout geom;`;
  }

  // Count-only query: returns how many distinct OSM elements match, without downloading them.
  function buildCountQuery({ lat, lon, radiusM, groups, timeoutS = 90 }) {
    const around = `(around:${Math.round(radiusM)},${lat},${lon})`;
    const selectors = selectorsFor(groups).map((s) => `  ${s}${around};`);
    return `[out:json][timeout:${timeoutS}];\n(\n${selectors.join('\n')}\n);\nout count;`;
  }

  // ALPR points for camera alerts. Ways carry a center (out center), so every match has coordinates.
  function buildCameraQuery({ lat, lon, radiusM, count = false, timeoutS = 180 }) {
    const around = `(around:${Math.round(radiusM)},${lat},${lon})`;
    const output = count ? 'out count;' : 'out center;';
    return `[out:json][timeout:${timeoutS}];\nnwr["surveillance:type"="ALPR"]${around};\n${output}`;
  }

  // Returns the element total from an "out count" response.
  function countFrom(json) {
    const el = (json.elements || []).find((e) => e.type === 'count');
    return el && el.tags ? Number(el.tags.total) || 0 : 0;
  }

  // Equirectangular distance in metres; accurate enough for a 30 km test.
  function distanceM(lat1, lon1, lat2, lon2) {
    const rad = Math.PI / 180;
    const x = (lon2 - lon1) * rad * Math.cos((lat1 + lat2) / 2 * rad);
    const y = (lat2 - lat1) * rad;
    return Math.sqrt(x * x + y * y) * 6371000;
  }

  // True if any point of an element lies farther than radiusM from the center.
  function extendsBeyond(element, centerLat, centerLon, radiusM) {
    const points = [];
    if (element.type === 'node') points.push(element);
    else if (element.type === 'way') points.push(...(element.geometry || []));
    else if (element.type === 'relation') {
      for (const m of element.members || []) points.push(...(m.geometry || []));
    }
    return points.some((p) => distanceM(centerLat, centerLon, p.lat, p.lon) > radiusM);
  }

  // Client-side limit. Overpass itself stops a query at its own timeout (180 s here).
  const REQUEST_TIMEOUT_MS = 200000;
  // Pauses before each retry. Only transient server errors are retried.
  const RETRY_DELAYS_S = [10, 30];
  const RETRYABLE_STATUS = new Set([429, 500, 502, 503, 504]);

  function abortError() {
    const error = new Error('Cancelled');
    error.name = 'AbortError';
    return error;
  }

  function httpError(status) {
    const hints = {
      429: 'The server is limiting requests. Wait a minute or choose another server.',
      502: 'The server could not get an answer from its query engine. This usually means it is overloaded or the query ran too long.',
      503: 'The server is busy. Try again shortly or choose another server.',
      504: 'The query timed out on the server. Try a smaller radius or fewer features.'
    };
    const error = new Error(`Overpass returned HTTP ${status}. ${hints[status] || ''}`.trim());
    error.status = status;
    return error;
  }

  // Waits, reporting the seconds left each second. Cancelling the signal ends the wait.
  function pause(seconds, signal, onWait) {
    return new Promise((resolve, reject) => {
      let left = seconds;
      const timer = setInterval(() => {
        left -= 1;
        if (left <= 0) { clearInterval(timer); resolve(); return; }
        if (onWait) onWait(left);
      }, 1000);
      if (signal) {
        signal.addEventListener('abort', () => { clearInterval(timer); reject(abortError()); }, { once: true });
      }
    });
  }

  // One request. onElapsed(seconds) fires each second so the UI can show the server is still working.
  async function postOnce(endpoint, query, signal, onElapsed) {
    const controller = new AbortController();
    const cancel = () => controller.abort();
    if (signal) signal.addEventListener('abort', cancel, { once: true });
    const started = Date.now();
    const clock = setInterval(() => { if (onElapsed) onElapsed(Math.floor((Date.now() - started) / 1000)); }, 1000);
    const limit = setTimeout(() => controller.abort(), REQUEST_TIMEOUT_MS);
    try {
      const response = await fetch(endpoint, {
        method: 'POST',
        headers: { 'Content-Type': 'application/x-www-form-urlencoded' },
        body: 'data=' + encodeURIComponent(query),
        signal: controller.signal
      });
      if (!response.ok) throw httpError(response.status);
      const json = await response.json();
      if (!Array.isArray(json.elements)) {
        throw new Error('Overpass error: ' + (json.remark || 'unexpected response'));
      }
      return json;
    } catch (error) {
      if (signal && signal.aborted) throw abortError();
      if (controller.signal.aborted) {
        throw new Error(`No answer after ${REQUEST_TIMEOUT_MS / 1000} s. The server may be overloaded; try again or choose another server.`);
      }
      throw error;
    } finally {
      clearInterval(clock);
      clearTimeout(limit);
      if (signal) signal.removeEventListener('abort', cancel);
    }
  }

  // hooks: onElapsed(s) while a request runs; onWait(s) during a retry pause;
  // onRetry(message, delaySeconds) before each retry.
  async function fetchOverpass(endpoint, query, signal, hooks = {}) {
    for (let attempt = 0; ; attempt++) {
      try {
        return await postOnce(endpoint, query, signal, hooks.onElapsed);
      } catch (error) {
        if (error.name === 'AbortError') throw error;
        const retryable = RETRYABLE_STATUS.has(error.status) || error instanceof TypeError;
        if (!retryable || attempt >= RETRY_DELAYS_S.length) throw error;
        const delay = RETRY_DELAYS_S[attempt];
        const reason = error instanceof TypeError ? 'The request did not reach the server.' : error.message;
        if (hooks.onRetry) {
          hooks.onRetry(`${reason} Retrying in ${delay} s (attempt ${attempt + 2} of ${RETRY_DELAYS_S.length + 1}).`, delay);
        }
        await pause(delay, signal, hooks.onWait);
      }
    }
  }

  // Overpass publishes free query slots at /status next to /interpreter. The page format
  // is not a documented API, so anything unrecognised is reported as "responded" and not guessed at.
  async function checkStatus(endpoint, signal) {
    const response = await fetch(endpoint.replace(/\/interpreter$/, '/status'), { signal });
    if (!response.ok) throw new Error(`Status page returned HTTP ${response.status}`);
    const text = await response.text();
    const free = /(\d+)\s+slots?\s+available\s+now/i.exec(text);
    if (free) return `${free[1]} free query slot(s)`;
    const busy = /available\s+after:[^\n]*?in\s+(\d+)\s+seconds?/i.exec(text);
    if (busy) return `All slots busy; next slot in about ${busy[1]} s`;
    return 'Server responded, but the status page format was not recognised';
  }

  const AREA_KEYS = ['building', 'landuse', 'leisure', 'amenity', 'tourism', 'water', 'boundary', 'aeroway'];
  const AREA_NATURAL = ['water', 'wood', 'scrub', 'grassland', 'heath'];

  function isAreaTags(tags) {
    if (tags.area === 'yes') return true;
    if (tags.area === 'no') return false;
    if (AREA_KEYS.some((k) => tags[k] !== undefined)) return true;
    return AREA_NATURAL.includes(tags.natural);
  }

  const same = (a, b) => a[0] === b[0] && a[1] === b[1];

  // Joins open way segments end-to-end into closed rings. Coordinates are [lon, lat].
  function stitch(segments) {
    const pool = segments.map((s) => s.slice());
    const rings = [];
    while (pool.length) {
      let ring = pool.shift();
      let closed = ring.length > 2 && same(ring[0], ring[ring.length - 1]);
      let progress = true;
      while (!closed && progress) {
        progress = false;
        for (let i = 0; i < pool.length; i++) {
          const s = pool[i];
          const end = ring[ring.length - 1];
          if (same(s[0], end)) {
            ring = ring.concat(s.slice(1));
          } else if (same(s[s.length - 1], end)) {
            ring = ring.concat(s.slice(0, -1).reverse());
          } else {
            continue;
          }
          pool.splice(i, 1);
          progress = true;
          break;
        }
        closed = ring.length > 2 && same(ring[0], ring[ring.length - 1]);
      }
      if (closed && ring.length >= 4) rings.push(ring);
    }
    return rings;
  }

  // Ray-casting test; p and ring points are [lon, lat].
  function inRingLonLat(p, ring) {
    const x = p[0], y = p[1];
    let inside = false;
    for (let i = 0; i < ring.length - 1; i++) {
      const [x1, y1] = ring[i], [x2, y2] = ring[i + 1];
      if ((y1 > y) !== (y2 > y) && x < (x2 - x1) * (y - y1) / (y2 - y1) + x1) inside = !inside;
    }
    return inside;
  }

  function relationFeature(element) {
    const tags = element.tags || {};
    const members = (element.members || [])
      .filter((m) => m.type === 'way' && Array.isArray(m.geometry) && m.geometry.length >= 2)
      .map((m) => ({ role: m.role || '', coords: m.geometry.map((p) => [p.lon, p.lat]) }));

    if (tags.type === 'multipolygon') {
      const outers = stitch(members.filter((m) => m.role !== 'inner').map((m) => m.coords));
      const inners = stitch(members.filter((m) => m.role === 'inner').map((m) => m.coords));
      if (!outers.length) return null;
      const polygons = outers.map((outer) => [outer]);
      for (const inner of inners) {
        const owner = outers.findIndex((outer) => inRingLonLat(inner[0], outer));
        if (owner >= 0) polygons[owner].push(inner);
      }
      const geometry = polygons.length === 1
        ? { type: 'Polygon', coordinates: polygons[0] }
        : { type: 'MultiPolygon', coordinates: polygons };
      return { type: 'Feature', properties: { ...tags }, geometry };
    }

    if (tags.type === 'boundary') {
      // Closed boundaries (e.g. protected areas) become areas; the rest stay lines.
      const rings = stitch(members.map((m) => m.coords));
      if (rings.length) {
        const geometry = rings.length === 1
          ? { type: 'Polygon', coordinates: [rings[0]] }
          : { type: 'MultiPolygon', coordinates: rings.map((r) => [r]) };
        return { type: 'Feature', properties: { ...tags }, geometry };
      }
      if (!members.length) return null;
      return { type: 'Feature', properties: { ...tags },
        geometry: { type: 'MultiLineString', coordinates: members.map((m) => m.coords) } };
    }
    return null;
  }

  function overpassToGeoJSON(json) {
    const features = [];
    for (const element of json.elements || []) {
      const tags = element.tags || {};
      if (element.type === 'node') {
        if (Object.keys(tags).length && typeof element.lat === 'number') {
          features.push({ type: 'Feature', properties: { ...tags },
            geometry: { type: 'Point', coordinates: [element.lon, element.lat] } });
        }
      } else if (element.type === 'way') {
        const coords = (element.geometry || []).map((p) => [p.lon, p.lat]);
        if (coords.length < 2) continue;
        const closed = coords.length >= 4 && same(coords[0], coords[coords.length - 1]);
        const geometry = closed && isAreaTags(tags)
          ? { type: 'Polygon', coordinates: [coords] }
          : { type: 'LineString', coordinates: coords };
        features.push({ type: 'Feature', properties: { ...tags }, geometry });
      } else if (element.type === 'relation') {
        const feature = relationFeature(element);
        if (feature) features.push(feature);
      }
    }
    return { type: 'FeatureCollection', features };
  }

  global.Overpass = {
    ENDPOINTS, GROUPS, GROUP_ORDER, FULL_DETAIL_KM, BEYOND_CHOICES,
    buildQuery, buildCountQuery, buildCameraQuery, countFrom, extendsBeyond, fetchOverpass, checkStatus, overpassToGeoJSON
  };
  if (typeof module !== 'undefined' && module.exports) module.exports = global.Overpass;
})(typeof window !== 'undefined' ? window : globalThis);
