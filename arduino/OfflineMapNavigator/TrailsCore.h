#pragma once
// Trails: the data side. No drawing here (see TrailsUI.h).
//
// What lives where on the SD card:
//   /trails/index.csv    one line per saved trail:
//                        id,activity,favorite,meters,lat,lon,minLat,minLon,maxLat,maxLon,source,name
//   /trails/t<id>.csv    the trail itself, one "lat_e6,lon_e6" line per point (at most kPts points)
// Trails from OpenStreetMap are not stored separately: they are already inside the map packs
// (maps/*.mpk, the "Trails" layer of the SD Map Builder). The Trails app reads the named trails near
// you out of those packs and lets you save a copy into /trails/.
// Old hikes archived by "New hike" (/tracks/hike_*.csv) are imported once, the originals are kept.
//
// Included from OfflineMapNavigator.cpp before WorkoutUI.h (a workout can follow a trail and can
// look for a trail near you) and after the globals it uses (sdReady, lastGpsPoint, gpsHasFix, maps).

#include "Busy.h"

namespace trails {

constexpr uint8_t kMax = 40;       // saved trails
constexpr uint8_t kOsmMax = 40;    // nearby OpenStreetMap trails listed at once
constexpr uint8_t kFolders = 8;    // folders the user can make
constexpr uint8_t kRoads = 255;    // the built-in "Roads" folder (never stored as a Folder)
constexpr uint8_t kOsmPts = 48;    // points kept per OpenStreetMap trail
constexpr uint16_t kPts = 500;     // points kept per saved trail
constexpr uint16_t kRecPts = 4000; // points held while recording
constexpr float kNearbyMeters = 10000.0f;

enum Activity : uint8_t { Hike, Bike, Ski, Row, kActivities };
const char *activityName(uint8_t a) {
  static const char *n[] = {"Hike", "Bike", "Ski", "Row"};
  return n[a < kActivities ? a : 0];
}
// Workout app type numbers: hike 2, bike 3, row 5, ski 11.
uint8_t workoutType(uint8_t a) { static const uint8_t t[] = {2, 3, 11, 5}; return t[a < kActivities ? a : 0]; }
int8_t activityOfType(uint8_t type) { return type == 2 ? Hike : type == 3 ? Bike : type == 11 ? Ski : type == 5 ? Row : -1; }

struct Trail {
  uint32_t id;
  char name[30];
  uint8_t act;
  bool fav, osm, road;  // road: a map trail whose name looks like a street
  uint8_t folder;       // 0 = none, 1..kFolders = a user folder, kRoads = Roads
  int32_t lat, lon, minLat, minLon, maxLat, maxLon;
  uint32_t meters;
  char src[28];
  float away;  // metres from you, recomputed when the list is built; <0 = unknown
};
// A trail loaded as a line of points, for drawing and following.
struct Line {
  GeoPoint *pts;
  uint16_t n;
  uint32_t id;
  uint8_t act;
  uint32_t meters;
  char name[30];
};
struct Folder {
  uint8_t id;  // 1..kFolders, 0 = unused
  bool fav;
  char name[24];
};
struct Pool {
  Folder folders[kFolders];
  Trail saved[kMax];
  Trail osm[kOsmMax];
  GeoPoint osmPts[kOsmMax][kOsmPts];
  uint8_t osmN[kOsmMax];
  GeoPoint viewPts[kPts];
  GeoPoint followPts[kPts];
  GeoPoint scratch[kPts];
  GeoPoint rec[kRecPts];
};
Pool *P = nullptr;
uint8_t savedCount = 0, osmCount = 0;
bool roadsOpen = false;              // the Roads folder is expanded in the list
bool folderOpen[kFolders + 1] = {};  // user folders expanded in the list
bool indexLoaded = false;
Line viewLine{}, followLine{};

bool init() {
  if (P) return true;
  P = (Pool *)ps_malloc(sizeof(Pool));
  if (!P) P = (Pool *)malloc(sizeof(Pool));
  if (!P) return false;
  memset(P, 0, sizeof(Pool));
  viewLine.pts = P->viewPts;
  followLine.pts = P->followPts;
  return true;
}

// ---- colours shared with the Workout trail view ---------------------------------------------
uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) { return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3); }

