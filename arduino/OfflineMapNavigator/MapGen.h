#pragma once
// Turns an Overpass "out geom" JSON response into MPK2 map packs for a set of tiles,
// following tools/geojson_to_mpk.py: the same tile grid, feature types, layer order,
// record chunking and search entries. Everything large lives in PSRAM and is bounded;
// a block that does not fit reports Overflow so the caller can ask for a smaller one.
// See tools/MAP_DOWNLOADS.md.

#include <Arduino.h>
#include <FS.h>
#include <esp_heap_caps.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "MapTypes.h"

namespace MapGen {

constexpr uint32_t kMaxPoints = 360000;      // feature vertices held for one block
constexpr uint32_t kMaxElementPoints = 90000;  // vertices of one way or relation
constexpr uint32_t kMaxFeatures = 40000;
constexpr uint32_t kMaxNameBytes = 640 * 1024;
constexpr uint32_t kMaxPlaceBytes = 512 * 1024;
constexpr uint32_t kMaxTileBytes = 1536 * 1024;
constexpr uint32_t kMaxRingKept = 600;       // larger polygons are clipped to each tile
constexpr uint16_t kRecordPoints = 96;

template <class T>
struct Pool {
  T *data = nullptr;
  uint32_t size = 0, cap = 0, limit;
  bool failed = false;
  explicit Pool(uint32_t max) : limit(max) {}
  ~Pool() { release(); }
  Pool(const Pool &) = delete;
  Pool &operator=(const Pool &) = delete;
  void release() {
    free(data);
    data = nullptr;
    size = cap = 0;
    failed = false;
  }
  void clear() { size = 0; }
  bool reserve(uint32_t need) {
    if (need <= cap) return true;
    if (need > limit) {
      failed = true;
      return false;
    }
    uint32_t next = cap ? cap * 2 : 256;
    if (next < need) next = need;
    if (next > limit) next = limit;
    T *grown = (T *)heap_caps_realloc(data, size_t(next) * sizeof(T), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!grown) {
      failed = true;
      return false;
    }
    data = grown;
    cap = next;
    return true;
  }
  bool push(const T &value) {
    if (size >= cap && !reserve(size + 1)) return false;
    data[size++] = value;
    return true;
  }
  bool append(const T *values, uint32_t count) {
    if (!reserve(size + count)) return false;
    memcpy(data + size, values, size_t(count) * sizeof(T));
    size += count;
    return true;
  }
};

// ---- tile grid (identical to the Python converter) ---------------------------------------------
inline double latStep(float km) { return km / 111.32; }
inline double lonStep(int32_t row, float km) {
  const double latitude = (row + 0.5) * km / 111.32;
  return km / (111.32 * fmax(0.2, cos(latitude * 0.017453292519943295)));
}
inline int32_t rowOf(double lat, float km) { return (int32_t)floor(lat / latStep(km)); }
inline int32_t colOf(double lon, int32_t row, float km) { return (int32_t)floor(lon / lonStep(row, km)); }

struct Bounds {
  int32_t minLat, minLon, maxLat, maxLon;
  bool holds(int32_t lat, int32_t lon) const { return lat >= minLat && lat < maxLat && lon >= minLon && lon < maxLon; }
  bool overlaps(const Bounds &o) const { return minLat <= o.maxLat && maxLat >= o.minLat && minLon <= o.maxLon && maxLon >= o.minLon; }
};
inline Bounds tileBounds(int32_t row, int32_t col, float km) {
  const double lat = latStep(km), lon = lonStep(row, km);
  return {(int32_t)llround(fmax(-90.0, row * lat) * 1e6), (int32_t)llround(fmax(-180.0, col * lon) * 1e6),
          (int32_t)llround(fmin(90.0, (row + 1) * lat) * 1e6), (int32_t)llround(fmin(180.0, (col + 1) * lon) * 1e6)};
}
inline void tileName(int32_t row, int32_t col, char *out, size_t size) {
  snprintf(out, size, "tile_%ld_%ld.mpk", (long)row, (long)col);
}

// Liang-Barsky. Returns false when the segment misses the rectangle.
inline bool clipSegment(double &aLat, double &aLon, double &bLat, double &bLon, const Bounds &r) {
  const double dLat = bLat - aLat, dLon = bLon - aLon;
  double lo = 0, hi = 1;
  const double p[4] = {-dLat, dLat, -dLon, dLon};
  const double q[4] = {aLat - r.minLat, r.maxLat - aLat, aLon - r.minLon, r.maxLon - aLon};
  for (int i = 0; i < 4; ++i) {
    if (p[i] == 0) {
      if (q[i] < 0) return false;
    } else {
      const double t = q[i] / p[i];
      if (p[i] < 0) lo = fmax(lo, t);
      else hi = fmin(hi, t);
      if (lo > hi) return false;
    }
  }
  const double sLat = aLat, sLon = aLon;
  aLat = sLat + lo * dLat;
  aLon = sLon + lo * dLon;
  bLat = sLat + hi * dLat;
  bLon = sLon + hi * dLon;
  return true;
}

// ---- parsed data -------------------------------------------------------------------------------
struct Ring {
  uint32_t start, count;
  uint8_t hole;
};
struct Feature {
  uint8_t type, kind, nameLen, unused;
  uint32_t name, ring, rings;
  Bounds box;
  GeoPoint anchor;
};
struct Tags {
  char highway[24], railway[16], waterway[16], water[16], natural[20], leisure[20], boundary[20], landuse[20];
  char access[8], amenity[24], tourism[20], ford[16], slope[12], type[16];
  char name[96], ref[48];
  bool building, hazard, avalanche, landslide, burn;
  void clear() { memset(this, 0, sizeof(*this)); }
};
struct Member {
  uint32_t start, count;
  bool inner;
};

inline bool oneOf(const char *value, const char *list) {  // list is space separated
  if (!*value) return false;
  const size_t n = strlen(value);
  for (const char *p = list; *p;) {
    const char *space = strchr(p, ' ');
    const size_t len = space ? size_t(space - p) : strlen(p);
    if (len == n && !memcmp(p, value, n)) return true;
    if (!space) break;
    p = space + 1;
  }
  return false;
}

// 0 means "leave it out". Mirrors as_type() in tools/geojson_to_mpk.py.
inline uint8_t typeOf(const Tags &t, bool isPoint) {
  if (t.hazard || t.avalanche || t.landslide || t.burn || oneOf(t.natural, "cliff bare_rock") || oneOf(t.ford, "yes stepping_stones") ||
      oneOf(t.slope, "steep avalanche"))
    return 14;
  if (t.highway[0]) {
    if (isPoint) return (!strcmp(t.highway, "trailhead") || (t.name[0] && oneOf(t.highway, "bus_stop platform motorway_junction elevator"))) ? 13 : 0;
    if (oneOf(t.highway, "proposed construction razed abandoned")) return 0;
    if (oneOf(t.highway, "path footway track cycleway bridleway steps")) return 3;
    if (oneOf(t.highway, "motorway trunk primary secondary motorway_link trunk_link primary_link secondary_link")) return 1;
    return 2;
  }
  if (t.railway[0]) {
    if (isPoint) return oneOf(t.railway, "station halt tram_stop") ? 13 : 0;
    return oneOf(t.railway, "abandoned razed proposed construction") ? 0 : 11;
  }
  if (t.waterway[0]) {
    if (isPoint) return (t.name[0] || oneOf(t.waterway, "weir dam")) ? 13 : 0;
    return 4;
  }
  if (t.water[0] || !strcmp(t.natural, "water")) return 5;
  if (oneOf(t.leisure, "park nature_reserve") || !strcmp(t.boundary, "protected_area") || oneOf(t.landuse, "forest recreation_ground")) return 6;
  if (t.boundary[0] || !strcmp(t.access, "private")) return 8;
  if (t.building) return 12;
  if (oneOf(t.natural, "spring waterfall")) return 13;
  if (!strcmp(t.natural, "peak")) return 10;
  if (oneOf(t.natural, "mountain_range ridge")) return 9;
  if (t.name[0] || t.amenity[0] || t.tourism[0]) return 13;
  return 0;
}
inline uint8_t zoomFor(uint8_t type) {
  static const uint8_t z[15] = {0, 1, 3, 4, 3, 1, 2, 4, 3, 3, 4, 3, 5, 4, 3};
  return z[type];
}
inline uint8_t layerOf(uint8_t type) {
  static const uint8_t order[15] = {0, 8, 7, 9, 6, 1, 0, 10, 3, 11, 12, 5, 2, 13, 4};
  return order[type];
}
inline const char *typeName(uint8_t type) {
  static const char *names[15] = {"", "major_road", "road", "trail", "river", "water", "park", "contour",
                                  "boundary", "mountain", "summit", "railway", "building", "poi", "hazard"};
  return names[type];
}

// Commas, quotes and runs of space removed; cut at a UTF-8 boundary.
inline size_t cleanText(const char *in, char *out, size_t maxBytes) {
  size_t n = 0;
  bool space = false;
  for (const unsigned char *p = (const unsigned char *)in; *p; ++p) {
    const unsigned char c = *p;
    if (c <= ' ' || c == ',' || c == '"') {
      space = n > 0;
      continue;
    }
    if (space) {
      if (n + 1 >= maxBytes) break;
      out[n++] = ' ';
      space = false;
    }
    if (n >= maxBytes) {
      if ((c & 0xC0) == 0x80) {
        while (n && ((unsigned char)out[n - 1] & 0xC0) == 0x80) --n;
        if (n) --n;
      }
      break;
    }
    out[n++] = char(c);
  }
  out[n] = 0;
  return n;
}
inline void featureName(const Tags &t, char *out) {  // out holds 48 bytes
  const char *supplied = t.name[0] ? t.name : t.ref;
  if (*supplied) {
    cleanText(supplied, out, 47);
    return;
  }
  const char *s = "";
  if (!strcmp(t.amenity, "drinking_water")) s = "Drinking water";
  else if (!strcmp(t.amenity, "toilets")) s = "Toilets";
  else if (!strcmp(t.amenity, "shelter")) s = "Shelter";
  else if (!strcmp(t.amenity, "parking")) s = "Parking";
  else if (!strcmp(t.tourism, "camp_site")) s = "Campsite";
  else if (!strcmp(t.tourism, "picnic_site")) s = "Picnic site";
  else if (!strcmp(t.tourism, "viewpoint")) s = "Viewpoint";
  else if (!strcmp(t.highway, "trailhead")) s = "Trailhead";
  else if (!strcmp(t.natural, "spring")) s = "Spring";
  else if (!strcmp(t.natural, "waterfall")) s = "Waterfall";
  else if (oneOf(t.railway, "station halt")) s = "Station";
  else if (!strcmp(t.railway, "tram_stop")) s = "Tram stop";
  snprintf(out, 48, "%s", s);
}

// ---- a small streaming JSON reader --------------------------------------------------------------
class Reader {
 public:
  explicit Reader(File &file) : file_(file) { buffer_ = (uint8_t *)malloc(4096); }
  ~Reader() { free(buffer_); }
  bool ok() const { return buffer_ && !bad_; }
  void fail() { bad_ = true; }
  int peek() {
    if (at_ >= used_) {
      if (bad_ || !buffer_) return -1;
      const int got = file_.read(buffer_, 4096);
      if (got <= 0) return -1;
      used_ = size_t(got);
      at_ = 0;
      total += used_;
      if (++blocks_ % 8 == 0) vTaskDelay(1);  // let the screen and touch run
    }
    return buffer_[at_];
  }
  int get() {
    const int c = peek();
    if (c >= 0) ++at_;
    return c;
  }
  int next() {  // first non-space character, not consumed
    int c;
    while ((c = peek()) == ' ' || c == '\n' || c == '\r' || c == '\t') ++at_;
    return c;
  }
  bool take(char expected) {
    if (next() != expected) return false;
    ++at_;
    return true;
  }
  // Reads a string into out (may be null). Longer strings are cut at a UTF-8 boundary.
  bool string(char *out, size_t cap) {
    if (!take('"')) return failed();
    size_t n = 0;
    bool cut = false;
    uint32_t high = 0;  // first half of a surrogate pair (characters such as emoji)
    auto put = [&](char c) {
      if (!out || cut) return;
      if (n + 1 < cap) out[n++] = c;
      else {
        cut = true;
        if (((unsigned char)c & 0xC0) == 0x80) {
          while (n && ((unsigned char)out[n - 1] & 0xC0) == 0x80) --n;
          if (n) --n;
        }
      }
    };
    for (;;) {
      int c = get();
      if (c < 0) return failed();
      if (c == '"') break;
      if (c != '\\') {
        high = 0;
        put(char(c));
        continue;
      }
      c = get();
      if (c != 'u') high = 0;
      if (c == 'u') {
        uint32_t u = 0;
        for (int i = 0; i < 4; ++i) {
          const int h = get();
          if (h < 0) return failed();
          u = u * 16 + (h <= '9' ? h - '0' : (h | 32) - 'a' + 10);
        }
        if (u >= 0xD800 && u < 0xDC00) { high = u; continue; }  // first half of a pair
        if (u >= 0xDC00 && u <= 0xDFFF) {
          if (!high) continue;
          u = 0x10000 + ((high - 0xD800) << 10) + (u - 0xDC00);
        }
        high = 0;
        if (u >= 0x10000) {
          put(char(0xF0 | (u >> 18)));
          put(char(0x80 | ((u >> 12) & 63)));
          put(char(0x80 | ((u >> 6) & 63)));
          put(char(0x80 | (u & 63)));
        } else if (u < 0x80) put(char(u));
        else if (u < 0x800) {
          put(char(0xC0 | (u >> 6)));
          put(char(0x80 | (u & 63)));
        } else {
          put(char(0xE0 | (u >> 12)));
          put(char(0x80 | ((u >> 6) & 63)));
          put(char(0x80 | (u & 63)));
        }
      } else if (c == 'n' || c == 't' || c == 'r' || c == 'b' || c == 'f') put(' ');
      else if (c >= 0) put(char(c));
    }
    if (out && cap) out[n] = 0;
    return true;
  }
  bool number(double &value) {
    char text[32];
    size_t n = 0;
    int c = next();
    while ((c >= '0' && c <= '9') || c == '-' || c == '+' || c == '.' || c == 'e' || c == 'E') {
      if (n + 1 < sizeof(text)) text[n++] = char(c);
      ++at_;
      c = peek();
    }
    if (!n) return failed();
    text[n] = 0;
    value = strtod(text, nullptr);
    return true;
  }
  bool skip() {
    const int c = next();
    if (c == '"') return string(nullptr, 0);
    if (c == '{' || c == '[') {
      int depth = 0;
      do {
        const int d = next();
        if (d < 0) return failed();
        if (d == '"') {
          if (!string(nullptr, 0)) return false;
          continue;
        }
        ++at_;
        if (d == '{' || d == '[') ++depth;
        else if (d == '}' || d == ']') --depth;
      } while (depth > 0);
      return true;
    }
    int d;
    while ((d = peek()) >= 0 && d != ',' && d != '}' && d != ']') ++at_;
    return d >= 0 || failed();
  }
  // Walks "{ key: value, ... }": returns true with the next key, false at the closing brace.
  bool key(char *out, size_t cap, bool &first) {
    if (take('}')) return false;
    if (!first && !take(',')) return failed();
    first = false;
    return string(out, cap) && (take(':') || failed());
  }
  bool item(bool &first) {  // the same for "[ ... ]"
    if (take(']')) return false;
    if (!first && !take(',')) return failed();
    first = false;
    return next() >= 0 || failed();
  }
  size_t total = 0;

