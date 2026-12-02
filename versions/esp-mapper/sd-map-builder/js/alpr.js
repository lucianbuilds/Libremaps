/*
 * ALPR camera alerts: builds the firmware's camera files from ALPR points.
 * Ports tools/build_sd_database.py (FLCAM001 tiles and cameras/manifest.json) and
 * tools/drive_data.py (drive/camera-health.bin). Keep the byte layout identical.
 *
 * Points come from OpenStreetMap nodes or ways tagged surveillance:type=ALPR, the same
 * tag the repository's builder reads and that DeFlock maps.
 */
(function (global) {
  'use strict';

  const MAGIC = 'FLCAM001';
  const RECORD_BYTES = 48;          // double lat, double lon, 32-byte name
  const HEALTH_MAGIC = 'FMDATA01';
  const HEALTH_HEADER_BYTES = 40;
  const HEALTH_RECORD_BYTES = 88;   // 80-byte path, size, CRC-32
  const MAX_HEALTH_TILES = 10000;
  const enc = new TextEncoder();

  // Overpass elements to camera points. Ways and relations use their center.
  function camerasFromOverpass(elements) {
    const cameras = [];
    for (const el of elements) {
      const tags = el.tags || {};
      if (String(tags['surveillance:type'] || '').toUpperCase() !== 'ALPR') continue;
      const at = typeof el.lat === 'number' ? el : el.center;
      if (!at || !Number.isFinite(at.lat) || !Number.isFinite(at.lon)) continue;
      const manufacturer = tags.manufacturer;
      const name = tags.name || (manufacturer ? `${manufacturer} ALPR` : 'ALPR camera');
      cameras.push({ name, latitude: at.lat, longitude: at.lon });
    }
    return cameras;
  }

  // The OLED font is ASCII. Non-ASCII characters become '?', and 31 bytes is the limit
  // so a zero terminator always fits in the 32-byte field.
  function asciiName(name) {
    const ascii = Array.from(String(name)).map((c) => (c.codePointAt(0) < 128 ? c : '?')).join('');
    return enc.encode(ascii).slice(0, 31);
  }

  // Returns { files, records, tiles, healthBytes } for the camera files.
  // files paths are relative to the SD root (cameras/..., drive/camera-health.bin).
  function buildCameraFiles(cameras) {
    const seen = new Set();
    const tiles = new Map();
    const coordinates = [];
    for (const c of cameras) {
      const lat = Number(c.latitude), rawLon = Number(c.longitude);
      if (!Number.isFinite(lat) || !Number.isFinite(rawLon) || Math.abs(lat) > 90 || Math.abs(rawLon) > 180) {
        throw new Error('Invalid latitude/longitude for ' + c.name);
      }
      const lon = rawLon === 180 ? -180 : rawLon;
      const id = lat + ',' + lon;
      if (seen.has(id)) continue;
      seen.add(id);
      const key = [Math.min(899, Math.floor(lat * 10)), Math.floor(lon * 10)];
      const tileId = key.join(',');
      if (!tiles.has(tileId)) tiles.set(tileId, { key, records: [] });
      tiles.get(tileId).records.push({ lat, lon, name: asciiName(c.name) });
      coordinates.push([MPK.pyRound(lat * 1e6), MPK.pyRound(lon * 1e6)]);
    }
    if (!seen.size) throw new Error('No ALPR cameras in this area.');

    const files = [];
    const healthRecords = [];
    let total = 0;
    const sorted = [...tiles.values()].sort((a, b) => (a.key[0] - b.key[0]) || (a.key[1] - b.key[1]));
    for (const tile of sorted) {
      const data = new Uint8Array(MAGIC.length + RECORD_BYTES * tile.records.length);
      data.set(enc.encode(MAGIC), 0);
      const view = new DataView(data.buffer);
      tile.records.forEach((r, i) => {
        const o = MAGIC.length + i * RECORD_BYTES;
        view.setFloat64(o, r.lat, true);
        view.setFloat64(o + 8, r.lon, true);
        data.set(r.name, o + 16);
      });
      const path = `/cameras/v1/${tile.key[0]}/${tile.key[1]}.bin`;
      files.push({ path: path.slice(1), data });
      healthRecords.push({ path, size: data.length, crc: SdZip.crc32(data) });
      total += tile.records.length;
    }
    if (healthRecords.length > MAX_HEALTH_TILES) throw new Error('Too many camera tiles for the device index');
    // drive_data.py lists tiles by path string (rglob, sorted), not by numeric key.
    healthRecords.sort((a, b) => (a.path < b.path ? -1 : a.path > b.path ? 1 : 0));

    const manifest = { format: MAGIC, grid_degrees: 0.1, records: seen.size, tiles: tiles.size };
    files.push({ path: 'cameras/manifest.json', data: enc.encode(JSON.stringify(manifest, null, 2) + '\n') });
    files.push({ path: 'drive/camera-health.bin', data: healthBytes(healthRecords, total, coordinates) });
    return { files, records: seen.size, tiles: tiles.size };
  }

  // drive_data.py header: magic, source date (0 = unknown), build time, tile count,
  // record count, then the E6 bounding box as signed 32-bit values.
  function healthBytes(records, total, coordinates) {
    // reduce, not Math.min(...list): spreading a long list can exceed the call-stack limit.
    const extent = (axis, pick) => coordinates.reduce((best, p) => pick(best, p[axis]), coordinates[0][axis]);
    const southwest = [extent(0, Math.min), extent(1, Math.min)];
    const northeast = [extent(0, Math.max), extent(1, Math.max)];
    const out = new Uint8Array(HEALTH_HEADER_BYTES + HEALTH_RECORD_BYTES * records.length);
    const view = new DataView(out.buffer);
    out.set(enc.encode(HEALTH_MAGIC), 0);
    view.setUint32(8, 0, true);
    view.setUint32(12, Math.floor(Date.now() / 1000), true);
    view.setUint32(16, records.length, true);
    view.setUint32(20, total, true);
    view.setInt32(24, southwest[0], true);
    view.setInt32(28, southwest[1], true);
    view.setInt32(32, northeast[0], true);
    view.setInt32(36, northeast[1], true);
    records.forEach((r, i) => {
      const o = HEALTH_HEADER_BYTES + i * HEALTH_RECORD_BYTES;
      const path = enc.encode(r.path);
      if (path.length >= 80) throw new Error('Tile path exceeds the device index capacity');
      out.set(path, o);
      view.setUint32(o + 80, r.size, true);
      view.setUint32(o + 84, r.crc, true);
    });
    return out;
  }

  global.AlprCameras = { camerasFromOverpass, buildCameraFiles };
  if (typeof module !== 'undefined' && module.exports) module.exports = global.AlprCameras;
})(typeof window !== 'undefined' ? window : globalThis);