// ---- telling streets from trails -------------------------------------------------------------
// The map pack's Trails layer also holds sidewalks and service tracks that carry a street name.
// A name counts as a road when it has a street word ("Main Street", "Oak Rd") and no trail word.
bool isRoadName(const char *name) {
  static const char *const kRoad[] = {"street", "st", "road", "rd", "avenue", "ave", "av", "drive", "dr", "lane", "ln", "court", "ct",
                                      "boulevard", "blvd", "way", "place", "pl", "highway", "hwy", "parkway", "pkwy", "circle", "cir",
                                      "terrace", "ter", "freeway", "expressway", "turnpike", "alley", "plaza", "interstate", "route", "rte"};
  static const char *const kTrail[] = {"trail", "path", "greenway", "track", "hike", "hiking", "footpath", "bikeway"};
  bool road = (name[0] == 'I' || name[0] == 'i') && name[1] == '-' && isdigit((unsigned char)name[2]);  // I-95
  char w[16];
  uint8_t k = 0;
  for (size_t i = 0;; ++i) {
    const char c = name[i];
    if (isalnum((unsigned char)c) && k + 1 < sizeof(w)) { w[k++] = c; continue; }
    if (k) {
      w[k] = 0;
      for (const char *t : kTrail) if (!strcasecmp(w, t)) return false;
      for (const char *r : kRoad) if (!strcasecmp(w, r)) road = true;
      k = 0;
    }
    if (!c) break;
  }
  return road;
}
// The folder a trail is shown in: 0 = none.
uint8_t folderOf(const Trail &t) { return t.osm ? (t.road ? kRoads : 0) : t.folder; }

// ---- geometry ----------------------------------------------------------------------------
float meters(int32_t lat0, int32_t lon0, int32_t lat1, int32_t lon1) {
  const float my = 0.11132f, mx = 0.11132f * cosf((lat0 + lat1) * 0.5e-6f * 0.017453293f);
  const float dy = (lat1 - lat0) * my, dx = (lon1 - lon0) * mx;
  return sqrtf(dx * dx + dy * dy) * 1.0f;
}
// Distance from p to the segment a-b, in metres (flat approximation, fine at trail scale).
float segMeters(const GeoPoint &p, const GeoPoint &a, const GeoPoint &b) {
  const float mx = 0.11132f * cosf(p.latE6 * 1e-6f * 0.017453293f), my = 0.11132f;
  const float ax = (a.lonE6 - p.lonE6) * mx, ay = (a.latE6 - p.latE6) * my;
  const float bx = (b.lonE6 - p.lonE6) * mx, by = (b.latE6 - p.latE6) * my;
  const float dx = bx - ax, dy = by - ay, l2 = dx * dx + dy * dy;
  float t = l2 > 0 ? -(ax * dx + ay * dy) / l2 : 0;
  t = t < 0 ? 0 : (t > 1 ? 1 : t);
  const float ex = ax + t * dx, ey = ay + t * dy;
  return sqrtf(ex * ex + ey * ey);
}

// Keeps a point list at most `cap` long by dropping points closer than `spacing` metres; when it is
// full every second point goes and the spacing doubles, so a long trail still fits.
struct Thinner {
  GeoPoint *pts;
  uint16_t cap, n;
  float spacing, total;  // total = metres of the path as received
  GeoPoint last;
  bool haveLast;
  void begin(GeoPoint *buf, uint16_t capacity, float space) { pts = buf; cap = capacity; n = 0; spacing = space; total = 0; haveLast = false; }
  void add(int32_t lat, int32_t lon) {
    if (haveLast) total += meters(last.latE6, last.lonE6, lat, lon);
    last = GeoPoint{lat, lon};
    haveLast = true;
    if (n && meters(pts[n - 1].latE6, pts[n - 1].lonE6, lat, lon) < spacing) return;
    if (n >= cap) {
      uint16_t k = 0;
      for (uint16_t i = 0; i < n; i += 2) pts[k++] = pts[i];
      n = k;
      spacing *= 2;
      if (n && meters(pts[n - 1].latE6, pts[n - 1].lonE6, lat, lon) < spacing) return;
    }
    pts[n++] = GeoPoint{lat, lon};
  }
  // The final point is always kept, so the trail ends where it ended.
  void finish() {
    if (!haveLast || !n) return;
    if (pts[n - 1].latE6 != last.latE6 || pts[n - 1].lonE6 != last.lonE6) {
      if (n >= cap) --n;
      pts[n++] = last;
    }
  }
};