 private:
  bool failed() {
    bad_ = true;
    return false;
  }
  File &file_;
  uint8_t *buffer_ = nullptr;
  size_t used_ = 0, at_ = 0;
  uint32_t blocks_ = 0;
  bool bad_ = false;
};

// ---- the block converter ------------------------------------------------------------------------
enum class Parse : uint8_t { Ok, Damaged, ServerError, Overflow, Aborted };

class Converter {
 public:
  Converter()
      : points_(kMaxPoints), rings_(kMaxFeatures * 2), features_(kMaxFeatures), names_(kMaxNameBytes), places_(kMaxPlaceBytes),
        element_(kMaxElementPoints), members_(4096), work_(kMaxElementPoints), clipA_(kMaxElementPoints), clipB_(kMaxElementPoints),
        keep_(kMaxElementPoints), stack_(kMaxElementPoints), out_(kMaxTileBytes) {}

  // Tiles of the block being built; places are only listed for points inside them.
  void setTiles(const Bounds *tiles, uint8_t count) {
    tiles_ = tiles;
    tileCount_ = count;
  }
  const char *places() const { return (const char *)places_.data; }
  uint32_t placeBytes() const { return places_.size; }
  uint32_t featureCount() const { return features_.size; }
  char remark[96] = {0};

  Parse parse(File &file, volatile bool *abort) {
    points_.clear();
    rings_.clear();
    features_.clear();
    names_.clear();
    places_.clear();
    remark[0] = 0;
    overflow_ = false;
    Reader in(file);
    bool sawElements = false, first = true;
    char key[24];
    if (!in.take('{')) return Parse::Damaged;
    while (in.key(key, sizeof(key), first)) {
      if (!strcmp(key, "elements")) {
        if (!in.take('[')) return Parse::Damaged;
        sawElements = true;
        bool firstElement = true;
        while (in.item(firstElement)) {
          if (abort && *abort) return Parse::Aborted;
          if (!element(in)) return overflow_ ? Parse::Overflow : Parse::Damaged;
          if (overflow_) return Parse::Overflow;
        }
      } else if (!strcmp(key, "remark")) {
        if (!in.string(remark, sizeof(remark))) return Parse::Damaged;
      } else if (!in.skip()) return Parse::Damaged;
    }
    if (!in.ok() || !sawElements) return Parse::Damaged;
    // A query that ran out of time or memory still answers 200 with part of the data.
    if (strstr(remark, "error")) return Parse::ServerError;
    return Parse::Ok;
  }

