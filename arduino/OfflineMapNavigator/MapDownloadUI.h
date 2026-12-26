// Download maps (Settings > Apps > Maps, and the Maps sidebar). Included by
// OfflineMapNavigator.cpp after the drawing helpers. The engine is in MapDownload.h.

namespace mapdlui {
enum class View : uint8_t { Home, Nearby, Searching, Results, Grid, Confirm, Progress, Past };
enum class Kind : uint8_t { Nearby, City, Trail };
enum class Pending : uint8_t { None, Search, TrailLine, AreaName };

struct Hit {
  char name[40];
  char detail[56];
  char raw[80];  // the name exactly as OpenStreetMap spells it, for the trail query
  bool line;
  double lat, lon, s, n, w, e;
  uint32_t geomStart, geomCount;
};
constexpr uint8_t kMaxHits = 6;
constexpr uint8_t kMaxCells = 80;

// A finished or started download, listed under "Past downloads".
struct PastArea {
  char name[48];
  int32_t latE6, lonE6;
  uint32_t epoch;
  uint16_t spanKm, tiles;
  bool urban;
};
constexpr uint8_t kMaxPast = 40;
constexpr const char *kPast = "/maps/dl/history.csv";  // urban,latE6,lonE6,spanKm,tiles,epoch,name
constexpr const char *kPastNew = "/maps/dl/area.txt";  // the same line, until the first tiles are saved

struct State {
  View view = View::Home;
  Kind kind = Kind::Nearby;
  Pending pending = Pending::None;
  Page back = Page::Map;
  char query[48] = {0};
  const char *error = nullptr;
  Hit hits[kMaxHits];
  uint8_t hitCount = 0;
  // the chosen area
  char name[48] = {0};
  double s = 0, n = 0, w = 0, e = 0, lat = 0, lon = 0;
  uint8_t radiusKm = 5, bufferKm = 0;
  bool trail = false;
  bool cells[kMaxCells] = {false};
  uint8_t cols = 1, rows = 1;
  // confirm
  MapDl::Detail detail = MapDl::Detail::Standard;
  bool replace = false;
  uint16_t tiles = 0, onCard = 0;
  bool tooMany = false;
  float km = 2;
  uint32_t cardTiles = 0;
  MapDl::JobSummary saved{};
  bool cacheReleased = false;
  uint32_t drawn = 0;
  uint8_t pickedHit = 0;
  bool urban = false;       // town or city, otherwise trail or countryside
  bool areaPending = false;  // kPastNew has not been moved to the list yet
  PastArea past[kMaxPast];
  uint8_t pastCount = 0, pastOffset = 0;
};
State *s = nullptr;                   // PSRAM, created on first use
MapGen::Pool<float> *found = nullptr;  // outlines of the search results: lat,lon pairs, NAN = pen up
MapGen::Pool<float> *line = nullptr;   // outline or trail of the chosen area
constexpr uint32_t kSlots = 16384, kMaxCorridor = 6000;
MapDl::TileId *corridor = nullptr;     // tiles along a trail
uint16_t *slots = nullptr;             // hash of corridor entries (index + 1)
uint32_t corridorCount = 0;
bool longTrail = false;                // the trail has more tiles than fit in `corridor`

bool ensure() {
  if (s) return true;
  void *memory = heap_caps_malloc(sizeof(State), MALLOC_CAP_SPIRAM);
  if (!memory) return false;
  s = new (memory) State();
  corridor = (MapDl::TileId *)heap_caps_malloc(kMaxCorridor * sizeof(MapDl::TileId), MALLOC_CAP_SPIRAM);
  slots = (uint16_t *)heap_caps_malloc(kSlots * sizeof(uint16_t), MALLOC_CAP_SPIRAM);
  if (!corridor || !slots) {
    free(corridor);
    free(slots);
    free(memory);
    s = nullptr;
    return false;
  }
  found = new MapGen::Pool<float>(60000);
  line = new MapGen::Pool<float>(120000);
  MapDl::useBackup = preferences.getBool("mapRu", true);
  return true;
}

// ---- past downloads ---------------------------------------------------------------------------
bool parsePast(const char *line, PastArea &a) {
  unsigned urban, span, tiles;
  long lat, lon;
  unsigned long epoch;
  int at = 0;
  if (sscanf(line, "%u,%ld,%ld,%u,%u,%lu,%n", &urban, &lat, &lon, &span, &tiles, &epoch, &at) != 6 || !at || !line[at]) return false;
  if (labs(lat) > 90000000L || labs(lon) > 180000000L) return false;
  a = PastArea{};
  a.urban = urban; a.latE6 = lat; a.lonE6 = lon; a.spanKm = span; a.tiles = tiles; a.epoch = epoch;
  snprintf(a.name, sizeof(a.name), "%s", line + at);
  a.name[strcspn(a.name, "\r\n")] = 0;
  return a.name[0];
}
// Newest first. The same place downloaded again is listed once.
void loadPast() {
  s->pastCount = 0;
  size_t size = 0;
  char *text = sdReady ? MapDl::slurp(kPast, 32 * 1024, size) : nullptr;
  if (!text) return;
  char *end = text + size;
  while (end > text && s->pastCount < kMaxPast) {
    while (end > text && (end[-1] == '\n' || end[-1] == '\r')) *--end = 0;
    char *line = end;
    while (line > text && line[-1] != '\n') --line;
    PastArea &a = s->past[s->pastCount];
    if (line < end && parsePast(line, a)) {
      bool seen = false;
      for (uint8_t i = 0; i < s->pastCount && !seen; ++i) seen = !strcmp(s->past[i].name, a.name);
      if (!seen) ++s->pastCount;
    }
    end = line;
  }
  free(text);
}
void rememberArea() {  // when a download starts
  File f = SD.open(kPastNew, FILE_WRITE);
  if (!f) return;
  const time_t now = ::time(nullptr);
  const uint32_t epoch = now >= NetCheck::kMinValidTime ? uint32_t(now) : gpsNavigation.utcEpoch();
  const double span = s->kind == Kind::Nearby ? s->radiusKm * 2.0 : (s->n - s->s) * 111.32;
  f.printf("%u,%ld,%ld,%u,%u,%lu,%s\n", s->urban ? 1u : 0u, lround(s->lat * 1e6), lround(s->lon * 1e6), unsigned(constrain(span, 1.0, 500.0)),
           unsigned(s->tiles), (unsigned long)epoch, s->name);
  f.close();
  s->areaPending = true;
}
void listArea() {  // when its first tiles are on the card
  s->areaPending = false;
  size_t size = 0;
  char *text = MapDl::slurp(kPastNew, 256, size);
  if (!text) return;
  File f = SD.open(kPast, SD.exists(kPast) ? FILE_APPEND : FILE_WRITE);
  if (f) {
    const bool ok = MapDl::writeAll(f, text, size);
    f.close();
    if (ok) SD.remove(kPastNew);
  }
  free(text);
}

void refreshHome() {
  s->cardTiles = 0;
  if (!sdReady) return;
  MapDl::recover();
  MapDl::Coverage *coverage = new MapDl::Coverage();
  coverage->load();
  s->cardTiles = coverage->count();
  delete coverage;
  s->saved = MapDl::summary();
}
void open(Page returnTo) {
  if (!ensure()) {
    showNotice("Not enough memory");
    return;
  }
  s->back = returnTo;
  s->error = nullptr;
  s->view = MapDl::running() ? View::Progress : View::Home;
  if (!MapDl::running()) refreshHome();
  page = Page::MapDownload;
  screenDirty = true;
}
bool online() { return WifiLink::connected(); }

// ---- the tiles of the chosen area -------------------------------------------------------------
bool nearLine(const MapGen::Bounds &tile, double bufferKm) {
  const double scale = fmax(0.2, cos(tile.minLat * 1e-6 * 0.017453292519943295));
  const int32_t padLat = (int32_t)(bufferKm / 111.32 * 1e6), padLon = (int32_t)(bufferKm / (111.32 * scale) * 1e6);
  const MapGen::Bounds r = {tile.minLat - padLat, tile.minLon - padLon, tile.maxLat + padLat, tile.maxLon + padLon};
  for (uint32_t i = 3; i < line->size; i += 2) {
    const float aLat = line->data[i - 3], aLon = line->data[i - 2], bLat = line->data[i - 1], bLon = line->data[i];
    if (isnan(aLat) || isnan(bLat)) continue;
    double p = aLat * 1e6, q = aLon * 1e6, t = bLat * 1e6, u = bLon * 1e6;
    if (MapGen::clipSegment(p, q, t, u, r)) return true;
  }
  return false;
}
int cellOf(double lat, double lon) {
  if (lat < s->s || lat >= s->n || lon < s->w || lon >= s->e) return -1;
  const int row = min<int>(s->rows - 1, int((s->n - lat) / (s->n - s->s) * s->rows));
  const int col = min<int>(s->cols - 1, int((lon - s->w) / (s->e - s->w) * s->cols));
  return row * s->cols + col;
}
struct Ordered {
  MapDl::TileId id;
  float distance;
};
int cellNear(double lat, double lon) {  // like cellOf, pulling points just outside onto the edge
  return cellOf(constrain(lat, s->s, s->n - 1e-7), constrain(lon, s->w, s->e - 1e-7));
}
int cellOfTile(int32_t row, int32_t col) {
  const MapGen::Bounds b = MapGen::tileBounds(row, col, s->km);
  return cellNear((double(b.minLat) + b.maxLat) / 2e6, (double(b.minLon) + b.maxLon) / 2e6);
}
void addCorridor(int32_t row, int32_t col, bool picked) {
  uint32_t at = (uint32_t(row) * 73856093u ^ uint32_t(col) * 19349663u) & (kSlots - 1);
  while (slots[at]) {
    const MapDl::TileId &t = corridor[slots[at] - 1];
    if (t.row == row && t.col == col) return;
    at = (at + 1) & (kSlots - 1);
  }
  if (picked && !s->cells[cellOfTile(row, col)]) return;
  if (corridorCount >= kMaxCorridor) {
    if (!picked) {  // recount() collects the tiles again once squares are chosen
      longTrail = true;
      s->cells[cellOfTile(row, col)] = true;
    }
    return;
  }
  corridor[corridorCount] = {row, col};
  slots[at] = uint16_t(++corridorCount);
}
// Walks along the trail and collects the tiles within the chosen width of it. The cost
// follows the length of the trail, not the size of the box around it. `picked`: only in the chosen squares.
void buildCorridor(bool picked = false) {
  corridorCount = 0;
  memset(slots, 0, kSlots * sizeof(uint16_t));
  const float km = s->km;
  const double scale = fmax(0.2, cos(s->lat * 0.017453292519943295));
  const double padLat = (s->bufferKm + 0.05) / 111.32, padLon = padLat / scale;
  // What the step before collected in each row (rows repeat every 16; a step covers fewer). Most steps add nothing
  // new, and looking every tile up again took over a minute on a trail across several states (slow 64-bit math).
  struct Row { int32_t row, first, last; double lonStep; } rows[16];
  for (Row &r : rows) r.row = INT32_MIN;
  for (uint32_t i = 3; i < line->size; i += 2) {
    const float aLat = line->data[i - 3], aLon = line->data[i - 2], bLat = line->data[i - 1], bLon = line->data[i];
    if (isnan(aLat) || isnan(bLat)) continue;
    const double dy = (bLat - aLat) * 111.32, dx = (bLon - aLon) * 111.32 * scale;
    const int steps = 1 + int(sqrt(dx * dx + dy * dy) / 0.25);
    for (int step = 0; step <= steps; ++step) {
      const double lat = aLat + (bLat - aLat) * double(step) / steps, lon = aLon + (bLon - aLon) * double(step) / steps;
      const int32_t lastRow = MapGen::rowOf(lat + padLat, km);
      for (int32_t row = MapGen::rowOf(lat - padLat, km); row <= lastRow; ++row) {
        Row &r = rows[row & 15];
        if (r.row != row) r = {row, 0, -1, MapGen::lonStep(row, km)};
        const int32_t first = (int32_t)floor((lon - padLon) / r.lonStep), last = (int32_t)floor((lon + padLon) / r.lonStep);
        for (int32_t col = first; col <= last; ++col)
          if (col < r.first || col > r.last) addCorridor(row, col, picked);
        r.first = first;
        r.last = last;
      }
    }
    if ((i & 511) == 1) delay(0);
  }
}
// Walks the tiles of the area. Fills `out` (when given) up to kMaxTiles; returns how many there are.
uint32_t walkTiles(Ordered *out) {
  const float km = s->km;
  double atLat = s->lat, atLon = s->lon;
  if (s->kind != Kind::Nearby) {
    if (gpsHasFix && !gpsPositionRejected) {
      const GeoPoint g = gpsNavigation.position();
      if (cellOf(g.latE6 / 1e6, g.lonE6 / 1e6) >= 0) {
        atLat = g.latE6 / 1e6;
        atLon = g.lonE6 / 1e6;
      }
    }
  }
  const double scale = fmax(0.2, cos(s->lat * 0.017453292519943295));
  uint32_t count = 0;
  auto add = [&](int32_t row, int32_t col, double lat, double lon) {
    const double dy = (lat - atLat) * 111.32, dx = (lon - atLon) * 111.32 * scale;
    if (out && count < MapDl::kMaxTiles) out[count] = {{row, col}, float(dx * dx + dy * dy)};
    ++count;
  };
  if (s->trail) {
    for (uint32_t i = 0; i < corridorCount; ++i) {
      const MapGen::Bounds b = MapGen::tileBounds(corridor[i].row, corridor[i].col, km);
      const double lat = (double(b.minLat) + b.maxLat) / 2e6, lon = (double(b.minLon) + b.maxLon) / 2e6;
      if (s->cells[cellNear(lat, lon)]) add(corridor[i].row, corridor[i].col, lat, lon);
    }
    return count;
  }
  const int32_t firstRow = MapGen::rowOf(s->s, km), lastRow = MapGen::rowOf(s->n, km);
  for (int32_t row = firstRow; row <= lastRow && count <= 20000; ++row) {
    const int32_t first = MapGen::colOf(s->w, row, km), last = MapGen::colOf(s->e, row, km);
    for (int32_t col = first; col <= last && count <= 20000; ++col) {
      const MapGen::Bounds b = MapGen::tileBounds(row, col, km);
      const double lat = (double(b.minLat) + b.maxLat) / 2e6, lon = (double(b.minLon) + b.maxLon) / 2e6;
      if (s->kind == Kind::Nearby) {
        const double dy = (lat - s->lat) * 111.32, dx = (lon - s->lon) * 111.32 * scale;
        if (sqrt(dx * dx + dy * dy) > s->radiusKm + km * 0.5) continue;
      } else {
        const int cell = cellOf(lat, lon);
        if (cell < 0 || !s->cells[cell]) continue;
      }
      add(row, col, lat, lon);
    }
    delay(0);
  }
  return count;
}
void recount() {
  if (s->trail && longTrail) buildCorridor(true);
  const uint32_t n = walkTiles(nullptr);
  s->tooMany = n > MapDl::kMaxTiles;
  s->tiles = uint16_t(min<uint32_t>(n, 60000));
}

// Lays the selection grid over s->s..s->n, s->w..s->e.
void makeGrid() {
  const double scale = fmax(0.2, cos(s->lat * 0.017453292519943295));
  const double minLat = 4.0 / 111.32, minLon = 4.0 / (111.32 * scale);
  if (s->n - s->s < minLat) {
    const double mid = (s->n + s->s) / 2;
    s->s = mid - minLat / 2;
    s->n = mid + minLat / 2;
  }
  if (s->e - s->w < minLon) {
    const double mid = (s->e + s->w) / 2;
    s->w = mid - minLon / 2;
    s->e = mid + minLon / 2;
  }
  const double tall = (s->n - s->s) * 111.32 / s->km, wide = (s->e - s->w) * 111.32 * scale / s->km;
  const int maxCols = isPortrait() ? 8 : 12, maxRows = isPortrait() ? 10 : 6;
  int k = 1;
  while (ceil(tall / k - 0.01) > maxRows || ceil(wide / k - 0.01) > maxCols) ++k;
  s->rows = uint8_t(max(1.0, ceil(tall / k - 0.01)));
  s->cols = uint8_t(max(1.0, ceil(wide / k - 0.01)));
}
// Squares the outline covers (areas) or the trail passes (trails).
void preselect() {
  for (int i = 0; i < kMaxCells; ++i) s->cells[i] = false;
  if (s->trail) {  // every square that holds part of the corridor
    longTrail = false;
    buildCorridor();
    for (uint32_t i = 0; i < corridorCount; ++i) s->cells[cellOfTile(corridor[i].row, corridor[i].col)] = true;
    return;
  }
  const int total = s->rows * s->cols;
  const double cellLat = (s->n - s->s) / s->rows, cellLon = (s->e - s->w) / s->cols;
  for (int i = 0; i < total; ++i) {
    const double top = s->n - (i / s->cols) * cellLat, left = s->w + (i % s->cols) * cellLon;
    if (!line->size) {
      s->cells[i] = true;
      continue;
    }
    const MapGen::Bounds b = {(int32_t)((top - cellLat) * 1e6), (int32_t)(left * 1e6), (int32_t)(top * 1e6), (int32_t)((left + cellLon) * 1e6)};
    if (nearLine(b, 0)) {
      s->cells[i] = true;
      continue;
    }
    const double lat = top - cellLat / 2, lon = left + cellLon / 2;
    bool in = false;
    for (uint32_t p = 3; p < line->size; p += 2) {
      const float aLat = line->data[p - 3], aLon = line->data[p - 2], bLat = line->data[p - 1], bLon = line->data[p];
      if (isnan(aLat) || isnan(bLat)) continue;
      if ((aLat > lat) != (bLat > lat) && lon < aLon + (bLon - aLon) * (lat - aLat) / (bLat - aLat)) in = !in;
    }
    s->cells[i] = in;
  }
}
void trailBox() {
  double so = 90, no = -90, we = 180, ea = -180;
  for (uint32_t i = 0; i + 1 < line->size; i += 2) {
    if (isnan(line->data[i])) continue;
    so = fmin(so, line->data[i]);
    no = fmax(no, line->data[i]);
    we = fmin(we, line->data[i + 1]);
    ea = fmax(ea, line->data[i + 1]);
  }
  if (so > no) return;
  const double scale = fmax(0.2, cos(so * 0.017453292519943295)), pad = s->bufferKm + 1.0;
  s->s = so - pad / 111.32;
  s->n = no + pad / 111.32;
  s->w = we - pad / (111.32 * scale);
  s->e = ea + pad / (111.32 * scale);
}
void showGrid() {
  makeGrid();
  preselect();
  recount();
  if (s->tooMany) {
    for (int i = 0; i < kMaxCells; ++i) s->cells[i] = false;
    recount();
    s->error = "Large area: tap the squares you want";
  }
  s->view = View::Grid;
}

// ---- online search ----------------------------------------------------------------------------
void showConfirm();
void copyRaw(char *out, size_t size, const char *from) {  // a JSON string body
  size_t n = 0;
  while (*from && *from != '"' && n + 1 < size) {
    if (*from == '\\' && from[1]) ++from;
    out[n++] = *from++;
  }
  out[n] = 0;
}
// Every [lon,lat] pair of a GeoJSON "coordinates" value; a NAN pair marks the end of a ring.
void readOutline(const char *p, const char *end) {
  while (p && p < end) {
    p = strchr(p, '[');
    if (!p || p >= end) break;
    ++p;
    if (*p != '-' && !isdigit((unsigned char)*p)) continue;
    char *after = nullptr;
    const double lon = strtod(p, &after);
    if (!after || *after != ',') continue;
    const double lat = strtod(after + 1, &after);
    if (!after || *after != ']') continue;
    found->push(float(lat));
    found->push(float(lon));
    p = after + 1;
    if (*p == ']') {
      found->push(NAN);
      found->push(NAN);
    }
  }
}
void parseHits(const char *text, const char *textEnd) {
  s->hitCount = 0;
  found->clear();
  const char *p = strstr(text, "{\"place_id\":");
  while (p && s->hitCount < kMaxHits) {
    const char *next = strstr(p + 12, "{\"place_id\":");
    const char *end = next ? next : textEnd;
    const char *lat = WeatherData::findIn(p, end, "\"lat\":\"");
    const char *lon = WeatherData::findIn(p, end, "\"lon\":\"");
    const char *display = WeatherData::findIn(p, end, "\"display_name\":\"");
    const char *box = WeatherData::findIn(p, end, "\"boundingbox\":[\"");
    if (lat && lon && display && box) {
      Hit &h = s->hits[s->hitCount];
      memset(&h, 0, sizeof(h));
      h.lat = atof(lat + 7);
      h.lon = atof(lon + 7);
      const char *q = box + 16;
      double v[4];
      int got = 0;
      while (got < 4 && q) {
        v[got++] = atof(q);
        if (got < 4) {
          q = strstr(q, ",\"");
          if (q) q += 2;
        }
      }
      if (got == 4) {
        h.s = v[0];
        h.n = v[1];
        h.w = v[2];
        h.e = v[3];
        char full[160];
        WeatherData::copyAscii(full, sizeof(full), display + 16);
        const char *name = WeatherData::findIn(p, end, "\"name\":\"");
        if (name) {
          WeatherData::copyAscii(h.name, sizeof(h.name), name + 8);
          copyRaw(h.raw, sizeof(h.raw), name + 8);
        }
        if (!h.name[0]) snprintf(h.name, sizeof(h.name), "%.*s", int(strcspn(full, ",")), full);
        const char *rest = strchr(full, ',');
        rest = rest ? rest + 1 : "";
        while (*rest == ' ') ++rest;
        const char *type = WeatherData::findIn(p, end, "\"type\":\"");
        char kind[20] = {0};
        if (type) WeatherData::copyAscii(kind, sizeof(kind), type + 8);
        snprintf(h.detail, sizeof(h.detail), "%s%s%s", kind, kind[0] ? " - " : "", rest);
        h.geomStart = found->size;
        const char *shape = WeatherData::findIn(p, end, "\"geojson\":");
        if (shape) {
          h.line = WeatherData::findIn(shape, end, "LineString\"") != nullptr;
          const char *coordinates = WeatherData::findIn(shape, end, "\"coordinates\":");
          if (coordinates && !WeatherData::findIn(shape, end, "\"Point\"")) readOutline(coordinates + 14, end);
        }
        h.geomCount = found->size - h.geomStart;
        if (fabs(h.lat) <= 90 && fabs(h.lon) <= 180 && h.s <= h.n && h.w <= h.e) ++s->hitCount;
      }
    }
    p = next;
  }
}
void encode(const char *in, char *out, size_t size) {
  size_t n = 0;
  for (const unsigned char *p = (const unsigned char *)in; *p && n + 4 < size; ++p) {
    if (isalnum(*p)) out[n++] = char(*p);
    else n += snprintf(out + n, size - n, "%%%02X", *p);
  }
  out[n] = 0;
}
void runSearch() {
  s->hitCount = 0;
  s->error = nullptr;
  s->view = View::Results;
  if (!sdReady) {
    s->error = "SD card required";
    return;
  }
  if (!online()) {
    s->error = "Join a Wi-Fi network first";
    return;
  }
  MapDl::ensureFolders();
  NetFetch::Scratch scratch(600);  // the loop stack is only 8 KB and TLS needs most of it
  if (!scratch.data) {
    s->error = "Not enough memory";
    return;
  }
  char *encoded = (char *)scratch.data, *url = encoded + 160;
  encode(s->query, encoded, 160);
  const GeoPoint at = displayedPosition();
  const float cLat = roundf(at.latE6 / 5e5f) / 2, cLon = roundf(at.lonE6 / 5e5f) / 2;  // only a rough area is sent
  snprintf(url, 420,
           "https://nominatim.openstreetmap.org/search?q=%s&format=jsonv2&limit=%u&polygon_geojson=1&polygon_threshold=0.002%s"
           "&viewbox=%.1f,%.1f,%.1f,%.1f&bounded=0",
           encoded, unsigned(kMaxHits), s->kind == Kind::City ? "&featureType=settlement" : "", cLon - 1, cLat + 1, cLon + 1, cLat - 1);
  const NetFetch::Outcome o = NetFetch::download(url, "/maps/dl/search.json", 700 * 1024, sdReady, MapDl::kUserAgent, 20000);
  if (o.result != NetFetch::Result::Ok) {
    s->error = "Search failed. Check Wi-Fi and try again.";
    return;
  }
  size_t size = 0;
  char *text = MapDl::slurp("/maps/dl/search.json", 700 * 1024, size);
  SD.remove("/maps/dl/search.json");
  if (!text) {
    s->error = "Search results could not be read";
    return;
  }
  parseHits(text, text + size);
  free(text);
  if (!s->hitCount) s->error = "Nothing found. Try another spelling.";
}
// Names the nearby area after the town or county around it. Only a rough position (about 1 km) is sent.
void nameNearby() {
  s->view = View::Searching;
  if (online() && sdReady) {
    MapDl::ensureFolders();
    NetFetch::Scratch scratch(200);
    if (scratch.data) {
      char *url = (char *)scratch.data;
      snprintf(url, 200, "https://nominatim.openstreetmap.org/reverse?lat=%.2f&lon=%.2f&format=jsonv2&zoom=12&addressdetails=1", s->lat, s->lon);
      const NetFetch::Outcome o = NetFetch::download(url, "/maps/dl/area.json", 32 * 1024, sdReady, MapDl::kUserAgent, 6000);
      size_t size = 0;
      char *text = o.result == NetFetch::Result::Ok ? MapDl::slurp("/maps/dl/area.json", 32 * 1024, size) : nullptr;
      SD.remove("/maps/dl/area.json");
      if (text) {
        const char *end = text + size, *address = WeatherData::findIn(text, end, "\"address\":{");
        auto field = [&](const char *key, char *out, size_t n) {
          char pattern[24];
          snprintf(pattern, sizeof(pattern), "\"%s\":\"", key);
          const char *p = address ? WeatherData::findIn(address, end, pattern) : nullptr;
          out[0] = 0;
          if (p) WeatherData::copyAscii(out, n, p + strlen(pattern));
          return out[0] != 0;
        };
        char place[32], wider[32];
        s->urban = field("city", place, sizeof(place)) || field("town", place, sizeof(place)) || field("village", place, sizeof(place));
        if (!place[0]) field("municipality", place, sizeof(place));
        if (!field("county", wider, sizeof(wider))) field("state", wider, sizeof(wider));
        if (place[0] && wider[0] && strcmp(place, wider)) snprintf(s->name, sizeof(s->name), "%.24s, %.20s", place, wider);
        else if (place[0] || wider[0]) snprintf(s->name, sizeof(s->name), "%s", place[0] ? place : wider);
        free(text);
      }
    }
  }
  showConfirm();
}
// Nominatim returns one piece of a trail; Overpass has every piece with the same name nearby.
bool wholeTrail(const Hit &h) {
  if (!h.raw[0]) return false;
  NetFetch::Scratch scratch(170 + 640 + 2200);  // too big for the loop stack beside TLS
  if (!scratch.data) return false;
  char *name = (char *)scratch.data, *query = name + 170, *url = query + 640;
  size_t n = 0;
  for (const char *p = h.raw; *p && n + 2 < 170; ++p) {
    if (*p == '"' || *p == '\\') name[n++] = '\\';
    name[n++] = *p;
  }
  name[n] = 0;
  snprintf(query, 640,
           "[out:json][timeout:40];(way[\"name\"=\"%s\"](around:30000,%.4f,%.4f);"
           "relation[\"route\"~\"^(hiking|foot|bicycle|mtb)$\"][\"name\"=\"%s\"](around:30000,%.4f,%.4f););out geom;",
           name, h.lat, h.lon, name, h.lat, h.lon);
  NetFetch::Outcome o;
  for (uint8_t attempt = 0; attempt < 4; ++attempt) {  // the public server is often "at capacity" for a moment
    const char *server = MapDl::kServers[MapDl::useBackup && (attempt & 1) ? MapDl::kBackupServer : 0];
    const int used = snprintf(url, 2200, "%s?data=", server);
    encode(query, url + used, 2200 - used);
    o = NetFetch::download(url, "/maps/dl/trail.json", 3 * 1024 * 1024, sdReady, MapDl::kUserAgent, 50000);
    Serial.printf("[MAPDL] trail line: %s code=%d bytes=%u\n", NetFetch::resultText(o.result), o.code, unsigned(o.bytes));
    if (o.result == NetFetch::Result::Ok || o.result == NetFetch::Result::NoWifi || o.result == NetFetch::Result::NoSd) break;
    delay(2000);
  }
  if (o.result != NetFetch::Result::Ok) return false;
  size_t size = 0;
  char *text = MapDl::slurp("/maps/dl/trail.json", 3 * 1024 * 1024, size);
  SD.remove("/maps/dl/trail.json");
  if (!text) return false;
  line->clear();
  const char *p = text;
  while ((p = strstr(p, "\"geometry\":"))) {
    p += 11;
    const char *end = strchr(p, ']');
    if (!end) break;
    uint32_t added = 0;
    while ((p = strstr(p, "\"lat\":")) && p < end) {
      const double lat = atof(p + 6);
      const char *q = strstr(p, "\"lon\":");
      if (!q || q > end) break;
      const double lon = atof(q + 6);
      p = q + 6;
      // Points closer than about 50 m to the last one kept add nothing at this scale.
      if (added && fabs(lat - line->data[line->size - 2]) < 0.00045 && fabs(lon - line->data[line->size - 1]) < 0.00055) continue;
      line->push(float(lat));
      line->push(float(lon));
      ++added;
    }
    if (added) {
      line->push(NAN);
      line->push(NAN);
    }
    p = end;
    delay(0);
  }
  free(text);
  Serial.printf("[MAPDL] trail line: %lu points\n", (unsigned long)line->size / 2);
  return line->size >= 4;
}
void useHit(const Hit &h) {
  snprintf(s->name, sizeof(s->name), "%s", h.name);
  s->urban = s->kind == Kind::City;
  s->lat = h.lat;
  s->lon = h.lon;
  s->s = h.s;
  s->n = h.n;
  s->w = h.w;
  s->e = h.e;
  if (!s->trail) {
    line->clear();
    if (h.geomCount) line->append(found->data + h.geomStart, h.geomCount);
  }
}
void trailLine() {  // pending after a trail result was tapped; the hit index is in s->pickedHit
  const Hit &h = s->hits[s->pickedHit];
  s->trail = true;
  s->bufferKm = 0;
  useHit(h);
  if (!wholeTrail(h)) {
    line->clear();
    if (h.geomCount) line->append(found->data + h.geomStart, h.geomCount);
    showNotice("Using the part the search returned");
  }
  if (line->size < 4) s->trail = false;
  else trailBox();
  s->km = MapDl::cardTileKm();
  showGrid();
}
void pickHit(uint8_t i) {
  if (i >= s->hitCount) return;
  const Hit &h = s->hits[i];
  s->error = nullptr;
  if (s->kind == Kind::Trail && h.line) {
    s->pickedHit = i;
    s->pending = Pending::TrailLine;
    s->view = View::Searching;
    return;
  }
  s->trail = false;
  useHit(h);
  s->km = MapDl::cardTileKm();
  showGrid();
}
void startNearby(uint8_t km, const GeoPoint &at) {
  s->kind = Kind::Nearby;
  s->trail = false;
  s->radiusKm = km;
  s->lat = at.latE6 / 1e6;
  s->lon = at.lonE6 / 1e6;
  const double scale = fmax(0.2, cos(s->lat * 0.017453292519943295)), pad = km + 2.0;
  s->s = s->lat - pad / 111.32;
  s->n = s->lat + pad / 111.32;
  s->w = s->lon - pad / (111.32 * scale);
  s->e = s->lon + pad / (111.32 * scale);
  s->urban = false;
  snprintf(s->name, sizeof(s->name), "Area at %.2f, %.2f", s->lat, s->lon);  // used when no name is found
}
void showConfirm() {
  s->km = MapDl::cardTileKm();
  recount();
  s->onCard = 0;
  Ordered *list = (Ordered *)heap_caps_malloc(MapDl::kMaxTiles * sizeof(Ordered), MALLOC_CAP_SPIRAM);
  if (list) {
    const uint32_t n = min<uint32_t>(walkTiles(list), MapDl::kMaxTiles);
    MapDl::Coverage *coverage = new MapDl::Coverage();
    coverage->load();
    for (uint32_t i = 0; i < n; ++i)
      if (coverage->covers(list[i].id.row, list[i].id.col, s->km)) ++s->onCard;
    delete coverage;
    free(list);
  }
  s->error = nullptr;
  s->view = View::Confirm;
}
void releaseCache() {
  if (s->cacheReleased) return;
  ::search.cancel();
  maps.enableCache(0);  // the converter needs the PSRAM
  s->cacheReleased = true;
}
bool beginDownload() {
  if (!sdReady) {
    s->error = "SD card required";
    return false;
  }
  if (!online()) {
    s->error = "Join a Wi-Fi network first";
    return false;
  }
  if (s->tooMany || !s->tiles) {
    s->error = s->tooMany ? "Too large: choose a smaller area" : "Nothing selected";
    return false;
  }
  Ordered *list = (Ordered *)heap_caps_malloc(MapDl::kMaxTiles * sizeof(Ordered), MALLOC_CAP_SPIRAM);
  MapDl::TileId *ids = (MapDl::TileId *)heap_caps_malloc(MapDl::kMaxTiles * sizeof(MapDl::TileId), MALLOC_CAP_SPIRAM);
  bool ok = list && ids;
  if (ok) {
    const uint32_t n = min<uint32_t>(walkTiles(list), MapDl::kMaxTiles);
    qsort(list, n, sizeof(Ordered), [](const void *a, const void *b) {
      const float x = ((const Ordered *)a)->distance, y = ((const Ordered *)b)->distance;
      return x < y ? -1 : x > y ? 1 : 0;
    });
    for (uint32_t i = 0; i < n; ++i) ids[i] = list[i].id;
    releaseCache();
    ok = MapDl::start(s->name, s->detail, s->replace, s->km, ids, uint16_t(n));
    if (ok) rememberArea();
    else s->error = MapDl::status;
  } else s->error = "Not enough memory";
  free(list);
  free(ids);
  if (ok) s->view = View::Progress;
  return ok;
}
bool resumeDownload() {
  if (!online()) {
    showNotice("Join a Wi-Fi network first");
    return false;
  }
  releaseCache();
  s->areaPending = true;
  if (!MapDl::resume()) {
    showNotice(MapDl::status);
    return false;
  }
  s->view = View::Progress;
  return true;
}

// ---- drawing ----------------------------------------------------------------------------------
void header(const char *title) {
  tft.fillScreen(C_BG);
  backButton(s->view == View::Home && s->back == Page::Map ? "Map" : "Back");
  headerTitle(title);
}
void text(const char *value, int y, uint16_t color, uint8_t font = 2) {
  tft.setTextColor(color, C_BG);
  drawFittedText(value, 12, y, screenWidth() - 24, font);
}
// The rows of the first page: one column in portrait, two in landscape.
enum HomeRow : uint8_t { RowNearby, RowCity, RowTrail, RowPast, RowResume, RowDiscard, RowWifi, RowBackup, kHomeRows };
struct Cell { int x, y, w, h; };
Cell homeCell(uint8_t row) {
  if ((row == RowResume || row == RowDiscard) && !s->saved.present) return {};
  if (row == RowWifi && online()) return {};
  if (row == RowBackup) row = kHomeRows;
  uint8_t slot = min<uint8_t>(row, 4);  // resume and discard share a place
  if (row > RowDiscard) slot += (s->saved.present ? 1 : 0) + (row == kHomeRows && !online() ? 1 : 0);
  const int W = screenWidth(), cols = isPortrait() ? 1 : 2, w = (W - 20 - 8 * (cols - 1)) / cols, step = isPortrait() ? 52 : 44;
  Cell c{10 + (slot % cols) * (w + 8), 68 + (slot / cols) * step, w, step - 6};
  if (row == RowResume) c.w -= 92;
  if (row == RowDiscard) { c.x += c.w - 84; c.w = 84; }
  if (row == kHomeRows) {  // the switch is always as wide as the screen
    c.x = 10; c.w = W - 20; c.h = listRowHeight();
    if (slot % cols) c.y += step;
  }
  return c;
}
void renderHome() {
  header("Download maps");
  char label[96];
  if (!sdReady) {
    text("SD card required", 54, C_ALERT);
    return;
  }
  snprintf(label, sizeof(label), "%lu tiles on the card. Wi-Fi %s.", (unsigned long)s->cardTiles, online() ? "connected" : "not connected");
  text(label, 48, C_MUTED);
  static const char *const names[] = {"Nearby area", "City or town", "Trail or park", "Past downloads"};
  for (uint8_t i = 0; i < 4; ++i) { const Cell c = homeCell(i); roundedButton(c.x, c.y, c.w, c.h, names[i]); }
  if (s->saved.present) {
    snprintf(label, sizeof(label), "Resume %s", s->saved.name);
    const Cell r = homeCell(RowResume), d = homeCell(RowDiscard);
    roundedButton(r.x, r.y, r.w, r.h, "", C_BLUE);
    tft.setTextColor(inkOn(C_BLUE), C_BLUE);
    drawFittedText(label, r.x + 10, r.y + (r.h - 16) / 2, r.w - 20, 2);
    roundedButton(d.x, d.y, d.w, d.h, "Discard");
  }
  if (!online()) { const Cell c = homeCell(RowWifi); roundedButton(c.x, c.y, c.w, c.h, "Wi-Fi settings"); }
  const Cell b = homeCell(RowBackup);
  toggleRow(b.y, "Backup server: maps.mail.ru", MapDl::useBackup);
  if (isPortrait()) {
    text("Run by VK in Russia. It sees your download areas", b.y + b.h + 2, C_MUTED, 1);
    text("when the main OpenStreetMap server is busy.", b.y + b.h + 14, C_MUTED, 1);
  }
}
void drawHouse(int cx, int cy, uint16_t ink, uint16_t back) {
  tft.fillTriangle(cx - 12, cy, cx + 12, cy, cx, cy - 11, ink);
  tft.fillRect(cx - 8, cy, 17, 10, ink);
  tft.fillRect(cx - 2, cy + 3, 5, 7, back);
}
void drawTree(int cx, int cy, uint16_t ink, uint16_t trunk) {
  tft.fillRect(cx - 2, cy + 6, 5, 6, trunk);
  tft.fillTriangle(cx - 11, cy + 6, cx + 11, cy + 6, cx, cy - 5, ink);
  tft.fillTriangle(cx - 8, cy - 1, cx + 8, cy - 1, cx, cy - 12, ink);
}
constexpr int kPastTop = 50;
uint8_t pastRows() { return max(1, (screenHeight() - (scrollLists ? 36 : 56) - kPastTop) / 52); }
void renderPast() {
  header("Past downloads");
  if (!s->pastCount) {
    text(sdReady ? "No downloads listed yet." : "SD card required", 60, C_TEXT);
    if (sdReady) text("New downloads are added here from now on.", 82, C_MUTED);
    return;
  }
  const int W = screenWidth();
  listPagerSized(s->pastOffset, s->pastCount, pastRows());
  for (uint8_t i = 0; i < pastRows() && s->pastOffset + i < s->pastCount; ++i) {
    const PastArea &a = s->past[s->pastOffset + i];
    const int y = kPastTop + i * 52;
    cardBox(10, y, W - 20, 48, C_CARD);
    if (a.urban) drawHouse(32, y + 24, C_BLUE, C_CARD); else drawTree(32, y + 24, C_GOOD, C_MUTED);
    tft.setTextColor(C_TEXT, C_CARD);
    drawFittedText(a.name, 56, y + 7, W - 76, 2);
    char when[24] = "", line[56];
    if (a.epoch > 1600000000UL) {
      const time_t t = time_t(a.epoch) + utcOffsetMinutes * 60;  // the date where the person is
      struct tm parts;
      gmtime_r(&t, &parts);
      strftime(when, sizeof(when), "%b %d, %Y  ", &parts);
    }
    snprintf(line, sizeof(line), "%s%u tiles", when, unsigned(a.tiles));
    tft.setTextColor(C_MUTED, C_CARD);
    tft.drawString(line, 56, y + 30, 1);
  }
}
// Radius choices are whole numbers in the user's own unit.
constexpr uint8_t kRadiusKm[4] = {3, 5, 10, 20};
void kmLabel(double km, char *out, size_t size) {
  const double v = imperialUnits ? km * 0.621371 : km;
  snprintf(out, size, v > 0 && v < 1 ? "%.1f %s" : "%.0f %s", v, imperialUnits ? "mi" : "km");
}
void renderNearby() {
  header("Nearby area");
  const int W = screenWidth(), bw = (W - 50) / 4;
  text(gpsHasFix && !gpsPositionRejected ? "Around your GPS position" : hasAcceptedGpsPoint ? "Around your last GPS position" : "Around the center of the map", 50, C_TEXT);
  text("Radius:", 76, C_MUTED);
  for (int i = 0; i < 4; ++i) {
    char label[10];
    kmLabel(kRadiusKm[i], label, sizeof(label));
    roundedButton(10 + i * (bw + 10), 100, bw, 44, label, s->radiusKm == kRadiusKm[i] ? C_BLUE : C_CARD);
  }
  roundedButton(10, 160, W - 20, 48, "Next", C_GOOD);
}
void renderSearching() {
  header("Download maps");
  text(s->pending == Pending::TrailLine ? "Loading the trail line..." : s->pending == Pending::AreaName ? "Finding the name of this area..." : "Searching...", 70, C_TEXT);
  text(s->pending == Pending::AreaName ? "This takes a few seconds." : "This can take up to a minute.", 94, C_MUTED);
}
void renderResults() {
  header(s->kind == Kind::City ? "Cities" : "Trails and parks");
  const int W = screenWidth(), rowH = isPortrait() ? 52 : 36;
  if (s->error) text(s->error, 52, C_ALERT);
  for (uint8_t i = 0; i < s->hitCount; ++i) {
    const int y = 46 + i * rowH;
    if (y + rowH > screenHeight() - 56) break;
    roundedButton(10, y, W - 20, rowH - 4, "");
    tft.setTextColor(C_TEXT, C_CARD);
    drawFittedText(s->hits[i].name, 20, y + 3, W - 40, 2);
    tft.setTextColor(C_MUTED, C_CARD);
    drawFittedText(s->hits[i].detail, 20, y + rowH - 16, W - 40, 1);
  }
  roundedButton(10, screenHeight() - 52, W - 20, 34, "Search again");
}
struct Area {
  int x, y, w, h;
};
Area gridArea() {
  const int maxW = screenWidth() - 16, maxH = screenHeight() - 44 - 112;
  const double scale = fmax(0.2, cos(s->lat * 0.017453292519943295));
  const double wide = (s->e - s->w) * scale, tall = s->n - s->s;
  const double fit = fmin(maxW / wide, maxH / tall);
  const int w = max(40, int(wide * fit)), h = max(40, int(tall * fit));
  return {8 + (maxW - w) / 2, 44 + (maxH - h) / 2, w, h};
}
bool toScreen(const Area &a, double lat, double lon, int &x, int &y) {
  x = a.x + int((lon - s->w) / (s->e - s->w) * a.w);
  y = a.y + int((s->n - lat) / (s->n - s->s) * a.h);
  return x >= a.x && x < a.x + a.w && y >= a.y && y < a.y + a.h;
}
void renderGrid() {
  header(s->name);
  const int W = screenWidth(), H = screenHeight();
  const Area a = gridArea();
  for (int r = 0; r < s->rows; ++r)
    for (int c = 0; c < s->cols; ++c) {
      const int x = a.x + c * a.w / s->cols, y = a.y + r * a.h / s->rows;
      const int w = a.x + (c + 1) * a.w / s->cols - x, h = a.y + (r + 1) * a.h / s->rows - y;
      const bool on = s->cells[r * s->cols + c];
      tft.fillRect(x, y, w, h, on ? C_PARK : C_CARD);
      tft.drawRect(x, y, w, h, C_MUTED);
      if (on) tft.drawRect(x + 1, y + 1, w - 2, h - 2, C_GOOD);
    }
  // The outline of the city or park, or the trail itself.
  for (uint32_t i = 3; i < line->size; i += 2) {
    const float aLat = line->data[i - 3], aLon = line->data[i - 2], bLat = line->data[i - 1], bLon = line->data[i];
    if (isnan(aLat) || isnan(bLat)) continue;
    double p = aLat * 1e6, q = aLon * 1e6, t = bLat * 1e6, u = bLon * 1e6;
    const MapGen::Bounds box = {(int32_t)(s->s * 1e6), (int32_t)(s->w * 1e6), (int32_t)(s->n * 1e6), (int32_t)(s->e * 1e6)};
    if (!MapGen::clipSegment(p, q, t, u, box)) continue;
    int x1, y1, x2, y2;
    toScreen(a, p / 1e6, q / 1e6, x1, y1);
    toScreen(a, t / 1e6, u / 1e6, x2, y2);
    tft.drawLine(x1, y1, x2, y2, C_ALERT);
    if (s->trail) tft.drawLine(x1 + 1, y1, x2 + 1, y2, C_ALERT);
  }
  int x, y;
  if (toScreen(a, s->lat, s->lon, x, y) && !s->trail) tft.drawCircle(x, y, 4, C_TEXT);
  if (gpsHasFix && !gpsPositionRejected) {
    const GeoPoint g = gpsNavigation.position();
    if (toScreen(a, g.latE6 / 1e6, g.lonE6 / 1e6, x, y)) tft.fillCircle(x, y, 5, C_BLUE);
  }
  char label[96];
  const double scale = fmax(0.2, cos(s->lat * 0.017453292519943295));
  const double unit = imperialUnits ? 0.621371 : 1.0;
  snprintf(label, sizeof(label), "North up. %.0f x %.0f %s. %u tiles%s", (s->e - s->w) * 111.32 * scale * unit, (s->n - s->s) * 111.32 * unit, imperialUnits ? "mi" : "km",
           unsigned(s->tiles), s->tooMany ? " - too many" : "");
  text(s->error ? s->error : label, H - 108, s->error || s->tooMany ? C_ALERT : C_TEXT);
  const int third = (W - 40) / 3;
  roundedButton(10, H - 90, third, 34, "All");
  roundedButton(20 + third, H - 90, third, 34, "None");
  if (s->trail) {
    char wide[16];
    kmLabel(s->bufferKm, wide, sizeof(wide));
    snprintf(label, sizeof(label), "Wider: %s", wide);
    roundedButton(30 + 2 * third, H - 90, third, 34, label);
  }
  roundedButton(10, H - 52, W - 20, 34, "Next", s->tiles && !s->tooMany ? C_GOOD : C_NEUTRAL);
}
void renderConfirm() {
  header("Confirm download");
  const int W = screenWidth(), H = screenHeight(), third = (W - 40) / 3;
  text(s->name, 44, C_TEXT);
  for (int i = 0; i < 3; ++i)
    roundedButton(10 + i * (third + 10), 68, third, 38, MapDl::detailName(MapDl::Detail(i)), int(s->detail) == i ? C_BLUE : C_CARD);
  text(s->detail == MapDl::Detail::Basic ? "Roads, rivers, water and parks"
       : s->detail == MapDl::Detail::Full ? "Everything, with buildings. Large and slow."
                                          : "Roads, trails, water, parks, peaks, places", 112, C_MUTED);
  toggleRow(132, "Update tiles already on card", s->replace);
  const int y = 132 + listRowHeight() + 4;
  char label[96];
  const uint16_t fetch = s->replace ? s->tiles : s->tiles - s->onCard;
  snprintf(label, sizeof(label), "%u tiles, %u on card, %u to download", unsigned(s->tiles), unsigned(s->onCard), unsigned(fetch));
  text(label, y, C_TEXT);
  char amount[16];
  formatBytes(fetch * double(MapDl::estimateKb(s->detail)) * 1024, amount, sizeof(amount));
  snprintf(label, sizeof(label), "Roughly %s of data (cities more)", amount);
  const char *warn = s->error ? s->error : s->replace && s->onCard ? "Updating removes contour lines in those tiles" : lowDataMode ? "Low data mode is on" : "";
  // Landscape has room for one of the two lines above the button.
  if (isPortrait() || !warn[0]) text(label, y + 20, C_MUTED);
  text(warn, y + (isPortrait() ? 40 : 20), C_ALERT, isPortrait() ? 1 : 2);
  roundedButton(10, H - 62, W - 20, 44, "Start download", fetch && !s->tooMany ? C_GOOD : C_NEUTRAL);
}
void renderProgress() {
  header("Downloading");
  const int W = screenWidth(), H = screenHeight();
  const auto &j = MapDl::job;
  char label[96];
  text(j.name[0] ? j.name : s->name, 46, C_TEXT);
  cardBox(10, 70, W - 20, 20, C_CARD, 6);
  if (j.total) {
    const int fill = int(long(W - 24) * j.done / j.total);
    if (fill > 0) tft.fillRoundRect(12, 72, fill, 16, 5, C_GOOD);
  }
  snprintf(label, sizeof(label), "%u of %u tiles saved", unsigned(j.done), unsigned(j.total));
  text(label, 98, C_TEXT);
  const uint32_t bytes = MapDl::totalReceived + (MapDl::stage == MapDl::Stage::Fetching ? MapDl::received : 0);
  char amount[16];
  formatBytes(bytes, amount, sizeof(amount));
  snprintf(label, sizeof(label), "%s downloaded", amount);
  text(label, 120, C_MUTED);
  const int chars = isPortrait() ? 36 : 56;
  const size_t length = strlen(MapDl::status);
  for (int row = 0; row < 2 && length > size_t(row * chars); ++row) {
    snprintf(label, sizeof(label), "%.*s", chars, MapDl::status + row * chars);
    text(label, 146 + row * 20, C_TEXT);
  }
  if (MapDl::running()) {
    text("Stay on this page. Leaving pauses the download.", 192, C_MUTED, 1);
    roundedButton(10, H - 62, W - 20, 44, MapDl::abortFlag ? "Pausing..." : "Pause");
  } else {
    const int half = (W - 30) / 2;
    if (j.count) roundedButton(10, H - 112, W - 20, 42, "Resume");
    roundedButton(10, H - 62, half, 44, "View on map", MapDl::anyDone ? C_BLUE : C_CARD);
    roundedButton(20 + half, H - 62, half, 44, "Done");
  }
}
void render() {
  if (!ensure()) return;
  switch (s->view) {
    case View::Home: renderHome(); break;
    case View::Nearby: renderNearby(); break;
    case View::Searching: renderSearching(); break;
    case View::Results: renderResults(); break;
    case View::Grid: renderGrid(); break;
    case View::Confirm: renderConfirm(); break;
    case View::Progress: renderProgress(); break;
    case View::Past: renderPast(); break;
  }
}

// ---- touch ------------------------------------------------------------------------------------
void goHome() {
  s->view = View::Home;
  s->error = nullptr;
  refreshHome();
}
void askText(Kind kind) {
  s->kind = kind;
  beginEditor(EditTarget::MapSearch, Page::MapDownload, "");
}
void submit(const char *value) {  // from the keyboard
  page = Page::MapDownload;
  if (!ensure() || !value[0]) return;
  snprintf(s->query, sizeof(s->query), "%s", value);
  s->pending = Pending::Search;
  s->view = View::Searching;
}
void back() {
  switch (s->view) {
    case View::Home: page = s->back; break;
    case View::Nearby:
    case View::Results:
    case View::Past:
    case View::Searching: s->pending = Pending::None; goHome(); break;
    case View::Grid:
      s->error = nullptr;
      s->view = View::Results;
      break;
    case View::Confirm:
      s->error = nullptr;
      s->view = s->kind == Kind::Nearby ? View::Nearby : View::Grid;
      break;
    case View::Progress:
      if (MapDl::running()) MapDl::requestPause();
      else goHome();
      break;
  }
}
void showOnMap(const GeoPoint &at, float metersPerPixel) {
  view.center = at;
  view.metersPerPixel = constrain(metersPerPixel, CONFIG_MIN_METERS_PER_PIXEL, CONFIG_MAX_METERS_PER_PIXEL);
  following = false;
  sidebarOpen = false;
  maps.selectFor(view.center);
  page = Page::Map;
}
void press(int x, int y) {
  if (!ensure()) return;
  if (y < 48 && x < 100) {
    back();
    return;
  }
  const int W = screenWidth(), H = screenHeight();
  switch (s->view) {
    case View::Home: {
      if (!sdReady) return;
      for (uint8_t row = 0; row < kHomeRows; ++row) {
        const Cell c = homeCell(row);
        if (!c.w || x < c.x || x >= c.x + c.w || y < c.y || y >= c.y + c.h) continue;
        if (row == RowNearby) { s->kind = Kind::Nearby; s->view = View::Nearby; }
        else if (row == RowPast) { s->pastOffset = 0; loadPast(); s->view = View::Past; }
        else if (row == RowResume) resumeDownload();
        else if (row == RowDiscard)
          confirmDanger("Discard download?", "It cannot be resumed. Tiles already saved stay on the card.", "Discard", []() { MapDl::discardJob(); goHome(); });
        else if (row == RowBackup) { MapDl::useBackup = !MapDl::useBackup; preferences.putBool("mapRu", MapDl::useBackup); }
        else if (row != RowWifi && online()) askText(row == RowCity ? Kind::City : Kind::Trail);
        else {
          if (row != RowWifi) showNotice("Join a Wi-Fi network first");
          page = Page::Wifi;
          appReturn = Page::SystemSettings;
          if (WifiLink::state.enabled) WifiLink::startScan();
        }
        return;
      }
      return;
    }
    case View::Past: {
      if (!scrollLists && s->pastCount > pastRows() && y >= H - 50) {
        if (x < 90) s->pastOffset = s->pastOffset > pastRows() ? s->pastOffset - pastRows() : 0;
        else if (x >= W - 90 && s->pastOffset + pastRows() < s->pastCount) s->pastOffset += pastRows();
        return;
      }
      const int row = (y - kPastTop) / 52;
      if (y < kPastTop || row >= pastRows() || s->pastOffset + row >= s->pastCount) return;
      const PastArea &a = s->past[s->pastOffset + row];
      showOnMap({a.latE6, a.lonE6}, a.spanKm * 1000.0f / min(W, H));
      return;
    }
    case View::Nearby: {
      const int bw = (W - 50) / 4;
      if (y >= 100 && y < 144) s->radiusKm = kRadiusKm[constrain((x - 10) / (bw + 10), 0, 3)];
      else if (y >= 160 && y < 208) {
        startNearby(s->radiusKm, displayedPosition());
        s->pending = Pending::AreaName;
        s->view = View::Searching;
      }
      return;
    }
    case View::Results: {
      if (y >= H - 52) {
        askText(s->kind);
        return;
      }
      const int rowH = isPortrait() ? 52 : 36;
      if (y >= 46) {
        const int i = (y - 46) / rowH;
        if (46 + (i + 1) * rowH <= H - 56) pickHit(uint8_t(i));
      }
      return;
    }
    case View::Grid: {
      const int third = (W - 40) / 3;
      if (y >= H - 52) {
        if (s->tiles && !s->tooMany) showConfirm();
        return;
      }
      if (y >= H - 90 && y < H - 56) {
        s->error = nullptr;
        if (x < 15 + third) {
          for (int i = 0; i < s->rows * s->cols; ++i) s->cells[i] = true;
        } else if (x < 25 + 2 * third) {
          for (int i = 0; i < kMaxCells; ++i) s->cells[i] = false;
        } else if (s->trail) {
          s->bufferKm = s->bufferKm == 0 ? 1 : s->bufferKm == 1 ? 3 : 0;
          trailBox();
          makeGrid();
          preselect();
        }
        recount();
        return;
      }
      const Area a = gridArea();
      if (x >= a.x && x < a.x + a.w && y >= a.y && y < a.y + a.h) {
        const int i = ((y - a.y) * s->rows / a.h) * s->cols + (x - a.x) * s->cols / a.w;
        s->cells[i] = !s->cells[i];
        s->error = nullptr;
        recount();
      }
      return;
    }
    case View::Confirm: {
      const int third = (W - 40) / 3;
      if (y >= 68 && y < 106) {
        s->detail = MapDl::Detail(constrain((x - 10) / (third + 10), 0, 2));
        s->error = nullptr;
      } else if (y >= 132 && y < 132 + listRowHeight()) {
        s->replace = !s->replace;
        s->error = nullptr;
      } else if (y >= H - 62) beginDownload();
      return;
    }
    case View::Progress: {
      if (MapDl::running()) {
        if (y >= H - 62) MapDl::requestPause();
        return;
      }
      if (MapDl::job.count && y >= H - 112 && y < H - 70) {
        resumeDownload();
        return;
      }
      if (y >= H - 62) {
        if (x < W / 2) {
          if (!MapDl::anyDone) return;
          showOnMap(MapDl::lastDone, 6.0f);
        } else goHome();
      }
      return;
    }
    default: return;
  }
}

// Called every loop after the screen was drawn.
void poll() {
  if (!s) return;
  if (MapDl::poll()) {  // a block was published
    if (s->areaPending) listArea();
    ::search.cancel();
    maps.clearCache();
    maps.selectFor(view.center);
    screenDirty = true;
  }
  if (MapDl::running()) {
    if (page != Page::MapDownload && !MapDl::abortFlag) {
      MapDl::requestPause();
      showNotice("Map download paused");
    }
    if (page == Page::MapDownload && millis() - s->drawn >= 800) {
      s->drawn = millis();
      screenDirty = true;
    }
  } else if (s->cacheReleased && MapDl::task == nullptr) {
    s->cacheReleased = false;
    maps.enableCache(routingCachePaused ? 0 : CONFIG_MAP_CACHE_BYTES);
    maps.clearCache();
    if (sdReady) maps.selectFor(view.center);
    screenDirty = true;
  }
  if (s->pending != Pending::None && page == Page::MapDownload && !screenDirty) {
    const Pending what = s->pending;
    s->pending = Pending::None;
    if (what == Pending::Search) runSearch();
    else if (what == Pending::AreaName) nameNearby();
    else trailLine();
    touchGuard.lock(millis());
    screenDirty = true;
  }
}

// ---- USB serial test commands: "mapdl ..." ------------------------------------------------------
bool serial(const char *arg) {
  if (!ensure()) return true;
  if (!strncmp(arg, "near", 4)) {
    unsigned km = 3, detail = 1;
    double lat = 0, lon = 0;
    const int got = sscanf(arg + 4, "%u %u %lf %lf", &km, &detail, &lat, &lon);
    open(Page::Map);
    if (MapDl::running()) return true;
    GeoPoint at = displayedPosition();
    if (got >= 4) at = {(int32_t)lround(lat * 1e6), (int32_t)lround(lon * 1e6)};
    startNearby(uint8_t(constrain(km, 1u, 20u)), at);
    s->detail = MapDl::Detail(constrain(detail, 0u, 2u));
    showConfirm();
    Serial.printf("[DBG] %s at %.4f,%.4f: %u tiles, %u on card\n", s->name, s->lat, s->lon, unsigned(s->tiles), unsigned(s->onCard));
    const bool ok = beginDownload();
    Serial.printf("[DBG] start -> %d %s\n", ok ? 1 : 0, ok ? "" : s->error ? s->error : "");
  } else if (!strncmp(arg, "city ", 5) || !strncmp(arg, "trail ", 6)) {
    open(Page::Map);
    if (MapDl::running()) return true;
    s->kind = arg[0] == 'c' ? Kind::City : Kind::Trail;
    snprintf(s->query, sizeof(s->query), "%s", strchr(arg, ' ') + 1);
    runSearch();
    Serial.printf("[DBG] %u results %s\n", unsigned(s->hitCount), s->error ? s->error : "");
    for (uint8_t i = 0; i < s->hitCount; ++i)
      Serial.printf("[DBG]  %u %s | %s | line=%d points=%lu box %.3f..%.3f %.3f..%.3f\n", unsigned(i), s->hits[i].name, s->hits[i].detail,
                    s->hits[i].line ? 1 : 0, (unsigned long)s->hits[i].geomCount / 2, s->hits[i].s, s->hits[i].n, s->hits[i].w, s->hits[i].e);
  } else if (!strncmp(arg, "pick", 4)) {
    page = Page::MapDownload;
    pickHit(uint8_t(atoi(arg + 4)));
    if (s->pending == Pending::TrailLine) {
      s->pending = Pending::None;
      trailLine();
    }
    Serial.printf("[DBG] grid %ux%u, %u tiles, line points %lu\n", unsigned(s->cols), unsigned(s->rows), unsigned(s->tiles), (unsigned long)line->size / 2);
  } else if (!strncmp(arg, "confirm", 7)) {
    page = Page::MapDownload;
    showConfirm();
    Serial.printf("[DBG] %u tiles, %u on card\n", unsigned(s->tiles), unsigned(s->onCard));
  } else if (!strncmp(arg, "open", 4)) open(Page::Map);
  else if (!strncmp(arg, "home", 4)) {
    open(Page::Map);
    if (!MapDl::running()) goHome();
  } else if (!strncmp(arg, "pause", 5)) MapDl::requestPause();
  else if (!strncmp(arg, "resume", 6)) {
    open(Page::Map);
    Serial.printf("[DBG] resume -> %d\n", resumeDownload() ? 1 : 0);
  } else if (!strncmp(arg, "discard", 7)) MapDl::discardJob();
  else if (!strncmp(arg, "verify", 6)) {
    // Reads every tile in the index with the map's own strict reader.
    size_t size = 0;
    char *index = MapDl::slurp(CONFIG_MAP_INDEX, 1024 * 1024, size);
    if (!index) {
      Serial.println("[DBG] no map index");
      return true;
    }
    uint32_t good = 0, bad = 0, features = 0;
    static uint32_t counted;
    LayerSettings all;
    all.contours = all.railways = all.buildings = true;
    for (char *row = index; row && *row;) {
      char *next = strchr(row, '\n');
      if (next) *next++ = 0;
      char name[40];
      long v[4];
      if (row[0] != '#' && sscanf(row, "%39[^,],%ld,%ld,%ld,%ld", name, &v[0], &v[1], &v[2], &v[3]) == 5) {
        counted = 0;
        const MapView probe{{int32_t(v[0] / 2 + v[2] / 2), int32_t(v[1] / 2 + v[3] / 2)}, 0.5f};
        const bool ok = maps.visitVisible(probe, all, [](FeatureType, uint8_t, const char *, const GeoPoint *, uint16_t, const FeatureGeometry &, void *) -> bool {
          ++counted;
          return true;
        }, nullptr, 320, 320);
        if (ok) ++good;
        else {
          ++bad;
          if (bad <= 5) Serial.printf("[DBG] bad tile %s\n", name);
        }
        features += counted;
        delay(1);
      }
      row = next;
    }
    free(index);
    Serial.printf("[DBG] verify: %lu tiles readable, %lu bad, %lu features seen\n", (unsigned long)good, (unsigned long)bad, (unsigned long)features);
  } else {
    Serial.printf("[DBG] view=%d stage=%d job \"%s\" %u/%u left %u, %lu KB, \"%s\"\n", int(s->view), int(MapDl::stage), MapDl::job.name,
                  unsigned(MapDl::job.done), unsigned(MapDl::job.total), unsigned(MapDl::job.count),
                  (unsigned long)((MapDl::totalReceived + MapDl::received) / 1024), MapDl::status);
    Serial.printf("[DBG] heap free=%u largest=%u psram free=%u\n", (unsigned)ESP.getFreeHeap(),
                  (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT), (unsigned)ESP.getFreePsram());
  }
  screenDirty = true;
  return true;
}
}  // namespace mapdlui