// ---- files --------------------------------------------------------------------------------
const char *kDir = "/trails";
const char *kIndex = "/trails/index.csv";
void pointsPath(uint32_t id, char *out, size_t n) { snprintf(out, n, "/trails/t%lu.csv", (unsigned long)id); }
bool ensureDir() { return sdReady && (SD.exists(kDir) || SD.mkdir(kDir)); }

// Reads one line (without the newline) from a file with a small buffer. Returns false at the end.
struct LineReader {
  File &f;
  uint8_t buf[256];
  size_t len = 0, pos = 0;
  explicit LineReader(File &file) : f(file) {}
  bool next(char *out, size_t cap) {
    size_t o = 0;
    for (;;) {
      if (pos >= len) {
        len = f.read(buf, sizeof(buf));
        pos = 0;
        if (len == 0 || len == (size_t)-1) { len = 0; out[o] = 0; return o > 0; }
      }
      const char c = (char)buf[pos++];
      if (c == '\n') { out[o] = 0; return true; }
      if (c != '\r' && o + 1 < cap) out[o++] = c;
    }
  }
};

void parseIndexLine(char *line) {
  if (savedCount >= kMax) return;
  Trail t{};
  unsigned long id = 0, meter = 0;
  int act = 0, fav = 0, used = 0;
  long lat, lon, a, b, c, d;
  if (sscanf(line, "%lu,%d,%d,%lu,%ld,%ld,%ld,%ld,%ld,%ld,%n", &id, &act, &fav, &meter, &lat, &lon, &a, &b, &c, &d, &used) < 10 || used <= 0) return;
  t.id = id; t.act = (uint8_t)(act < kActivities ? act : 0); t.fav = (fav & 1) != 0; t.folder = (uint8_t)(fav >> 1); t.meters = meter;
  t.lat = lat; t.lon = lon; t.minLat = a; t.minLon = b; t.maxLat = c; t.maxLon = d;
  const char *rest = line + used;
  const char *comma = strchr(rest, ',');
  if (!comma) return;
  const size_t sl = min((size_t)(comma - rest), sizeof(t.src) - 1);
  memcpy(t.src, rest, sl); t.src[sl] = 0;
  snprintf(t.name, sizeof(t.name), "%s", comma + 1);
  t.away = -1;
  P->saved[savedCount++] = t;
}
bool saveIndex();
const char *error = "";
const char *kFolderFile = "/trails/folders.csv";  // id,favorite,name
void loadFolders() {
  memset(P->folders, 0, sizeof(P->folders));
  File f = SD.open(kFolderFile, FILE_READ);
  if (!f) return;
  LineReader rd(f);
  char line[48];
  uint8_t n = 0;
  while (n < kFolders && rd.next(line, sizeof(line))) {
    int id = 0, fav = 0, used = 0;
    if (sscanf(line, "%d,%d,%n", &id, &fav, &used) < 2 || used <= 0 || id < 1 || id > kFolders || !line[used]) continue;
    bool dup = false;
    for (uint8_t i = 0; i < n; ++i) if (P->folders[i].id == id) dup = true;
    if (dup) continue;
    P->folders[n].id = (uint8_t)id; P->folders[n].fav = fav != 0;
    snprintf(P->folders[n].name, sizeof(P->folders[n].name), "%s", line + used);
    ++n;
  }
  f.close();
}
bool saveFolders() {
  if (!ensureDir()) return false;
  const char *tmp = "/trails/folders.tmp";
  File f = SD.open(tmp, FILE_WRITE);
  if (!f) return false;
  for (uint8_t i = 0; i < kFolders; ++i)
    if (P->folders[i].id) f.printf("%u,%d,%s\n", P->folders[i].id, P->folders[i].fav ? 1 : 0, P->folders[i].name);
  f.close();
  SD.remove(kFolderFile);
  return SD.rename(tmp, kFolderFile);
}
Folder *folderById(uint8_t id) {
  if (!P || !id || id > kFolders) return nullptr;
  for (uint8_t i = 0; i < kFolders; ++i) if (P->folders[i].id == id) return &P->folders[i];
  return nullptr;
}
void loadIndex() {
  if (!init()) return;
  savedCount = 0;
  indexLoaded = true;
  if (!sdReady) return;
  loadFolders();
  File f = SD.open(kIndex, FILE_READ);
  if (!f) return;
  LineReader rd(f);
  char line[160];
  while (rd.next(line, sizeof(line))) parseIndexLine(line);
  f.close();
  for (uint8_t i = 0; i < savedCount; ++i) {  // a trail in a folder that no longer exists goes back to the main list
    Trail &t = P->saved[i];
    if (t.folder != kRoads && t.folder && !folderById(t.folder)) t.folder = 0;
  }
}
// New folder. Returns its id, or 0 (see `error`).
uint8_t addFolder(const char *name) {
  error = "";
  if (!init() || !sdReady) { error = "SD card required"; return 0; }
  if (!indexLoaded) loadIndex();
  for (uint8_t id = 1; id <= kFolders; ++id) {
    if (folderById(id)) continue;
    for (uint8_t i = 0; i < kFolders; ++i)
      if (!P->folders[i].id) {
        P->folders[i].id = id; P->folders[i].fav = false;
        snprintf(P->folders[i].name, sizeof(P->folders[i].name), "%s", name && name[0] ? name : "Folder");
        if (!saveFolders()) { P->folders[i].id = 0; error = "Cannot write the folder list"; return 0; }
        return id;
      }
  }
  error = "Folder limit reached (8)";
  return 0;
}
// Deletes a folder; its trails go back to the main list.
bool removeFolder(uint8_t id) {
  Folder *f = folderById(id);
  if (!f) return false;
  f->id = 0;
  folderOpen[id] = false;
  bool moved = false;
  for (uint8_t i = 0; i < savedCount; ++i) if (P->saved[i].folder == id) { P->saved[i].folder = 0; moved = true; }
  if (moved) saveIndex();
  return saveFolders();
}
bool saveIndex() {
  if (!ensureDir()) return false;
  const char *tmp = "/trails/index.tmp";
  File f = SD.open(tmp, FILE_WRITE);
  if (!f) return false;
  for (uint8_t i = 0; i < savedCount; ++i) {
    const Trail &t = P->saved[i];
    f.printf("%lu,%u,%d,%lu,%ld,%ld,%ld,%ld,%ld,%ld,%s,%s\n", (unsigned long)t.id, t.act, (t.fav ? 1 : 0) | (t.folder << 1), (unsigned long)t.meters,
             (long)t.lat, (long)t.lon, (long)t.minLat, (long)t.minLon, (long)t.maxLat, (long)t.maxLon, t.src, t.name);
  }
  f.close();
  SD.remove(kIndex);
  return SD.rename(tmp, kIndex);
}
uint32_t nextId() {
  uint32_t m = 0;
  for (uint8_t i = 0; i < savedCount; ++i) m = max(m, P->saved[i].id);
  return m + 1;
}
int indexOfId(uint32_t id) {
  for (uint8_t i = 0; i < savedCount; ++i) if (P->saved[i].id == id) return i;
  return -1;
}