  // Writes one complete pack for a tile (possibly with no records) to `file`.
  Parse writeTile(const Bounds &tile, File &file) {
    out_.clear();
    uint32_t records = 0;
    for (uint8_t layer = 0; layer < 14; ++layer) {
      for (uint32_t i = 0; i < features_.size; ++i) {
        const Feature &f = features_.data[i];
        if (layerOf(f.type) != layer || !f.box.overlaps(tile)) continue;
        if (f.kind == uint8_t(GeometryKind::Point)) {
          const GeoPoint &p = points_.data[rings_.data[f.ring].start];
          if (tile.holds(p.latE6, p.lonE6)) record(f, names_.data + f.name, f.nameLen, &p, 1, 3, records);
        } else if (f.kind == uint8_t(GeometryKind::Line)) {
          line(f, tile, records);
        } else {
          polygon(f, tile, records);
        }
        if (out_.failed || clipA_.failed || clipB_.failed) return Parse::Overflow;
      }
      vTaskDelay(1);
    }
    uint8_t header[26];
    memcpy(header, "MPK2", 4);
    const uint16_t version = 2;
    memcpy(header + 4, &version, 2);
    memcpy(header + 6, &tile.minLat, 4);
    memcpy(header + 10, &tile.minLon, 4);
    memcpy(header + 14, &tile.maxLat, 4);
    memcpy(header + 18, &tile.maxLon, 4);
    memcpy(header + 22, &records, 4);
    if (file.write(header, 26) != 26) return Parse::Damaged;
    for (uint32_t done = 0; done < out_.size;) {
      const uint32_t chunk = out_.size - done > 4096 ? 4096 : out_.size - done;
      if (file.write(out_.data + done, chunk) != chunk) return Parse::Damaged;
      done += chunk;
    }
    return Parse::Ok;
  }

