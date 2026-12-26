#pragma once
// Settings > Maps > Camera data download. Fetches ALPR (automatic licence plate
// reader) cameras mapped in OpenStreetMap for the area around the map position and
// merges them into the camera tiles the alert system already reads.
//
// Steps, one per loop pass so the screen can update between them:
//   Download  Overpass API -> /cameras/download.json (streamed to SD as it arrives)
//   Process   read the file, add new cameras to /cameras/v1/<lat>/<lon>.bin tiles
//   Health    rebuild /drive/camera-health.bin and /cameras/manifest.json
// Existing cameras are never removed; only new positions are added. The request
// carries the rounded search rectangle, nothing that identifies the device.
// Camera data (c) OpenStreetMap contributors, ODbL: https://www.openstreetmap.org/copyright

#include <esp_heap_caps.h>
#include <esp_rom_crc.h>
#include <math.h>
#include <time.h>
#include "NetFetch.h"

namespace CameraSync {
enum class Phase : uint8_t { Idle, Download, Process, Health, Done, Failed };

constexpr const char *kDownloadPath = "/cameras/download.json";
constexpr size_t kMaxDownload = 3UL * 1024 * 1024;
constexpr size_t kMaxCameras = 40000;
constexpr const char *kUserAgent = "Libremaps/2026 github.com/lucianbuilds/Libremaps";
static const char *const kMirrors[] = {"https://overpass-api.de/api/interpreter", "https://overpass.kumi.systems/api/interpreter",
                                       "https://overpass.private.coffee/api/interpreter"};

inline Phase phase = Phase::Idle;
inline char status[96] = "Not downloaded yet";
inline float centerLat = 0, centerLon = 0;
inline uint8_t radiusKm = 25;
inline uint32_t found = 0, added = 0, tilesWritten = 0, totalRecords = 0, totalTiles = 0;

struct Point { double lat, lon; };

inline bool busy() { return phase == Phase::Download || phase == Phase::Process || phase == Phase::Health; }

inline void start(float lat, float lon, uint8_t km) {
  centerLat = lat;
  centerLon = lon;
  radiusKm = km;
  found = added = tilesWritten = 0;
  phase = Phase::Download;
  snprintf(status, sizeof(status), "Downloading cameras...");
}

inline void buildUrl(char *url, size_t size, const char *mirror) {
  const double dLat = radiusKm / 111.0;
  const double dLon = radiusKm / (111.0 * fmax(0.2, cos(centerLat * 0.017453292519943295)));
  const double s = centerLat - dLat, n = centerLat + dLat, w = centerLon - dLon, e = centerLon + dLon;
  // Percent-encoded: [out:json][timeout:60]; (node|way)["surveillance:type"="ALPR"](s,w,n,e); out skel center;
  snprintf(url, size,
           "%s?data=%%5Bout%%3Ajson%%5D%%5Btimeout%%3A60%%5D%%3B%%28node%%5B%%22surveillance%%3Atype%%22%%3D%%22ALPR%%22%%5D"
           "%%28%.3f%%2C%.3f%%2C%.3f%%2C%.3f%%29%%3Bway%%5B%%22surveillance%%3Atype%%22%%3D%%22ALPR%%22%%5D"
           "%%28%.3f%%2C%.3f%%2C%.3f%%2C%.3f%%29%%3B%%29%%3Bout%%20skel%%20center%%3B",
           mirror, s, w, n, e, s, w, n, e);
}

inline int tileKeyLat(double lat) { return (int)fmin(899.0, floor(lat * 10)); }
inline int tileKeyLon(double lon) { return (int)floor((lon >= 180 ? -180.0 : lon) * 10); }

inline int compareTiles(const void *a, const void *b) {
  const Point *p = (const Point *)a, *q = (const Point *)b;
  const int la = tileKeyLat(p->lat), lb = tileKeyLat(q->lat);
  if (la != lb) return la < lb ? -1 : 1;
  const int oa = tileKeyLon(p->lon), ob = tileKeyLon(q->lon);
  return oa == ob ? 0 : oa < ob ? -1 : 1;
}

inline void ensureDirs(int latTile) {
  NetFetch::ensureDirectory("/cameras");
  NetFetch::ensureDirectory("/cameras/v1");
  char dir[40];
  snprintf(dir, sizeof(dir), "/cameras/v1/%d", latTile);
  NetFetch::ensureDirectory(dir);
}

// Adds the points of one tile to its file. Returns how many were new, or -1 on error.
inline int mergeTile(const Point *pts, size_t count, int latTile, int lonTile) {
  char path[56], temp[64];
  snprintf(path, sizeof(path), "/cameras/v1/%d/%d.bin", latTile, lonTile);
  snprintf(temp, sizeof(temp), "%s.tmp", path);
  size_t existing = 0;
  uint8_t *buf = nullptr;
  size_t cap = 8 + (count + 64) * 48;
  File old;
  if (SD.exists(path)) {
    old = SD.open(path, FILE_READ);
    if (!old || old.size() < 8 || (old.size() - 8) % 48) return -1;
    existing = (old.size() - 8) / 48;
    cap = 8 + (existing + count) * 48;
  }
  buf = (uint8_t *)heap_caps_malloc(cap, MALLOC_CAP_SPIRAM);
  if (!buf) {
    if (old) old.close();
    return -1;
  }
  memcpy(buf, "FLCAM001", 8);
  size_t records = 0;
  if (old) {
    uint8_t magic[8];
    if (old.read(magic, 8) != 8 || memcmp(magic, "FLCAM001", 8) || old.read(buf + 8, existing * 48) != int(existing * 48)) {
      old.close();
      free(buf);
      return -1;
    }
    old.close();
    records = existing;
  }
  int fresh = 0;
  for (size_t i = 0; i < count; ++i) {
    bool duplicate = false;
    for (size_t k = 0; k < records && !duplicate; ++k) {
      double lat, lon;
      memcpy(&lat, buf + 8 + k * 48, 8);
      memcpy(&lon, buf + 16 + k * 48, 8);
      duplicate = fabs(lat - pts[i].lat) < 0.00003 && fabs(lon - pts[i].lon) < 0.00003;
    }
    if (duplicate) continue;
    uint8_t *rec = buf + 8 + records * 48;
    memset(rec, 0, 48);
    memcpy(rec, &pts[i].lat, 8);
    memcpy(rec + 8, &pts[i].lon, 8);
    memcpy(rec + 16, "ALPR camera", 11);
    ++records;
    ++fresh;
  }
  if (fresh == 0) {
    free(buf);
    return 0;
  }
  ensureDirs(latTile);
  SD.remove(temp);
  File out = SD.open(temp, FILE_WRITE);
  if (!out) {
    free(buf);
    return -1;
  }
  const size_t size = 8 + records * 48;
  const bool ok = out.write(buf, size) == size;
  out.close();
  free(buf);
  if (!ok) {
    SD.remove(temp);
    return -1;
  }
  SD.remove(path);
  if (!SD.rename(temp, path)) return -1;
  return fresh;
}

inline bool processFile() {
  File f = SD.open(kDownloadPath, FILE_READ);
  if (!f) return false;
  const size_t n = f.size();
  char *text = (char *)heap_caps_malloc(n + 1, MALLOC_CAP_SPIRAM);
  Point *pts = (Point *)heap_caps_malloc(kMaxCameras * sizeof(Point), MALLOC_CAP_SPIRAM);
  if (!text || !pts) {
    if (f) f.close();
    free(text);
    free(pts);
    snprintf(status, sizeof(status), "Not enough memory");
    return false;
  }
  size_t got = 0;
  while (got < n) {
    const int r = f.read((uint8_t *)text + got, min<size_t>(8192, n - got));
    if (r <= 0) break;
    got += size_t(r);
  }
  f.close();
  text[got] = 0;
  size_t count = 0;
  const char *p = text;
  while (count < kMaxCameras && (p = strstr(p, "\"lat\":"))) {
    char *end = nullptr;
    const double lat = strtod(p + 6, &end);
    const char *q = strstr(end, "\"lon\":");
    if (!q || q - end > 40) { p = end; continue; }
    const double lon = strtod(q + 6, &end);
    p = end;
    if (lat >= -90 && lat <= 90 && lon >= -180 && lon <= 180 && isfinite(lat) && isfinite(lon)) pts[count++] = Point{lat, lon};
  }
  free(text);
  found = count;
  if (!count) {
    free(pts);
    return true;  // nothing mapped in this area is a valid result
  }
  qsort(pts, count, sizeof(Point), compareTiles);
  bool ok = true;
  for (size_t i = 0; i < count && ok;) {
    size_t j = i;
    const int la = tileKeyLat(pts[i].lat), lo = tileKeyLon(pts[i].lon);
    while (j < count && tileKeyLat(pts[j].lat) == la && tileKeyLon(pts[j].lon) == lo) ++j;
    const int fresh = mergeTile(pts + i, j - i, la, lo);
    if (fresh < 0) ok = false;
    else if (fresh > 0) {
      added += fresh;
      ++tilesWritten;
    }
    i = j;
    delay(1);
  }
  free(pts);
  return ok;
}

// Rebuilds the integrity index the Driving > camera data check reads, and the manifest.
inline bool rebuildIndex(const char *const *roots, size_t rootCount) {
  struct Entry { char path[80]; uint32_t length, crc; };
  const size_t maxEntries = 10000;
  Entry *entries = (Entry *)heap_caps_malloc(maxEntries * sizeof(Entry), MALLOC_CAP_SPIRAM);
  if (!entries) return false;
  size_t n = 0;
  uint64_t records = 0;
  int32_t swLat = INT32_MAX, swLon = INT32_MAX, neLat = INT32_MIN, neLon = INT32_MIN;
  bool ok = true;
  uint8_t chunk[512];
  for (size_t r = 0; r < rootCount && ok; ++r) {
    if (!SD.exists(roots[r])) continue;
    File root = SD.open(roots[r]);
    for (File d = root.openNextFile(); d && ok; d = root.openNextFile()) {
      if (!d.isDirectory()) continue;
      char dirPath[72];
      snprintf(dirPath, sizeof(dirPath), "%s/%s", roots[r], d.name());
      File dir = SD.open(dirPath);
      for (File f = dir.openNextFile(); f && ok; f = dir.openNextFile()) {
        if (f.isDirectory()) continue;
        char path[80];
        snprintf(path, sizeof(path), "%s/%s", dirPath, f.name());
        const size_t length = f.size();
        if (n >= maxEntries || length < 8 || (length - 8) % 48 || strlen(path) >= 80) { ok = false; break; }
        uint32_t crc = 0;
        size_t done = 0;
        bool first = true;
        while (done < length) {
          const int got = f.read(chunk, min<size_t>(sizeof(chunk), length - done));
          if (got <= 0) { ok = false; break; }
          if (first) {
            first = false;
            if (got < 8 || memcmp(chunk, "FLCAM001", 8)) { ok = false; break; }
          }
          crc = esp_rom_crc32_le(crc, chunk, got);
          done += size_t(got);
        }
        if (!ok) break;
        // Coordinates for the bounding box: read the records again, tile by tile.
        File again = SD.open(path, FILE_READ);
        again.seek(8);
        uint8_t rec[48];
        while (again.read(rec, 48) == 48) {
          double lat, lon;
          memcpy(&lat, rec, 8);
          memcpy(&lon, rec + 8, 8);
          const int32_t la = (int32_t)lround(lat * 1e6), lo = (int32_t)lround((lon >= 180 ? -180.0 : lon) * 1e6);
          if (la < swLat) swLat = la;
          if (lo < swLon) swLon = lo;
          if (la > neLat) neLat = la;
          if (lo > neLon) neLon = lo;
        }
        again.close();
        snprintf(entries[n].path, sizeof(entries[n].path), "%s", path);
        entries[n].length = uint32_t(length);
        entries[n].crc = crc;
        records += (length - 8) / 48;
        ++n;
      }
    }
  }
  if (ok) {
    if (!n) swLat = swLon = neLat = neLon = 0;
    SD.remove("/drive/camera-health.bin.tmp");
    NetFetch::ensureDirectory("/drive");
    File out = SD.open("/drive/camera-health.bin.tmp", FILE_WRITE);
    if (!out) ok = false;
    else {
      uint8_t header[40] = {0};
      memcpy(header, "FMDATA01", 8);
      const uint32_t source = 0, generated = uint32_t(time(nullptr)), files = uint32_t(n), recs = uint32_t(records);
      memcpy(header + 8, &source, 4);
      memcpy(header + 12, &generated, 4);
      memcpy(header + 16, &files, 4);
      memcpy(header + 20, &recs, 4);
      memcpy(header + 24, &swLat, 4);
      memcpy(header + 28, &swLon, 4);
      memcpy(header + 32, &neLat, 4);
      memcpy(header + 36, &neLon, 4);
      ok = out.write(header, 40) == 40;
      for (size_t i = 0; i < n && ok; ++i) {
        uint8_t rec[88] = {0};
        memcpy(rec, entries[i].path, strlen(entries[i].path) + 1);
        memcpy(rec + 80, &entries[i].length, 4);
        memcpy(rec + 84, &entries[i].crc, 4);
        ok = out.write(rec, 88) == 88;
      }
      out.close();
      if (ok) {
        SD.remove("/drive/camera-health.bin");
        ok = SD.rename("/drive/camera-health.bin.tmp", "/drive/camera-health.bin");
      }
    }
    if (ok) {
      SD.remove("/cameras/manifest.json");
      File m = SD.open("/cameras/manifest.json", FILE_WRITE);
      if (m) {
        m.printf("{\n  \"format\": \"FLCAM001\",\n  \"grid_degrees\": 0.1,\n  \"records\": %lu,\n  \"tiles\": %lu\n}\n", (unsigned long)records, (unsigned long)n);
        m.close();
      }
    }
  }
  free(entries);
  totalRecords = uint32_t(records);
  totalTiles = uint32_t(n);
  return ok;
}

// Camera counts from the manifest, for the settings page.
inline void readManifest(bool sdReady) {
  totalRecords = totalTiles = 0;
  if (!sdReady || !SD.exists("/cameras/manifest.json")) return;
  File m = SD.open("/cameras/manifest.json", FILE_READ);
  if (!m) return;
  char text[160] = {0};
  m.read((uint8_t *)text, sizeof(text) - 1);
  m.close();
  const char *r = strstr(text, "\"records\":");
  const char *t = strstr(text, "\"tiles\":");
  if (r) totalRecords = (uint32_t)atol(r + 10);
  if (t) totalTiles = (uint32_t)atol(t + 8);
}

// One step per call. Returns true when the screen should be redrawn.
inline bool poll(bool sdReady) {
  switch (phase) {
    case Phase::Download: {
      if (!WifiLink::connected()) {
        phase = Phase::Failed;
        snprintf(status, sizeof(status), "Join a Wi-Fi network first");
        return true;
      }
      NetFetch::Outcome out;
      char url[640];
      for (uint8_t attempt = 0; attempt < 3; ++attempt) {
        buildUrl(url, sizeof(url), kMirrors[attempt % 3]);
        out = NetFetch::download(url, kDownloadPath, kMaxDownload, sdReady, kUserAgent, 50000);  // Overpass queues queries before answering
        if (out.result == NetFetch::Result::Ok || out.result == NetFetch::Result::NoSd || out.result == NetFetch::Result::NoWifi) break;
        delay(attempt == 0 ? 1500 : 4000);  // public Overpass servers are often busy
      }
      if (out.result != NetFetch::Result::Ok) {
        phase = Phase::Failed;
        snprintf(status, sizeof(status), "Download failed: %s (code %d)", NetFetch::resultText(out.result), out.code);
        return true;
      }
      phase = Phase::Process;
      snprintf(status, sizeof(status), "Downloaded; adding cameras...");
      return true;
    }
    case Phase::Process: {
      if (!processFile()) {
        phase = Phase::Failed;
        if (strncmp(status, "Not enough", 10)) snprintf(status, sizeof(status), "Could not write camera tiles to SD");
        return true;
      }
      phase = Phase::Health;
      snprintf(status, sizeof(status), "Found %lu, new %lu; updating index...", (unsigned long)found, (unsigned long)added);
      return true;
    }
    case Phase::Health: {
      static const char *const roots[] = {"/cameras/v1", "/speed-cameras/v1"};
      const bool ok = rebuildIndex(roots, 2);
      SD.remove(kDownloadPath);
      phase = ok ? Phase::Done : Phase::Failed;
      if (ok) snprintf(status, sizeof(status), "Done: %lu cameras found, %lu new. %lu stored.", (unsigned long)found, (unsigned long)added, (unsigned long)totalRecords);
      else snprintf(status, sizeof(status), "Cameras added, but the health index failed");
      return true;
    }
    default: return false;
  }
}
}  // namespace CameraSync