// Saves a path as a new trail. Returns its index in saved[], or -1 (the reason is in `error`).
int saveTrail(const GeoPoint *pts, uint16_t n, const char *name, uint8_t act, const char *src) {
  error = "";
  if (!init() || !sdReady) { error = "SD card required"; return -1; }
  if (!indexLoaded) loadIndex();
  if (savedCount >= kMax) { error = "Trails list is full (40)"; return -1; }
  if (n < 2) { error = "Trail is too short"; return -1; }
  // Thin to the stored size (also computes the length of the original path).
  Thinner th;
  GeoPoint *tmp = P->scratch;  // `pts` may be viewPts or rec, so the result goes somewhere else
  th.begin(tmp, kPts, 10);
  for (uint16_t i = 0; i < n; ++i) th.add(pts[i].latE6, pts[i].lonE6);
  th.finish();
  if (th.n < 2 || th.total < 30) { error = "Trail is too short"; return -1; }
  Trail t{};
  t.id = nextId(); t.act = act < kActivities ? act : 0; t.fav = false; t.osm = false; t.meters = (uint32_t)th.total;
  t.minLat = t.maxLat = tmp[0].latE6; t.minLon = t.maxLon = tmp[0].lonE6;
  for (uint16_t i = 1; i < th.n; ++i) {
    t.minLat = min(t.minLat, tmp[i].latE6); t.maxLat = max(t.maxLat, tmp[i].latE6);
    t.minLon = min(t.minLon, tmp[i].lonE6); t.maxLon = max(t.maxLon, tmp[i].lonE6);
  }
  t.lat = tmp[0].latE6; t.lon = tmp[0].lonE6;
  snprintf(t.name, sizeof(t.name), "%s", name && name[0] ? name : "Trail");
  snprintf(t.src, sizeof(t.src), "%s", src ? src : "");
  t.away = -1;
  if (!ensureDir()) { error = "Cannot create /trails"; return -1; }
  char path[40];
  pointsPath(t.id, path, sizeof(path));
  File f = SD.open(path, FILE_WRITE);
  if (!f) { error = "Cannot write the trail"; return -1; }
  for (uint16_t i = 0; i < th.n; ++i) f.printf("%ld,%ld\n", (long)tmp[i].latE6, (long)tmp[i].lonE6);
  f.close();
  P->saved[savedCount++] = t;
  if (!saveIndex()) { --savedCount; SD.remove(path); error = "Cannot update the trail list"; return -1; }
  return savedCount - 1;
}
bool removeTrail(uint8_t i) {
  if (!P || i >= savedCount) return false;
  char path[40];
  pointsPath(P->saved[i].id, path, sizeof(path));
  SD.remove(path);
  for (uint8_t k = i; k + 1 < savedCount; ++k) P->saved[k] = P->saved[k + 1];
  --savedCount;
  return saveIndex();
}