 private:
  bool full() {
    overflow_ = true;
    return false;
  }

  bool readTags(Reader &in, Tags &t) {
    if (!in.take('{')) return false;
    bool first = true;
    char k[24];
    while (in.key(k, sizeof(k), first)) {
      char *into = nullptr;
      size_t cap = 0;
      bool *flag = nullptr;
#define MAPGEN_TAG(tag, field) else if (!strcmp(k, tag)) { into = t.field; cap = sizeof(t.field); }
      if (false) {
      }
      MAPGEN_TAG("highway", highway)
      MAPGEN_TAG("railway", railway)
      MAPGEN_TAG("waterway", waterway)
      MAPGEN_TAG("water", water)
      MAPGEN_TAG("natural", natural)
      MAPGEN_TAG("leisure", leisure)
      MAPGEN_TAG("boundary", boundary)
      MAPGEN_TAG("landuse", landuse)
      MAPGEN_TAG("access", access)
      MAPGEN_TAG("amenity", amenity)
      MAPGEN_TAG("tourism", tourism)
      MAPGEN_TAG("ford", ford)
      MAPGEN_TAG("slope_class", slope)
      MAPGEN_TAG("type", type)
      MAPGEN_TAG("name", name)
      MAPGEN_TAG("ref", ref)
      else if (!strcmp(k, "building")) flag = &t.building;
      else if (!strcmp(k, "hazard")) flag = &t.hazard;
      else if (!strcmp(k, "avalanche")) flag = &t.avalanche;
      else if (!strcmp(k, "landslide")) flag = &t.landslide;
      else if (!strcmp(k, "burn_area")) flag = &t.burn;
#undef MAPGEN_TAG
      if (into) {
        if (!in.string(into, cap)) return false;
      } else {
        if (flag) *flag = true;
        if (!in.skip()) return false;
      }
    }
    return in.ok();
  }

