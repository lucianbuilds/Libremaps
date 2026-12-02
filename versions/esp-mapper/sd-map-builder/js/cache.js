/*
 * Saved Overpass responses in IndexedDB, so a build that fails part-way can resume
 * without downloading the same data again. Responses are kept for 7 days.
 * Every call rejects when IndexedDB is unavailable; callers show that state.
 */
(function (global) {
  'use strict';

  const DB_NAME = 'sdmb-cache';
  const STORE = 'overpass';
  const MAX_AGE_MS = 7 * 24 * 3600 * 1000;
  let dbPromise = null;

  function open() {
    if (!dbPromise) {
      dbPromise = new Promise((resolve, reject) => {
        if (!global.indexedDB) { reject(new Error('IndexedDB is not available in this browser')); return; }
        const request = global.indexedDB.open(DB_NAME, 1);
        request.onupgradeneeded = () => request.result.createObjectStore(STORE);
        request.onsuccess = () => resolve(request.result);
        request.onerror = () => { dbPromise = null; reject(request.error); };
      });
    }
    return dbPromise;
  }

  // Runs one request inside a transaction and resolves with its result.
  async function run(mode, action) {
    const db = await open();
    return new Promise((resolve, reject) => {
      const transaction = db.transaction(STORE, mode);
      const request = action(transaction.objectStore(STORE));
      transaction.oncomplete = () => resolve(request.result);
      transaction.onerror = () => reject(transaction.error);
      transaction.onabort = () => reject(transaction.error || new Error('Cache transaction aborted'));
    });
  }

  // Keys are hashes, so long queries and endpoints do not become key strings.
  async function keyFor(server, query) {
    const bytes = new TextEncoder().encode(server + '\n' + query);
    const digest = new Uint8Array(await global.crypto.subtle.digest('SHA-256', bytes));
    return [...digest].map((b) => b.toString(16).padStart(2, '0')).join('');
  }

  // Returns { at, bytes, json } or null when missing or older than 7 days.
  async function get(key) {
    const entry = await run('readonly', (store) => store.get(key));
    if (!entry) return null;
    if (Date.now() - entry.at > MAX_AGE_MS) {
      await run('readwrite', (store) => store.delete(key));
      return null;
    }
    return entry;
  }

  function put(key, json, bytes) {
    return run('readwrite', (store) => store.put({ at: Date.now(), bytes, json }, key));
  }

  async function stats() {
    const entries = await run('readonly', (store) => store.getAll());
    return { count: entries.length, bytes: entries.reduce((sum, e) => sum + (e.bytes || 0), 0) };
  }

  function clear() {
    return run('readwrite', (store) => store.clear());
  }

  global.OverpassCache = { keyFor, get, put, stats, clear };
  if (typeof module !== 'undefined' && module.exports) module.exports = global.OverpassCache;
})(typeof window !== 'undefined' ? window : globalThis);