// ---- loading a trail's points --------------------------------------------------------------
bool loadSaved(uint8_t i, Line &dst) {
  if (!P || i >= savedCount || !sdReady) return false;
  const Trail &t = P->saved[i];
  char path[40];
  pointsPath(t.id, path, sizeof(path));
  File f = SD.open(path, FILE_READ);
  if (!f) return false;
  dst.n = 0; dst.id = t.id; dst.act = t.act; dst.meters = t.meters;
  snprintf(dst.name, sizeof(dst.name), "%s", t.name);
  LineReader rd(f);
  char line[48];
  while (dst.n < kPts && rd.next(line, sizeof(line))) {
    long a, b;
    if (sscanf(line, "%ld,%ld", &a, &b) == 2) dst.pts[dst.n++] = GeoPoint{(int32_t)a, (int32_t)b};
  }
  f.close();
  return dst.n >= 2;
}
bool loadOsm(uint8_t i, Line &dst) {
  if (!P || i >= osmCount) return false;
  const Trail &t = P->osm[i];
  dst.n = P->osmN[i]; dst.id = t.id; dst.act = t.act; dst.meters = t.meters;
  snprintf(dst.name, sizeof(dst.name), "%s", t.name);
  memcpy(dst.pts, P->osmPts[i], dst.n * sizeof(GeoPoint));
  return dst.n >= 2;
}
void clearFollow() { followLine.n = 0; followLine.name[0] = 0; }
bool setFollowSaved(uint8_t i) { return loadSaved(i, followLine); }
bool setFollowOsm(uint8_t i) { return loadOsm(i, followLine); }

// Streams a saved trail from the card and returns the shortest distance from p to it.
float distanceToSaved(uint8_t i, const GeoPoint &p) {
  const Trail &t = P->saved[i];
  char path[40];
  pointsPath(t.id, path, sizeof(path));
  File f = SD.open(path, FILE_READ);
  if (!f) return 1e9f;
  LineReader rd(f);
  char line[48];
  float best = 1e9f;
  GeoPoint prev{};
  bool have = false;
  while (rd.next(line, sizeof(line))) {
    long a, b;
    if (sscanf(line, "%ld,%ld", &a, &b) != 2) continue;
    const GeoPoint cur{(int32_t)a, (int32_t)b};
    best = min(best, have ? segMeters(p, prev, cur) : segMeters(p, cur, cur));
    prev = cur; have = true;
  }
  f.close();
  return best;
}
// A saved trail within maxMeters of p, preferring one for the same activity. Returns its index or -1.
int nearbySaved(const GeoPoint &p, int8_t act, float maxMeters) {
  if (!init() || !sdReady) return -1;
  if (!indexLoaded) loadIndex();
  Busy::Scope busy;
  const int32_t padLat = (int32_t)(maxMeters / 0.11132f);
  const int32_t padLon = (int32_t)(maxMeters / (0.11132f * max(0.2f, cosf(p.latE6 * 1e-6f * 0.017453293f))));
  int best = -1;
  float bestScore = 1e9f;
  for (uint8_t i = 0; i < savedCount; ++i) {
    const Trail &t = P->saved[i];
    if (p.latE6 < t.minLat - padLat || p.latE6 > t.maxLat + padLat || p.lonE6 < t.minLon - padLon || p.lonE6 > t.maxLon + padLon) continue;
    const float d = distanceToSaved(i, p);
    if (d > maxMeters) continue;
    const float score = d + (act >= 0 && t.act != act ? 5000.0f : 0.0f);  // same activity wins over a closer one
    if (score < bestScore) { bestScore = score; best = i; }
  }
  return best;
}