  static GeoPoint geo(double lat, double lon) {
    return {(int32_t)llround(constrain(lat, -90.0, 90.0) * 1e6), (int32_t)llround(constrain(lon, -180.0, 180.0) * 1e6)};
  }
  bool addPoint(const GeoPoint &p) {
    if (element_.size && element_.size > runStart_) {
      const GeoPoint &last = element_.data[element_.size - 1];
      if (last.latE6 == p.latE6 && last.lonE6 == p.lonE6) return true;
    }
    return element_.push(p) || full();
  }
  // "[{lat,lon}, ...]" appended to element_ as one run.
  bool readGeometry(Reader &in) {
    runStart_ = element_.size;
    if (!in.take('[')) return false;
    bool first = true;
    while (in.item(first)) {
      if (in.next() != '{') {
        if (!in.skip()) return false;
        continue;
      }
      in.take('{');
      bool firstKey = true;
      char k[8];
      double lat = NAN, lon = NAN;
      while (in.key(k, sizeof(k), firstKey)) {
        if (!strcmp(k, "lat")) {
          if (!in.number(lat)) return false;
        } else if (!strcmp(k, "lon")) {
          if (!in.number(lon)) return false;
        } else if (!in.skip()) return false;
      }
      if (isfinite(lat) && isfinite(lon) && !addPoint(geo(lat, lon))) return false;
    }
    return in.ok();
  }
  bool readMembers(Reader &in) {
    if (!in.take('[')) return false;
    bool first = true;
    while (in.item(first)) {
      if (!in.take('{')) return false;
      bool firstKey = true, isWay = false, inner = false;
      char k[12], value[12];
      uint32_t start = element_.size, count = 0;
      while (in.key(k, sizeof(k), firstKey)) {
        if (!strcmp(k, "type")) {
          if (!in.string(value, sizeof(value))) return false;
          isWay = !strcmp(value, "way");
        } else if (!strcmp(k, "role")) {
          if (!in.string(value, sizeof(value))) return false;
          inner = !strcmp(value, "inner");
        } else if (!strcmp(k, "geometry")) {
          start = element_.size;
          if (!readGeometry(in)) return false;
          count = element_.size - start;
        } else if (!in.skip()) return false;
      }
      if (isWay && count >= 2) {
        if (!members_.push({start, count, inner})) return full();
      }
    }
    return in.ok();
  }

  bool element(Reader &in) {
    if (!in.take('{')) return false;
    element_.clear();
    members_.clear();
    Tags tags;
    tags.clear();
    char k[16], kind[12] = {0};
    double lat = NAN, lon = NAN;
    bool first = true;
    uint32_t wayCount = 0;
    while (in.key(k, sizeof(k), first)) {
      if (!strcmp(k, "type")) {
        if (!in.string(kind, sizeof(kind))) return false;
      } else if (!strcmp(k, "lat")) {
        if (!in.number(lat)) return false;
      } else if (!strcmp(k, "lon")) {
        if (!in.number(lon)) return false;
      } else if (!strcmp(k, "tags")) {
        if (!readTags(in, tags)) return false;
      } else if (!strcmp(k, "geometry")) {
        if (!readGeometry(in)) return false;
        wayCount = element_.size;
      } else if (!strcmp(k, "members")) {
        if (!readMembers(in)) return false;
      } else if (!in.skip()) return false;
    }
    if (!in.ok()) return false;
    if (!strcmp(kind, "node")) {
      const uint8_t type = typeOf(tags, true);
      if (!type || !isfinite(lat) || !isfinite(lon)) return true;
      const GeoPoint p = geo(lat, lon);
      return addPointFeature(type, tags, p);
    }
    if (!strcmp(kind, "way")) {
      if (wayCount < 2) return true;
      const uint8_t type = typeOf(tags, false);
      if (!type) return true;
      const bool closed = wayCount >= 4 && same(element_.data[0], element_.data[wayCount - 1]);
      if (closed && (type == 5 || type == 6 || type == 12 || type == 13)) {
        const Member ring = {0, wayCount, false};
        return addArea(type, tags, element_.data, &ring, 1);
      }
      return addLine(type, tags, element_.data, wayCount, true);
    }
    if (!strcmp(kind, "relation")) {
      if (!oneOf(tags.type, "multipolygon boundary")) return true;
      const uint8_t type = typeOf(tags, false);
      if (!type) return true;
      if (type == 5 || type == 6 || type == 12 || type == 13) return relationAreas(type, tags);
      bool listed = true;
      for (uint32_t i = 0; i < members_.size; ++i) {
        if (members_.data[i].inner) continue;
        if (!addLine(type, tags, element_.data + members_.data[i].start, members_.data[i].count, listed)) return false;
        listed = false;
      }
    }
    return true;
  }

  static bool same(const GeoPoint &a, const GeoPoint &b) { return a.latE6 == b.latE6 && a.lonE6 == b.lonE6; }

