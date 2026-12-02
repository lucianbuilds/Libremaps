/*
 * Search shard builder: a browser port of tools/build_search_tiles.py.
 * Turns places.csv text into the FMSEAR02 spatial.idx directory and spatial.csv data
 * that the FlockMapper firmware reads for nearest-first search. Requires js/zip.js
 * (for CRC-32). Byte layout must match the Python builder exactly.
 */
(function (global) {
  'use strict';

  const TYPES = {
    major_road: 1, road: 2, trail: 3, river: 4, water: 5, park: 6, contour: 7,
    boundary: 8, mountain: 9, summit: 10, railway: 11, building: 12, poi: 13, hazard: 14
  };
  const MAGIC = 'FMSEAR02';
  const MAX_SHARDS = 32768;
  const enc = new TextEncoder();
  const crc32 = global.SdZip.crc32;

  function buildSpatialShards(placesText) {
    const raw = enc.encode(placesText);
    const buckets = new Map();
    const lines = placesText.replace(/^﻿/, '').split(/\r?\n/);
    for (const line of lines) {
      if (!line || line.startsWith('#')) continue;
      const row = line.split(',');
      if ((row.length !== 4 && row.length !== 5) || !row[0] || !row[1]) {
        throw new Error('Each search record needs name,type,latitudeE6,longitudeE6[,keywords]');
      }
      const lat = Number(row[2]), lon0 = Number(row[3]);
      if (!Number.isInteger(lat) || !Number.isInteger(lon0)) throw new Error('Invalid indexed coordinate');
      if (lat < -90000000 || lat > 90000000 || lon0 < -180000000 || lon0 > 180000000) {
        throw new Error('Invalid indexed coordinate');
      }
      const lon = lon0 === 180000000 ? -180000000 : lon0;
      row[3] = String(lon);
      const encoded = enc.encode(row.join(',') + '\n');
      if (encoded.length > 255) throw new Error('Search record exceeds device line limit');
      const typeName = row[1].toLowerCase();
      const kind = Object.prototype.hasOwnProperty.call(TYPES, typeName) ? TYPES[typeName] : 13;
      const key = [Math.min(8999, Math.floor(lat / 10000)), Math.floor(lon / 10000), kind];
      const id = key.join(',');
      if (!buckets.has(id)) buckets.set(id, { key, rows: [] });
      buckets.get(id).rows.push(encoded);
    }
    if (buckets.size > MAX_SHARDS) {
      throw new Error('Search data exceeds 32768 geographic/category shards; use a smaller area');
    }

    const sorted = [...buckets.values()].sort((a, b) =>
      (a.key[0] - b.key[0]) || (a.key[1] - b.key[1]) || (a.key[2] - b.key[2]));

    const bodies = sorted.map((b) => concat(b.rows));
    const dataLength = bodies.reduce((s, body) => s + body.length, 0);
    const data = new Uint8Array(dataLength);
    const directory = new Uint8Array(24 * sorted.length);
    const dv = new DataView(directory.buffer);
    let dataOffset = 0, count = 0;
    sorted.forEach((bucket, i) => {
      const body = bodies[i];
      data.set(body, dataOffset);
      const o = i * 24;
      dv.setInt16(o, bucket.key[0], true);
      dv.setInt16(o + 2, bucket.key[1], true);
      dv.setUint8(o + 4, bucket.key[2]);
      // bytes o+5..o+7 are padding (zero)
      dv.setUint32(o + 8, dataOffset, true);
      dv.setUint32(o + 12, body.length, true);
      dv.setUint32(o + 16, crc32(body), true);
      dv.setUint32(o + 20, bucket.rows.length, true);
      dataOffset += body.length;
      count += bucket.rows.length;
    });

    const header = new Uint8Array(28);
    const hv = new DataView(header.buffer);
    header.set(enc.encode(MAGIC), 0);
    hv.setUint32(8, raw.length, true);
    hv.setUint32(12, crc32(raw), true);
    hv.setUint32(16, data.length, true);
    hv.setUint32(20, sorted.length, true);
    hv.setUint32(24, count, true);

    const index = concat([header, directory]);
    return { index, data, shards: sorted.length, records: count };
  }

  function concat(parts) {
    const total = parts.reduce((s, p) => s + p.length, 0);
    const out = new Uint8Array(total);
    let o = 0;
    for (const p of parts) { out.set(p, o); o += p.length; }
    return out;
  }

  global.SearchShards = { buildSpatialShards };
  if (typeof module !== 'undefined' && module.exports) module.exports = global.SearchShards;
})(typeof window !== 'undefined' ? window : globalThis);