// ---- trails from the map pack ----------------------------------------------------------------
struct OsmScan {
  Thinner th;
  GeoPoint tmp[kOsmPts];
  char name[40];
  float len;
  bool open;
};
OsmScan *scan = nullptr;
void osmConsider() {
  OsmScan &s = *scan;
  s.th.finish();
  if (!s.name[0] || s.th.n < 2 || s.th.total < 150) return;
  const bool road = isRoadName(s.name);
  if (road && trailsHideRoads) return;
  for (uint8_t i = 0; i < savedCount; ++i)
    if (!strcasecmp(P->saved[i].name, s.name)) return;  // already saved
  int slot = -1;
  for (uint8_t i = 0; i < osmCount; ++i)
    if (!strcasecmp(P->osm[i].name, s.name)) { slot = i; if (s.th.total <= P->osm[i].meters) return; break; }
  if (slot < 0) {
    if (osmCount < kOsmMax) slot = osmCount++;
    else {
      uint8_t shortest = 0;
      for (uint8_t i = 1; i < osmCount; ++i) if (P->osm[i].meters < P->osm[shortest].meters) shortest = i;
      if (P->osm[shortest].meters >= s.th.total) return;
      slot = shortest;
    }
  }
  Trail &t = P->osm[slot];
  memset(&t, 0, sizeof(t));
  t.id = 0x80000000u + slot; t.osm = true; t.road = road; t.act = Hike; t.meters = (uint32_t)s.th.total;
  snprintf(t.name, sizeof(t.name), "%s", s.name);
  P->osmN[slot] = (uint8_t)s.th.n;
  memcpy(P->osmPts[slot], s.tmp, s.th.n * sizeof(GeoPoint));
  t.minLat = t.maxLat = s.tmp[0].latE6; t.minLon = t.maxLon = s.tmp[0].lonE6;
  for (uint16_t i = 1; i < s.th.n; ++i) {
    t.minLat = min(t.minLat, s.tmp[i].latE6); t.maxLat = max(t.maxLat, s.tmp[i].latE6);
    t.minLon = min(t.minLon, s.tmp[i].lonE6); t.maxLon = max(t.maxLon, s.tmp[i].lonE6);
  }
  t.lat = s.tmp[s.th.n / 2].latE6; t.lon = s.tmp[s.th.n / 2].lonE6;
  t.away = -1;
}
bool osmVisit(FeatureType type, uint8_t, const char *name, const GeoPoint *pts, uint16_t n, const FeatureGeometry &g, void *) {
  if (type != FeatureType::Trail || g.kind != GeometryKind::Line || !n) return true;
  OsmScan &s = *scan;
  if (g.flags & FeatureStart) {
    s.th.begin(s.tmp, kOsmPts, 20);
    snprintf(s.name, sizeof(s.name), "%s", name);
    s.open = true;
  }
  if (!s.open) return true;
  for (uint16_t i = 0; i < n; ++i) s.th.add(pts[i].latE6, pts[i].lonE6);
  if (g.flags & FeatureEnd) { osmConsider(); s.open = false; }
  BackgroundService::run();
  return true;
}
// Looks through the map pack within about 3 km of `center` for named trails.
void scanOsm(const GeoPoint &center) {
  if (!init()) return;
  osmCount = 0;
  if (!sdReady || !maps.hasCurrent()) return;
  Busy::Scope busy;
  scan = (OsmScan *)ps_malloc(sizeof(OsmScan));
  if (!scan) return;
  memset(scan, 0, sizeof(OsmScan));
  MapView mv{center, 11.0f};  // 480 px x 11 m x 0.58 = about 3 km each way
  LayerSettings L;
  L.contours = false; L.streetNames = false; L.trails = true; L.riverNames = false; L.water = false; L.countyLines = false;
  L.mountains = false; L.summits = false; L.parks = false; L.railways = false; L.buildings = false; L.hazards = false;
  MapStore::frameDeadline = millis() + 1500;
  maps.visitVisible(mv, L, osmVisit, nullptr, 480, 480, 6, 0, false);
  MapStore::frameDeadline = 0;
  free(scan);
  scan = nullptr;
}