  // Joins relation member ways end to end into closed rings; open leftovers are dropped.
  bool stitch(bool inner, Pool<GeoPoint> &out, Pool<Member> &found) {
    for (uint32_t i = 0; i < members_.size; ++i) {
      Member &m = members_.data[i];
      if (m.inner != inner || !m.count) continue;
      const uint32_t start = out.size;
      if (!out.append(element_.data + m.start, m.count)) return full();
      m.count = 0;
      while (!same(out.data[start], out.data[out.size - 1])) {
        const GeoPoint end = out.data[out.size - 1];
        bool joined = false;
        for (uint32_t j = i + 1; j < members_.size; ++j) {
          Member &n = members_.data[j];
          if (n.inner != inner || !n.count) continue;
          const GeoPoint *p = element_.data + n.start;
          if (same(p[0], end)) {
            if (!out.append(p + 1, n.count - 1)) return full();
          } else if (same(p[n.count - 1], end)) {
            for (uint32_t q = n.count - 1; q-- > 0;)
              if (!out.push(p[q])) return full();
          } else continue;
          n.count = 0;
          joined = true;
          break;
        }
        if (!joined) break;
      }
      const uint32_t count = out.size - start;
      if (count >= 4 && same(out.data[start], out.data[out.size - 1])) {
        if (!found.push({start, count, inner})) return full();
      } else out.size = start;
    }
    return true;
  }

  static bool inside(const GeoPoint &p, const GeoPoint *ring, uint32_t count) {
    bool in = false;
    for (uint32_t i = 1; i < count; ++i) {
      const GeoPoint &a = ring[i - 1], &b = ring[i];
      if ((a.latE6 > p.latE6) != (b.latE6 > p.latE6)) {
        const double crossing = a.lonE6 + double(b.lonE6 - a.lonE6) * (double(p.latE6) - a.latE6) / (double(b.latE6) - a.latE6);
        if (p.lonE6 < crossing) in = !in;
      }
    }
    return in;
  }

  bool relationAreas(uint8_t type, const Tags &tags) {
    Pool<GeoPoint> joined(kMaxElementPoints);
    Pool<Member> found(1024), group(1024);
    if (!stitch(false, joined, found) || !stitch(true, joined, found)) return false;
    for (uint32_t i = 0; i < found.size; ++i) {
      const Member &outer = found.data[i];
      if (outer.inner) continue;
      group.clear();
      group.push(outer);
      for (uint32_t j = 0; j < found.size; ++j) {
        const Member &hole = found.data[j];
        if (hole.inner && inside(joined.data[hole.start], joined.data + outer.start, outer.count)) group.push(hole);
      }
      if (group.failed) return full();
      if (!addArea(type, tags, joined.data, group.data, group.size)) return false;
    }
    return true;
  }

  static GeoPoint representative(const GeoPoint *all, const Member *rings, uint32_t ringCount) {
    const GeoPoint *ring = all + rings[0].start;
    double area = 0, latSum = 0, lonSum = 0;
    for (uint32_t i = 1; i < rings[0].count; ++i) {
      const double ay = double(ring[i - 1].latE6) - ring[0].latE6, ax = double(ring[i - 1].lonE6) - ring[0].lonE6;
      const double by = double(ring[i].latE6) - ring[0].latE6, bx = double(ring[i].lonE6) - ring[0].lonE6;
      const double cross = ax * by - bx * ay;
      area += cross;
      latSum += (ay + by) * cross;
      lonSum += (ax + bx) * cross;
    }
    if (area != 0) {
      const GeoPoint c = {(int32_t)(ring[0].latE6 + latSum / (3 * area)), (int32_t)(ring[0].lonE6 + lonSum / (3 * area))};
      bool in = inside(c, ring, rings[0].count);
      for (uint32_t i = 1; in && i < ringCount; ++i) in = !inside(c, all + rings[i].start, rings[i].count);
      if (in) return c;
    }
    return ring[0];
  }

  static void grow(Bounds &b, const GeoPoint &p) {
    if (p.latE6 < b.minLat) b.minLat = p.latE6;
    if (p.latE6 > b.maxLat) b.maxLat = p.latE6;
    if (p.lonE6 < b.minLon) b.minLon = p.lonE6;
    if (p.lonE6 > b.maxLon) b.maxLon = p.lonE6;
  }
  static Bounds emptyBox() { return {INT32_MAX, INT32_MAX, INT32_MIN, INT32_MIN}; }
  bool touchesBlock(const Bounds &box) const {
    for (uint8_t i = 0; i < tileCount_; ++i)
      if (box.overlaps(tiles_[i])) return true;
    return false;
  }

  bool begin(Feature &f, uint8_t type, GeometryKind kind, const Tags &tags) {
    char name[48];
    featureName(tags, name);
    f = Feature{};
    f.type = type;
    f.kind = uint8_t(kind);
    f.nameLen = uint8_t(strlen(name));
    f.name = names_.size;
    f.ring = rings_.size;
    f.box = emptyBox();
    return !f.nameLen || names_.append(name, f.nameLen) || full();
  }

  void place(uint8_t type, const Tags &tags, const GeoPoint &p) {
    char name[48];
    featureName(tags, name);
    if (!name[0] || type == 7) return;
    bool wanted = false;
    for (uint8_t i = 0; i < tileCount_ && !wanted; ++i) wanted = tiles_[i].holds(p.latE6, p.lonE6);
    if (!wanted) return;
    char words[160] = {0}, keywords[80];
    size_t n = 0;
    const char *values[] = {tags.amenity, tags.tourism, tags.highway, tags.natural, tags.waterway,
                            tags.water,   tags.leisure, tags.landuse, tags.railway, tags.boundary, tags.ford};
    for (const char *v : values)
      if (*v && n + strlen(v) + 2 < sizeof(words)) n += snprintf(words + n, sizeof(words) - n, "%s%s", n ? " " : "", v);
    cleanText(words, keywords, 79);
    char line[200];
    const int length = snprintf(line, sizeof(line), "%s,%s,%ld,%ld,%s\n", name, typeName(type), (long)p.latE6, (long)p.lonE6, keywords);
    if (length > 0 && length < int(sizeof(line))) places_.append(line, uint32_t(length));
  }

