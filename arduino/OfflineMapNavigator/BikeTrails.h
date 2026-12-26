// Bike app: the data side. No drawing here (see BikeMap.h and BikeUI.h).
//
//   terrain      height at a point from /elevation. A missing file is looked for once, not on every
//                call, because looking for a missing file holds up the screen.
//   tiles        the list of map tiles on the card, near you.
//   finder       finds trails by distance or by name in the map tiles and in the Trails app's saved
//                trails, joins their pieces, measures them and rates them. It works in short steps from
//                bike::poll(), so the screen keeps answering while it searches.
//   store        files on the card, all in /bike:
//                  rides.csv     one line per finished ride: id,epoch,seconds,meters,gain,name
//                  r<id>.csv     its route: lat_e6,lon_e6,alt_m,seconds
//                  trails.csv    trails ridden recently: id,meters,gain,rating,name
//                  t<id>.bin     the line of a recent trail (GeoPoint array)
//                  state.txt     the ride in progress, "0" when there is none
//                  active.csv    the route of the ride in progress
//
// Included from OfflineMapNavigator.cpp after TrailsCore.h; uses its globals (maps, sdReady, ...).
#pragma once
#include "BikeCore.h"

namespace bike {

constexpr float kNearbyMeters = 804.672f;    // 0.5 mile
constexpr float kShortest = 100.0f;          // map trails shorter than this are bridges and links, not rides
constexpr float kSearchMeters = 40000.0f;    // a name search stops 25 miles out
constexpr float kTileMeters = 60000.0f;      // tiles farther away than this are not listed
constexpr uint16_t kTiles = 4096;
constexpr uint16_t kPoolPts = 30000;         // points of all trail pieces held while searching
constexpr uint16_t kPieces = 1500;
constexpr uint8_t kCands = 64;
constexpr uint8_t kResults = 12;
constexpr uint16_t kLinePts = 6000;          // points of one joined trail
constexpr uint16_t kHeights = 600;
constexpr uint8_t kFloodTiles = 60;          // tiles followed outward for one trail at most
constexpr uint8_t kRecents = 8;
constexpr uint8_t kRides = 100;              // newest rides listed
constexpr uint8_t kNameLen = 48;
constexpr GeoPoint kBreak{INT32_MAX, 0};     // separates stretches of a line that do not touch
bool isBreak(const GeoPoint &p) { return p.latE6 == INT32_MAX; }

struct Tile { int32_t minLat, minLon, maxLat, maxLon; float away; bool seen, wanted; };
struct Piece { uint32_t first; uint16_t n; uint8_t cand; bool used; };
struct Cand {
  char name[kNameLen];
  float away, meters;
  BikeCore::TrailShape shape;
  BikeCore::Rating rating;
  bool shown, closed, measured, saved;
  uint8_t flood;
};
struct Recent { uint32_t id; float meters, gain; BikeCore::Rating rating; char name[kNameLen]; };  // gain < 0: not known
struct RideRow { uint32_t id, epoch, sec; float meters, gain; char name[kNameLen]; };
struct Pool {
  Tile tiles[kTiles];
  GeoPoint pts[kPoolPts];
  Piece pieces[kPieces];
  Cand cands[kCands];
  GeoPoint line[kLinePts];
  float heights[kHeights], smooth[kHeights];
  Recent recents[kRecents];
  RideRow rides[kRides];
};
Pool *D = nullptr;
bool initPool() {
  if (D) return true;
  D = (Pool *)ps_malloc(sizeof(Pool));
  if (D) memset(D, 0, sizeof(Pool));
  return D != nullptr;
}

// ---- terrain ---------------------------------------------------------------------------------
int32_t missingTerrain[8];
uint8_t missingTerrainCount = 0;
float terrain(const GeoPoint &p) {
  if (!sdReady) return NAN;
  const int32_t key = (int32_t)floorf(p.latE6 * 1e-6f) * 1000 + (int32_t)floorf(p.lonE6 * 1e-6f);
  for (uint8_t i = 0; i < missingTerrainCount; ++i) if (missingTerrain[i] == key) return NAN;
  float m = NAN;
  if (Backcountry::sampleElevation(SD, p.latE6 * 1e-6, p.lonE6 * 1e-6, m, CONFIG_ELEVATION_DIR)) return m;
  // The file is missing, or this point is a hole in it. Only a missing file is remembered.
  char path[40];
  const int la = (int)floorf(p.latE6 * 1e-6f), lo = (int)floorf(p.lonE6 * 1e-6f);
  snprintf(path, sizeof(path), CONFIG_ELEVATION_DIR "/%c%02d%c%03d.hgt", la < 0 ? 'S' : 'N', abs(la), lo < 0 ? 'W' : 'E', abs(lo));
  if (!SD.exists(path) && missingTerrainCount < 8) missingTerrain[missingTerrainCount++] = key;
  return NAN;
}

// ---- map tiles ---------------------------------------------------------------------------------
float boxMeters(int32_t minLat, int32_t minLon, int32_t maxLat, int32_t maxLon, const GeoPoint &p) {
  const int32_t dLat = max<int32_t>(max<int32_t>(minLat - p.latE6, 0), p.latE6 - maxLat);
  const int32_t dLon = max<int32_t>(max<int32_t>(minLon - p.lonE6, 0), p.lonE6 - maxLon);
  const float y = dLat * 0.11132f, x = dLon * 0.11132f * cosf(p.latE6 * 1e-6f * 0.017453293f);
  return sqrtf(x * x + y * y);
}
uint16_t tileCount = 0;
bool tilesReady = false;
GeoPoint tilesAt{};
File tileFile;
char tileLine[96];
uint8_t tileLineLen = 0;
void restartTiles(const GeoPoint &center) {
  tileCount = 0; tileLineLen = 0; tilesReady = false; tilesAt = center;
  if (tileFile) tileFile.close();
  if (sdReady) tileFile = SD.open(CONFIG_MAP_INDEX, FILE_READ);
  if (!tileFile) tilesReady = true;
}
void addTileLine() {
  tileLine[tileLineLen] = 0;
  char *p = strchr(tileLine, ',');
  if (tileLine[0] == '#' || !p || tileCount >= kTiles) return;
  int32_t v[4];
  for (int i = 0; i < 4; ++i) {
    char *end;
    v[i] = strtol(p + 1, &end, 10);
    if (end == p + 1 || (i < 3 && *end != ',')) return;
    p = end;
  }
  if (boxMeters(v[0], v[1], v[2], v[3], tilesAt) > kTileMeters) return;
  D->tiles[tileCount++] = Tile{v[0], v[1], v[2], v[3], 0, false, false};
}
// Reads a little of the tile list. Returns true when all of it is in memory.
bool stepTiles(uint32_t budgetMs) {
  if (tilesReady) return true;
  const uint32_t t0 = millis();
  static uint8_t buf[1024];
  do {
    const size_t n = tileFile.read(buf, sizeof(buf));
    if (!n || n > sizeof(buf)) { addTileLine(); tileFile.close(); tilesReady = true; return true; }
    for (size_t i = 0; i < n; ++i) {
      if (buf[i] == '\n') { addTileLine(); tileLineLen = 0; }
      else if (buf[i] != '\r' && tileLineLen + 1 < (int)sizeof(tileLine)) tileLine[tileLineLen++] = (char)buf[i];
    }
  } while (millis() - t0 < budgetMs);
  return false;
}
// Reads the features of a map area, which is one tile or part of one. The area is given to the map
// reader slightly smaller than asked, because it widens it again.
void visitArea(int32_t minLat, int32_t minLon, int32_t maxLat, int32_t maxLon, const LayerSettings &layers, uint8_t zoom, uint8_t quality, MapStore::FeatureVisitor visitor) {
  const GeoPoint c{minLat + (maxLat - minLat) / 2, minLon + (maxLon - minLon) / 2};
  const float h = (maxLat - minLat) * 0.11132f, w = (maxLon - minLon) * 0.11132f * cosf(c.latE6 * 1e-6f * 0.017453293f);
  const float mpp = max(w, h) / 2000.0f;
  if (!(mpp > 0)) return;
  MapStore::frameDeadline = 0;
  maps.visitVisible(MapView{c, mpp}, layers, visitor, nullptr, (uint16_t)max(1.0f, w / mpp / 1.165f), (uint16_t)max(1.0f, h / mpp / 1.165f), zoom, quality, false);
}

// ---- finder --------------------------------------------------------------------------------------
enum class Find : uint8_t { Idle, Tiles, Saved, Scan, Done };
Find findState = Find::Idle;
bool findByName = false;
char findQuery[24] = "";
GeoPoint findAt{};
uint8_t candCount = 0, savedAt = 0;
uint16_t pieceCount = 0;
uint32_t ptCount = 0;
bool firstRing = false;                 // nearby search: still reading the tiles around you
uint8_t results[kResults];              // candidates to show, nearest first
uint8_t resultCount = 0;
int curPiece = -1;
struct { int cand = -1; uint16_t lineN = 0, heightN = 0, at = 0; float step = 0, carry = 0; bool noData = false; } job;

bool hasWord(const char *name, const char *word) {  // whole word, any case
  const size_t n = strlen(word);
  for (const char *p = name; *p; ++p)
    if ((p == name || !isalnum((unsigned char)p[-1])) && !strncasecmp(p, word, n) && !isalnum((unsigned char)p[n])) return true;
  return false;
}
// The map's trail layer also holds sidewalks with a street name and stairs. A fire road is a trail.
bool rideable(const char *name) {
  if (!name[0] || hasWord(name, "steps") || hasWord(name, "stairs") || hasWord(name, "stairway")) return false;
  return !trails::isRoadName(name) || hasWord(name, "fire");
}
bool contains(const char *name, const char *part) {
  const size_t n = strlen(part);
  for (const char *p = name; *p; ++p) if (!strncasecmp(p, part, n)) return true;
  return false;
}
int candidate(const char *name, bool create) {
  for (uint8_t i = 0; i < candCount; ++i)
    if (!strcasecmp(D->cands[i].name, name)) return D->cands[i].closed ? -1 : i;
  if (!create || candCount >= kCands) return -1;
  Cand &c = D->cands[candCount];
  c = Cand{};
  snprintf(c.name, sizeof(c.name), "%s", name);
  c.away = 1e9f;
  return candCount++;
}
void beginPiece(int cand) {
  curPiece = -1;
  if (cand < 0 || pieceCount >= kPieces) return;
  curPiece = pieceCount;
  D->pieces[pieceCount++] = Piece{ptCount, 0, (uint8_t)cand, false};
}
void addToPiece(const GeoPoint &p) {
  if (curPiece < 0 || ptCount >= kPoolPts) return;
  Piece &pc = D->pieces[curPiece];
  if (pc.n && D->pts[ptCount - 1].latE6 == p.latE6 && D->pts[ptCount - 1].lonE6 == p.lonE6) return;
  D->pts[ptCount++] = p;
  if (++pc.n == 1) return;
  Cand &c = D->cands[pc.cand];
  c.away = min(c.away, trails::segMeters(findAt, D->pts[ptCount - 2], p));
}
// Tiles that a piece runs into are read next, so a trail is measured over its whole length.
void wantTilesAt(const Piece &p) {
  Cand &c = D->cands[p.cand];
  if (p.n < 2) return;
  const GeoPoint ends[2] = {D->pts[p.first], D->pts[p.first + p.n - 1]};
  for (uint16_t t = 0; t < tileCount && c.flood < kFloodTiles; ++t) {
    Tile &tile = D->tiles[t];
    if (tile.seen || tile.wanted) continue;
    for (const GeoPoint &e : ends)
      if (boxMeters(tile.minLat, tile.minLon, tile.maxLat, tile.maxLon, e) < 30) { tile.wanted = true; ++c.flood; break; }
  }
}
void endPiece() {
  if (curPiece < 0) return;
  Piece &p = D->pieces[curPiece];
  if (p.n < 2) { ptCount = p.first; --pieceCount; }
  else if (D->cands[p.cand].shown) wantTilesAt(p);
  curPiece = -1;
}
bool findVisit(FeatureType type, uint8_t, const char *name, const GeoPoint *pts, uint16_t n, const FeatureGeometry &g, void *) {
  if (type != FeatureType::Trail || g.kind != GeometryKind::Line) return true;
  if (g.flags & FeatureStart) beginPiece(rideable(name) ? candidate(name, findByName ? contains(name, findQuery) : firstRing) : -1);
  for (uint16_t i = 0; i < n; ++i) addToPiece(pts[i]);
  if (g.flags & FeatureEnd) endPiece();
  return true;
}
void sortResults() {
  resultCount = 0;
  for (uint8_t i = 0; i < candCount; ++i) {
    if (!D->cands[i].shown) continue;
    uint8_t at = resultCount;
    while (at && D->cands[results[at - 1]].away > D->cands[i].away) --at;
    if (at >= kResults) continue;
    if (resultCount < kResults) ++resultCount;
    for (uint8_t k = resultCount - 1; k > at; --k) results[k] = results[k - 1];
    results[at] = i;
  }
}
// Marks new candidates that belong in the list, then follows them into the tiles around.
void showCandidates() {
  for (uint8_t i = 0; i < candCount; ++i) {
    Cand &c = D->cands[i];
    if (c.shown || c.closed || c.away >= 1e8f || (!findByName && c.away > kNearbyMeters)) continue;
    c.shown = true;
    for (uint16_t p = 0; p < pieceCount; ++p) if (D->pieces[p].cand == i) wantTilesAt(D->pieces[p]);
  }
  sortResults();
}
void startFind(const GeoPoint &at, const char *query) {
  if (!initPool()) return;
  findByName = query != nullptr;
  snprintf(findQuery, sizeof(findQuery), "%s", query ? query : "");
  findAt = at;
  candCount = savedAt = resultCount = 0;
  pieceCount = 0; ptCount = 0; curPiece = -1; job.cand = -1;
  firstRing = true;
  if (tileCount && trails::meters(at.latE6, at.lonE6, tilesAt.latE6, tilesAt.lonE6) > 15000) tileCount = 0;
  if (!tileCount) restartTiles(at);
  findState = Find::Tiles;
}
bool finding() { return findState != Find::Idle && findState != Find::Done; }

// Joins a candidate's pieces into D->line, the end nearest to you first. Returns the point count.
uint16_t joinPieces(int cand) {
  uint16_t n = 0;
  int longest = -1;
  auto freePiece = [&](const Piece &p) { return p.cand == cand && !p.used; };
  auto put = [&](const Piece &p, bool reverse) {
    for (uint16_t i = 0; i < p.n && n < kLinePts; ++i) {
      const GeoPoint &g = D->pts[p.first + (reverse ? p.n - 1 - i : i)];
      if (n && D->line[n - 1].latE6 == g.latE6 && D->line[n - 1].lonE6 == g.lonE6) continue;
      D->line[n++] = g;
    }
  };
  for (uint16_t i = 0; i < pieceCount; ++i) if (D->pieces[i].cand == cand) D->pieces[i].used = false;
  for (;;) {
    longest = -1;
    for (uint16_t i = 0; i < pieceCount; ++i)
      if (freePiece(D->pieces[i]) && (longest < 0 || D->pieces[i].n > D->pieces[longest].n)) longest = i;
    if (longest < 0 || n + 2 >= kLinePts) break;
    if (n) D->line[n++] = kBreak;
    const uint16_t start = n;
    D->pieces[longest].used = true;
    put(D->pieces[longest], false);
    for (int side = 0; side < 2; ++side) {  // grow one end, turn the line round, grow the other end
      for (;;) {
        const GeoPoint tail = D->line[n - 1];
        int best = -1;
        bool reverse = false;
        float bestD = 25;
        for (uint16_t i = 0; i < pieceCount; ++i) {
          const Piece &p = D->pieces[i];
          if (!freePiece(p)) continue;
          const GeoPoint &a = D->pts[p.first], &b = D->pts[p.first + p.n - 1];
          const float da = trails::meters(tail.latE6, tail.lonE6, a.latE6, a.lonE6), db = trails::meters(tail.latE6, tail.lonE6, b.latE6, b.lonE6);
          if (min(da, db) < bestD) { bestD = min(da, db); best = i; reverse = db < da; }
        }
        if (best < 0 || n >= kLinePts) break;
        D->pieces[best].used = true;
        put(D->pieces[best], reverse);
      }
      for (uint16_t a = start, b = n - 1; a < b; ++a, --b) std::swap(D->line[a], D->line[b]);
    }
    const GeoPoint &a = D->line[start], &b = D->line[n - 1];
    if (trails::meters(b.latE6, b.lonE6, findAt.latE6, findAt.lonE6) < trails::meters(a.latE6, a.lonE6, findAt.latE6, findAt.lonE6))
      for (uint16_t i = start, k = n - 1; i < k; ++i, --k) std::swap(D->line[i], D->line[k]);
  }
  return n;
}
void beginMeasure(int cand) {
  Cand &c = D->cands[cand];
  c.closed = true;
  job.cand = cand;
  job.lineN = joinPieces(cand);
  job.heightN = job.at = 0; job.carry = 0; job.noData = false;
  c.meters = 0;
  BikeCore::TurnWatcher turns;
  const GeoPoint o = D->line[0];
  const float mx = 0.11132f * cosf(o.latE6 * 1e-6f * 0.017453293f);
  for (uint16_t i = 0; i < job.lineN; ++i) {
    const GeoPoint &p = D->line[i];
    if (isBreak(p)) { turns.restart(); continue; }
    if (turns.add((p.lonE6 - o.lonE6) * mx, (p.latE6 - o.latE6) * 0.11132f)) c.shape.switchback = true;
    if (i && !isBreak(D->line[i - 1])) c.meters += trails::meters(D->line[i - 1].latE6, D->line[i - 1].lonE6, p.latE6, p.lonE6);
  }
  job.step = max(23.0f, c.meters / (kHeights - 60));
}
// Samples terrain along the joined line until the time is up. Returns true when the trail is rated.
bool stepMeasure(uint32_t budgetMs) {
  Cand &c = D->cands[job.cand];
  const uint32_t t0 = millis();
  while (job.at < job.lineN && job.heightN < kHeights && !job.noData) {
    const GeoPoint &a = D->line[job.at];
    auto sample = [&](const GeoPoint &p) {
      const float h = terrain(p);
      if (!isfinite(h) && !job.heightN) job.noData = true;
      if (job.heightN < kHeights) D->heights[job.heightN++] = h;
    };
    if (isBreak(a)) { if (job.heightN < kHeights) D->heights[job.heightN++] = NAN; job.carry = 0; ++job.at; continue; }
    const bool starts = !job.at || isBreak(D->line[job.at - 1]);
    if (starts && job.carry == 0) sample(a);
    if (job.at + 1 >= job.lineN || isBreak(D->line[job.at + 1])) { ++job.at; job.carry = 0; continue; }
    // job.carry: metres from point `at` back to the last sample.
    const GeoPoint &b = D->line[job.at + 1];
    const float len = trails::meters(a.latE6, a.lonE6, b.latE6, b.lonE6);
    float to = job.step - job.carry;
    while (to <= len && job.heightN < kHeights) {
      const float f = to / len;
      sample(GeoPoint{(int32_t)(a.latE6 + (b.latE6 - a.latE6) * f), (int32_t)(a.lonE6 + (b.lonE6 - a.lonE6) * f)});
      to += job.step;
    }
    job.carry = len - (to - job.step);
    ++job.at;
    if (millis() - t0 >= budgetMs) return false;
  }
  if (!job.noData) BikeCore::measureProfile(D->heights, job.heightN, job.step, D->smooth, c.shape);
  c.rating = BikeCore::rate(c.shape);
  c.measured = true;
  job.cand = -1;
  return true;
}
// One saved trail of the Trails app per call. Returns false when there are no more.
bool stepSaved() {
  if (!trails::init()) return false;
  if (!trails::indexLoaded) trails::loadIndex();
  while (savedAt < trails::savedCount) {
    const trails::Trail &t = trails::P->saved[savedAt++];
    if (t.act == trails::Ski || t.act == trails::Row) continue;
    if (findByName ? !contains(t.name, findQuery) : boxMeters(t.minLat, t.minLon, t.maxLat, t.maxLon, findAt) > kNearbyMeters) continue;
    const int cand = candidate(t.name, true);
    if (cand < 0) continue;
    char path[40];
    trails::pointsPath(t.id, path, sizeof(path));
    File f = SD.open(path, FILE_READ);
    if (!f) continue;
    trails::LineReader rd(f);
    char line[48];
    beginPiece(cand);
    while (rd.next(line, sizeof(line))) {
      long a, b;
      if (sscanf(line, "%ld,%ld", &a, &b) == 2) addToPiece(GeoPoint{(int32_t)a, (int32_t)b});
    }
    f.close();
    endPiece();
    Cand &c = D->cands[cand];
    c.saved = true;
    if (c.away < 1e8f && (findByName || c.away <= kNearbyMeters)) c.shown = true;
    c.closed = true;  // the saved line is the whole trail
    sortResults();
    return true;
  }
  return false;
}
// Does a little of the search. Returns true when the list on screen changed.
bool stepFind(uint32_t budgetMs) {
  if (!finding()) return false;
  if (findState == Find::Tiles) {
    if (stepTiles(budgetMs)) {
      for (uint16_t i = 0; i < tileCount; ++i) {
        Tile &t = D->tiles[i];
        t.away = boxMeters(t.minLat, t.minLon, t.maxLat, t.maxLon, findAt); t.seen = t.wanted = false;
      }
      findState = Find::Saved;
    }
    return false;
  }
  if (findState == Find::Saved) {
    const uint8_t before = resultCount;
    if (!sdReady || !stepSaved()) findState = Find::Scan;
    return resultCount != before;
  }
  if (job.cand >= 0) {
    const int cand = job.cand;
    if (!stepMeasure(budgetMs)) return false;
    if (!D->cands[cand].saved && D->cands[cand].meters < kShortest) { D->cands[cand].shown = false; sortResults(); }
    return true;
  }
  // Next tile: one that a listed trail runs into, otherwise the nearest one not read yet.
  int next = -1;
  const bool ring = !findByName && firstRing;
  if (!ring) for (uint16_t i = 0; i < tileCount && next < 0; ++i) if (D->tiles[i].wanted && !D->tiles[i].seen) next = i;
  if (next < 0 && !ring) {
    for (uint8_t i = 0; i < resultCount; ++i)
      if (!D->cands[results[i]].measured) { beginMeasure(results[i]); return false; }
  }
  if (next < 0 && (ring || (findByName && resultCount < kResults))) {
    const float reach = findByName ? kSearchMeters : kNearbyMeters;
    for (uint16_t i = 0; i < tileCount; ++i)
      if (!D->tiles[i].seen && D->tiles[i].away <= reach && (next < 0 || D->tiles[i].away < D->tiles[next].away)) next = i;
  }
  if (next < 0) {
    if (ring) { firstRing = false; showCandidates(); return true; }
    findState = Find::Done;
    return true;
  }
  static const LayerSettings trailsOnly = [] {
    LayerSettings l;
    l.contours = l.streetNames = l.riverNames = l.water = l.countyLines = l.mountains = l.summits = l.parks = l.railways = l.buildings = l.hazards = false;
    l.trails = true;
    return l;
  }();
  Tile &t = D->tiles[next];
  t.seen = true;
  visitArea(t.minLat, t.minLon, t.maxLat, t.maxLon, trailsOnly, 6, 100, findVisit);
  curPiece = -1;
  if (!findByName) return false;
  const uint8_t before = resultCount;
  showCandidates();
  return resultCount != before;
}

// ---- store ---------------------------------------------------------------------------------------
const char *kRidesFile = "/bike/rides.csv";
const char *kTrailsFile = "/bike/trails.csv";
const char *kStateFile = "/bike/state.txt";
const char *kActiveFile = "/bike/active.csv";
uint8_t recentCount = 0, rideCount = 0;

// Makes the folder and empty files once, so later reads never look for a file that is not there.
bool ensureStore() {
  static bool made = false;
  if (!sdReady) return false;
  if (made) return true;
  if (!SD.exists("/bike") && !SD.mkdir("/bike")) return false;
  for (const char *path : {kRidesFile, kTrailsFile, kStateFile}) {
    if (SD.exists(path)) continue;
    File f = SD.open(path, FILE_WRITE);
    if (!f) return false;
    if (path == kStateFile) f.print("0\n");
    f.close();
  }
  return made = true;
}
void ridePath(uint32_t id, char *out, size_t n) { snprintf(out, n, "/bike/r%lu.csv", (unsigned long)id); }
void linePath(uint32_t id, char *out, size_t n) { snprintf(out, n, "/bike/t%lu.bin", (unsigned long)id); }

bool parseRide(const char *line, RideRow &r) {
  unsigned long id, ep, sec;
  float m, g;
  int used = 0;
  if (sscanf(line, "%lu,%lu,%lu,%f,%f,%n", &id, &ep, &sec, &m, &g, &used) < 5 || !used || !line[used]) return false;
  r.id = id; r.epoch = ep; r.sec = sec; r.meters = m; r.gain = g;
  snprintf(r.name, sizeof(r.name), "%s", line + used);
  return true;
}
bool writeRide(File &f, const RideRow &r) {
  return f.printf("%lu,%lu,%lu,%.1f,%.0f,%s\n", (unsigned long)r.id, (unsigned long)r.epoch, (unsigned long)r.sec, r.meters, r.gain, r.name) > strlen(r.name) + 10;
}
void pushRide(const RideRow &r) {
  if (rideCount < kRides) ++rideCount;
  memmove(&D->rides[1], &D->rides[0], sizeof(RideRow) * (rideCount - 1));
  D->rides[0] = r;
}
void loadStore() {
  recentCount = rideCount = 0;
  if (!initPool() || !ensureStore()) return;
  char line[128];
  File f = SD.open(kRidesFile, FILE_READ);
  if (f) {
    const uint32_t size = f.size(), tail = kRides * 100UL;  // the newest rides are at the end
    if (size > tail) f.seek(size - tail);
    trails::LineReader rd(f);
    if (size > tail) rd.next(line, sizeof(line));  // the first one is cut
    RideRow r;
    while (rd.next(line, sizeof(line))) if (parseRide(line, r)) pushRide(r);
    f.close();
  }
  f = SD.open(kTrailsFile, FILE_READ);
  if (f) {
    trails::LineReader rd(f);
    while (recentCount < kRecents && rd.next(line, sizeof(line))) {
      unsigned long id;
      float m, g;
      unsigned rating;
      int used = 0;
      if (sscanf(line, "%lu,%f,%f,%u,%n", &id, &m, &g, &rating, &used) < 4 || !used || rating > 4) continue;
      Recent &r = D->recents[recentCount++];
      r.id = id; r.meters = m; r.gain = g; r.rating = (BikeCore::Rating)rating;
      snprintf(r.name, sizeof(r.name), "%s", line + used);
    }
    f.close();
  }
}
bool saveRecents() {
  File f = SD.open(kTrailsFile, FILE_WRITE);
  if (!f) return false;
  for (uint8_t i = 0; i < recentCount; ++i) {
    const Recent &r = D->recents[i];
    f.printf("%lu,%.0f,%.0f,%u,%s\n", (unsigned long)r.id, r.meters, r.gain, (unsigned)r.rating, r.name);
  }
  f.close();
  return true;
}
// Puts a trail at the top of the recent trails and stores its line. Returns its id, 0 if not stored.
uint32_t rememberTrail(const char *name, float meters, float gain, BikeCore::Rating rating, const GeoPoint *pts, uint16_t n) {
  if (!ensureStore()) return 0;
  Recent r{};
  for (uint8_t i = 0; i < recentCount; ++i) r.id = max(r.id, D->recents[i].id);
  ++r.id;
  r.meters = meters; r.gain = gain; r.rating = rating;
  snprintf(r.name, sizeof(r.name), "%s", name);
  int drop = -1;
  for (uint8_t i = 0; i < recentCount; ++i) if (!strcasecmp(D->recents[i].name, name)) drop = i;
  if (drop < 0 && recentCount == kRecents) drop = kRecents - 1;
  char path[40];
  if (drop >= 0) {
    r.id = D->recents[drop].id;  // its line file is written over
    memmove(&D->recents[drop], &D->recents[drop + 1], sizeof(Recent) * (recentCount - drop - 1));
    --recentCount;
  }
  linePath(r.id, path, sizeof(path));
  File f = SD.open(path, FILE_WRITE);
  if (!f) return 0;
  const size_t bytes = n * sizeof(GeoPoint);
  const bool ok = f.write((const uint8_t *)pts, bytes) == bytes;
  f.close();
  memmove(&D->recents[1], &D->recents[0], sizeof(Recent) * recentCount);
  D->recents[0] = r;
  ++recentCount;
  return saveRecents() && ok ? r.id : 0;
}
uint16_t loadLine(uint32_t id, GeoPoint *out, uint16_t cap) {
  char path[40];
  linePath(id, path, sizeof(path));
  File f = SD.open(path, FILE_READ);
  if (!f) return 0;
  const size_t n = f.read((uint8_t *)out, cap * sizeof(GeoPoint));
  f.close();
  return n > cap * sizeof(GeoPoint) ? 0 : n / sizeof(GeoPoint);
}
bool appendRide(const RideRow &r) {
  File f = SD.open(kRidesFile, FILE_APPEND);
  if (!f) return false;
  const bool ok = writeRide(f, r);
  f.close();
  if (ok) pushRide(r);
  return ok;
}
bool deleteRide(uint32_t id) {
  const char *tmp = "/bike/rides.tmp";
  File in = SD.open(kRidesFile, FILE_READ), out = SD.open(tmp, FILE_WRITE);
  if (!in || !out) return false;
  trails::LineReader rd(in);
  char line[128];
  RideRow r;
  bool ok = true;
  while (rd.next(line, sizeof(line)))
    if (parseRide(line, r) && r.id != id && !(out.print(line) == strlen(line) && out.print("\n") == 1)) ok = false;
  in.close(); out.close();
  if (!ok || !SD.remove(kRidesFile) || !SD.rename(tmp, kRidesFile)) return false;
  char path[40];
  ridePath(id, path, sizeof(path));
  SD.remove(path);
  for (uint8_t i = 0; i < rideCount; ++i)
    if (D->rides[i].id == id) { memmove(&D->rides[i], &D->rides[i + 1], sizeof(RideRow) * (rideCount - i - 1)); --rideCount; break; }
  return true;
}

}  // namespace bike