// ---- importing hikes archived by "New hike" ---------------------------------------------------
// /tracks/hike_<ddmmyy>_<time>_<n>.csv rows are "lat_e6,lon_e6,time,alt,break[,check]".
// Archives too short to be a trail are listed in /trails/skip.txt so they are not read again.
bool isSkipped(const char *base) {
  File f = SD.open("/trails/skip.txt", FILE_READ);
  if (!f) return false;
  LineReader rd(f);
  char line[40];
  bool found = false;
  while (rd.next(line, sizeof(line))) if (!strcmp(line, base)) { found = true; break; }
  f.close();
  return found;
}
void markSkipped(const char *base) {
  if (!ensureDir()) return;
  File f = SD.open("/trails/skip.txt", FILE_APPEND);
  if (!f) return;
  f.println(base);
  f.close();
}
void importArchives() {
  if (!init() || !sdReady) return;
  if (!indexLoaded) loadIndex();
  File dir = SD.open("/tracks");
  if (!dir || !dir.isDirectory()) return;
  Busy::Scope busy;
  uint8_t added = 0;
  for (File e = dir.openNextFile(); e && added < 3 && savedCount < kMax; e = dir.openNextFile()) {
    const char *base = e.name();
    if (const char *slash = strrchr(base, '/')) base = slash + 1;
    if (strncmp(base, "hike_", 5) || !strstr(base, ".csv") || strstr(base, ".bak")) continue;
    bool known = false;
    for (uint8_t i = 0; i < savedCount; ++i) if (!strcmp(P->saved[i].src, base)) known = true;
    if (known || isSkipped(base)) continue;
    char src[28];
    snprintf(src, sizeof(src), "%s", base);
    unsigned long date = 0;
    sscanf(base, "hike_%lu_", &date);
    char name[30];
    if (date >= 10100 && date <= 311299) snprintf(name, sizeof(name), "Hike 20%02lu-%02lu-%02lu", date % 100, (date / 100) % 100, date / 10000);
    else snprintf(name, sizeof(name), "Hike");
    Thinner th;
    th.begin(P->rec, kRecPts, 10);
    LineReader rd(e);
    char line[160];
    while (rd.next(line, sizeof(line))) {
      long a, b;
      if (sscanf(line, "%ld,%ld", &a, &b) == 2 && abs(a) <= 90000000 && abs(b) <= 180000000) th.add((int32_t)a, (int32_t)b);
    }
    th.finish();
    if (saveTrail(P->rec, th.n, name, Hike, src) >= 0) ++added;
    else if (!strcmp(error, "Trail is too short")) markSkipped(src);  // do not read it again next time
  }
  dir.close();
}

// ---- recording a new trail (Maps menu > New trail) ---------------------------------------------
bool recording = false;
Thinner recT;
uint32_t recStarted = 0;
float recSpacing = 8;
bool startRecording() {
  if (!init()) return false;
  if (!sdReady) { error = "SD card required"; return false; }
  recT.begin(P->rec, kRecPts, recSpacing);
  recording = true;
  recStarted = millis();
  return true;
}
float recordedMeters() { return recording ? recT.total : 0; }
// Call every loop. Adds the position when it moved enough.
void recordPoll() {
  if (!recording) return;
  static uint32_t lastAdd = 0;
  if (!gpsHasFix || gpsPositionRejected || !hasAcceptedGpsPoint || millis() - lastAdd < 1500) return;
  lastAdd = millis();
  recT.add(lastGpsPoint.latE6, lastGpsPoint.lonE6);
}
// Stops recording and saves it. Returns the new index or -1 (see `error`).
int stopRecording() {
  if (!recording) return -1;
  recording = false;
  recT.finish();
  char name[30];
  int n = 1;
  for (uint8_t i = 0; i < savedCount; ++i) if (!strncmp(P->saved[i].name, "Trail ", 6)) ++n;
  snprintf(name, sizeof(name), "Trail %d", n);
  return saveTrail(P->rec, recT.n, name, Hike, "");
}

}  // namespace trails