  bool addPointFeature(uint8_t type, const Tags &tags, const GeoPoint &p) {
    Bounds box = {p.latE6, p.lonE6, p.latE6, p.lonE6};
    if (!touchesBlock(box)) return true;
    Feature f;
    if (!begin(f, type, GeometryKind::Point, tags)) return false;
    f.box = box;
    f.anchor = p;
    f.rings = 1;
    if (!rings_.push({points_.size, 1, 0}) || !points_.push(p) || !features_.push(f)) return full();
    place(type, tags, p);
    return true;
  }

  // Douglas-Peucker at 2 m; result goes to work_.
  bool simplify(const GeoPoint *p, uint32_t n) {
    work_.clear();
    if (n <= 2) return work_.append(p, n) || full();
    if (!keep_.reserve(n)) return full();
    memset(keep_.data, 0, n);
    keep_.data[0] = keep_.data[n - 1] = 1;
    const double scale = cos(p[0].latE6 * 1e-6 * 0.017453292519943295);
    const double limit = 18.0 * 18.0;  // 2 m in E6 degrees, squared
    stack_.clear();
    stack_.push({0, n - 1});
    while (stack_.size) {
      const Span s = stack_.data[--stack_.size];
      const double ax = p[s.a].lonE6 * scale, ay = p[s.a].latE6;
      const double dx = p[s.b].lonE6 * scale - ax, dy = p[s.b].latE6 - ay;
      const double length = dx * dx + dy * dy;
      double worst = limit;
      uint32_t far = 0;
      for (uint32_t i = s.a + 1; i < s.b; ++i) {
        const double px = p[i].lonE6 * scale - ax, py = p[i].latE6 - ay;
        const double along = length ? fmax(0.0, fmin(1.0, (px * dx + py * dy) / length)) : 0;
        const double ex = px - along * dx, ey = py - along * dy, d = ex * ex + ey * ey;
        if (d > worst) {
          worst = d;
          far = i;
        }
      }
      if (far) {
        keep_.data[far] = 1;
        if (!stack_.push({s.a, far}) || !stack_.push({far, s.b})) return full();
      }
    }
    for (uint32_t i = 0; i < n; ++i)
      if (keep_.data[i] && !work_.push(p[i])) return full();
    return true;
  }

  bool addLine(uint8_t type, const Tags &tags, const GeoPoint *p, uint32_t n, bool listed) {
    if (n < 2) return true;
    Bounds box = emptyBox();
    for (uint32_t i = 0; i < n; ++i) grow(box, p[i]);
    if (!touchesBlock(box)) return true;
    const GeoPoint middle = p[n / 2];
    if (!simplify(p, n)) return false;
    Feature f;
    if (!begin(f, type, GeometryKind::Line, tags)) return false;
    f.box = box;
    f.anchor = middle;
    f.rings = 1;
    if (!rings_.push({points_.size, work_.size, 0}) || !points_.append(work_.data, work_.size) || !features_.push(f)) return full();
    if (listed) place(type, tags, middle);
    return true;
  }

  bool addArea(uint8_t type, const Tags &tags, const GeoPoint *all, const Member *rings, uint32_t ringCount) {
    Bounds box = emptyBox();
    for (uint32_t i = 0; i < rings[0].count; ++i) grow(box, all[rings[0].start + i]);
    if (!touchesBlock(box)) return true;
    const GeoPoint anchor = representative(all, rings, ringCount);
    if (type == 13) return addPointFeature(type, tags, anchor);  // an amenity footprint is one pin
    Feature f;
    if (!begin(f, type, GeometryKind::Polygon, tags)) return false;
    f.box = box;
    f.anchor = anchor;
    f.rings = ringCount;
    for (uint32_t i = 0; i < ringCount; ++i) {
      if (!rings_.push({points_.size, rings[i].count, uint8_t(i > 0)}) || !points_.append(all + rings[i].start, rings[i].count)) return full();
    }
    if (!features_.push(f)) return full();
    place(type, tags, anchor);
    return true;
  }

  void record(const Feature &f, const char *name, uint8_t nameLen, const GeoPoint *p, uint16_t count, uint8_t flags, uint32_t &records) {
    const uint8_t head[6] = {f.type, zoomFor(f.type), uint8_t(count), nameLen, f.kind, flags};
    if (!out_.append(head, 6) || (nameLen && !out_.append((const uint8_t *)name, nameLen)) ||
        !out_.append((const uint8_t *)p, uint32_t(count) * sizeof(GeoPoint)))
      return;
    ++records;
  }

  // One clipped run of a line, split into records that share an endpoint.
  void flushLine(const Feature &f, uint32_t &records) {
    const uint32_t n = clipA_.size;
    if (n >= 2) {
      for (uint32_t start = 0; start < n - 1; start += kRecordPoints - 1) {
        const uint32_t count = n - start > kRecordPoints ? kRecordPoints : n - start;
        uint8_t flags = start ? 0 : FeatureStart;
        if (start + kRecordPoints >= n) flags |= FeatureEnd;
        record(f, names_.data + f.name, f.nameLen, clipA_.data + start, uint16_t(count), flags, records);
      }
    }
    clipA_.clear();
  }

