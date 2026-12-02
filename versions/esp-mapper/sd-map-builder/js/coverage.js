/*
 * Coverage helpers: reads a maps/index.csv (tile bounds in E6 units) and measures how
 * much of a circle the tiles cover. The firmware loads tiles from this index, so a
 * gap here is a gap on the device.
 */
(function (global) {
  'use strict';

  // Returns [{ name, minLat, minLon, maxLat, maxLon }] in degrees.
  function parseIndex(text) {
    const tiles = [];
    for (const line of text.split(/\r?\n/)) {
      if (!line || line.startsWith('#')) continue;
      const fields = line.split(',');
      if (fields.length < 5) throw new Error('index.csv rows need a filename and four E6 bounds');
      const bounds = fields.slice(1, 5).map(Number);
      if (!bounds.every(Number.isFinite)) throw new Error('index.csv has a non-numeric bound in: ' + fields[0]);
      tiles.push({
        name: fields[0],
        minLat: bounds[0] / 1e6, minLon: bounds[1] / 1e6,
        maxLat: bounds[2] / 1e6, maxLon: bounds[3] / 1e6
      });
    }
    return tiles;
  }

  // Degrees of latitude and longitude that span a radius in km at this latitude.
  function circleExtent(lat, radiusKm) {
    return {
      dLat: radiusKm / 111.32,
      dLon: radiusKm / (111.32 * Math.cos(lat * Math.PI / 180))
    };
  }

  // Tiles whose bounds overlap the circle's bounding box.
  function tilesTouching(tiles, lat, lon, radiusKm) {
    const { dLat, dLon } = circleExtent(lat, radiusKm);
    return tiles.filter((t) => t.minLat <= lat + dLat && t.maxLat >= lat - dLat &&
      t.minLon <= lon + dLon && t.maxLon >= lon - dLon);
  }

  // Samples a grid inside the circle; a sample is covered when some tile contains it.
  // Grid cell centres avoid the edges, so the result is an estimate, not an exact area.
  function circleCoverage(tiles, lat, lon, radiusKm, grid = 41) {
    const { dLat, dLon } = circleExtent(lat, radiusKm);
    let total = 0, covered = 0;
    for (let i = 0; i < grid; i++) {
      for (let j = 0; j < grid; j++) {
        const u = -1 + 2 * (i + 0.5) / grid;
        const v = -1 + 2 * (j + 0.5) / grid;
        if (u * u + v * v > 1) continue;
        const pLat = lat + u * dLat, pLon = lon + v * dLon;
        total++;
        if (tiles.some((t) => pLat >= t.minLat && pLat < t.maxLat && pLon >= t.minLon && pLon < t.maxLon)) covered++;
      }
    }
    return { total, covered, percent: total ? Math.round(100 * covered / total) : 0 };
  }

  global.Coverage = { parseIndex, tilesTouching, circleCoverage };
  if (typeof module !== 'undefined' && module.exports) module.exports = global.Coverage;
})(typeof window !== 'undefined' ? window : globalThis);