  void line(const Feature &f, const Bounds &tile, uint32_t &records) {
    const Ring &r = rings_.data[f.ring];
    const GeoPoint *p = points_.data + r.start;
    clipA_.clear();
    for (uint32_t i = 1; i < r.count; ++i) {
      double aLat = p[i - 1].latE6, aLon = p[i - 1].lonE6, bLat = p[i].latE6, bLon = p[i].lonE6;
      if (!clipSegment(aLat, aLon, bLat, bLon, tile)) {
        flushLine(f, records);
        continue;
      }
      const GeoPoint a = {(int32_t)llround(aLat), (int32_t)llround(aLon)}, b = {(int32_t)llround(bLat), (int32_t)llround(bLon)};
      if (clipA_.size && !same(clipA_.data[clipA_.size - 1], a)) flushLine(f, records);
      if (!clipA_.size) clipA_.push(a);
      if (!same(clipA_.data[clipA_.size - 1], b)) clipA_.push(b);
    }
    flushLine(f, records);
  }

  // Sutherland-Hodgman against the tile. The result (closed) is left in clipA_.
  bool clipRing(const GeoPoint *p, uint32_t n, const Bounds &t) {
    clipA_.clear();
    if (!clipA_.append(p, n - 1)) return false;
    for (int edge = 0; edge < 4 && clipA_.size; ++edge) {
      clipB_.clear();
      const bool onLat = edge < 2;
      const int32_t limit = edge == 0 ? t.minLat : edge == 1 ? t.maxLat : edge == 2 ? t.minLon : t.maxLon;
      const bool keepAbove = edge == 0 || edge == 2;
      GeoPoint previous = clipA_.data[clipA_.size - 1];
      for (uint32_t i = 0; i < clipA_.size; ++i) {
        const GeoPoint current = clipA_.data[i];
        const int32_t pv = onLat ? previous.latE6 : previous.lonE6, cv = onLat ? current.latE6 : current.lonE6;
        const bool pIn = keepAbove ? pv >= limit : pv <= limit, cIn = keepAbove ? cv >= limit : cv <= limit;
        if (pIn != cIn) {
          const double s = (double(limit) - pv) / (double(cv) - pv);
          GeoPoint cut = {(int32_t)llround(previous.latE6 + s * (double(current.latE6) - previous.latE6)),
                          (int32_t)llround(previous.lonE6 + s * (double(current.lonE6) - previous.lonE6))};
          if (onLat) cut.latE6 = limit;
          else cut.lonE6 = limit;
          clipB_.push(cut);
        }
        if (cIn) clipB_.push(current);
        previous = current;
      }
      clipA_.clear();
      if (!clipA_.append(clipB_.data, clipB_.size)) return false;
    }
    if (clipA_.size < 3) return false;
    double area = 0;
    for (uint32_t i = 0; i < clipA_.size; ++i) {
      const GeoPoint &a = clipA_.data[i], &b = clipA_.data[(i + 1) % clipA_.size];
      area += (double(a.lonE6) - t.minLon) * (double(b.latE6) - t.minLat) - (double(b.lonE6) - t.minLon) * (double(a.latE6) - t.minLat);
    }
    if (fabs(area) < 4) return false;
    const GeoPoint start = clipA_.data[0];
    return clipA_.push(start);
  }

  void polygon(const Feature &f, const Bounds &tile, uint32_t &records) {
    uint32_t total = 0;
    for (uint32_t r = 0; r < f.rings; ++r) total += rings_.data[f.ring + r].count;
    const Ring &outer = rings_.data[f.ring];
    if (!clipRing(points_.data + outer.start, outer.count, tile)) return;  // does not reach this tile
    const bool clip = total > kMaxRingKept;
    // A clipped polygon is labelled only by the tile holding its anchor.
    const uint8_t nameLen = !clip || tile.holds(f.anchor.latE6, f.anchor.lonE6) ? f.nameLen : 0;
    uint32_t last = 0;  // index of the last ring that will be written
    for (uint32_t r = 1; r < f.rings; ++r) {
      const Ring &ring = rings_.data[f.ring + r];
      if (!clip || clipRing(points_.data + ring.start, ring.count, tile)) last = r;
    }
    for (uint32_t r = 0; r <= last; ++r) {
      const Ring &ring = rings_.data[f.ring + r];
      const GeoPoint *p = points_.data + ring.start;
      uint32_t n = ring.count;
      if (clip) {
        if (!clipRing(p, n, tile)) continue;
        p = clipA_.data;
        n = clipA_.size;
      }
      for (uint32_t start = 0; start < n - 1; start += kRecordPoints - 1) {
        const uint32_t count = n - start > kRecordPoints ? kRecordPoints : n - start;
        const bool end = start + kRecordPoints >= n;
        uint8_t flags = ring.hole ? RingHole : 0;
        if (!start) flags |= RingStart | (r ? 0 : FeatureStart);
        if (end) flags |= RingEnd | (r == last ? FeatureEnd : 0);
        record(f, names_.data + f.name, nameLen, p + start, uint16_t(count), flags, records);
      }
    }
  }

  struct Span {
    uint32_t a, b;
  };
  Pool<GeoPoint> points_;
  Pool<Ring> rings_;
  Pool<Feature> features_;
  Pool<char> names_, places_;
  Pool<GeoPoint> element_;
  Pool<Member> members_;
  Pool<GeoPoint> work_, clipA_, clipB_;
  Pool<uint8_t> keep_;
  Pool<Span> stack_;
  Pool<uint8_t> out_;
  const Bounds *tiles_ = nullptr;
  uint8_t tileCount_ = 0;
  uint32_t runStart_ = 0;
  bool overflow_ = false;
};
}  // namespace MapGen
