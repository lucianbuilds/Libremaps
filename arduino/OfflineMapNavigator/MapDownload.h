#pragma once
// Wi-Fi map downloads. A job is a list of map tiles, fetched a small block at a time from
// the public Overpass API (OpenStreetMap), converted on the device and published at once,
// so a job that stops half way leaves finished, usable tiles. See tools/MAP_DOWNLOADS.md.
//
// Threads: a worker task downloads and converts one block into temporary files. It never
// touches the published map. The main loop calls poll(), which moves a finished block into
// /maps, rewrites the index and saves the job while the worker waits.
//
// The request carries the block's rectangle and nothing that identifies the device.
// Map data (c) OpenStreetMap contributors, ODbL: https://www.openstreetmap.org/copyright

// Uses the SD object the sketch declares (see NetFetch.h).
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <esp_rom_crc.h>
#include <algorithm>
#include <new>
#include "MapGen.h"
#include "NetFetch.h"
#include "config.h"

namespace MapDl {

constexpr uint16_t kMaxTiles = 1500;
constexpr uint8_t kMaxBlock = 9;
constexpr size_t kMaxBlockBytes = 14UL * 1024 * 1024;
constexpr uint64_t kSdReserve = 20ULL * 1024 * 1024;
constexpr const char *kDir = "/maps/dl";
constexpr const char *kJob = "/maps/dl/job.txt";
constexpr const char *kBlockJson = "/maps/dl/block.json";
constexpr const char *kNewPlaces = "/maps/dl/places.new";
constexpr const char *kIndexTmp = "/maps/index.tmp";
constexpr const char *kPlaces = "/search/places.csv";
constexpr const char *kUserAgent = "Libremaps/2026 github.com/lucianbuilds/Libremaps";
constexpr uint8_t kServerCount = 4, kBackupServer = 1;
static const char *const kServers[kServerCount] = {"https://overpass-api.de/api/interpreter",
                                                   "https://maps.mail.ru/osm/tools/overpass/api/interpreter",  // run by VK, Russia
                                                   "https://overpass.kumi.systems/api/interpreter",
                                                   "https://overpass.private.coffee/api/interpreter"};
inline bool useBackup = true;  // maps.mail.ru; the download page has the switch

enum class Detail : uint8_t { Basic, Standard, Full };
inline const char *detailName(Detail d) { return d == Detail::Basic ? "Basic" : d == Detail::Full ? "Full" : "Standard"; }
// Rough Overpass download per tile, for the estimate on the confirm screen.
inline uint32_t estimateKb(Detail d) { return d == Detail::Basic ? 60 : d == Detail::Full ? 450 : 160; }

struct Tile {
  int32_t row, col;
  uint8_t solo, tries;
};
struct TileId {
  int32_t row, col;
};

enum class Stage : uint8_t { Idle, Fetching, Converting, Publish, Indexing, Finished };

struct Job {
  char name[48] = {0};
  Detail detail = Detail::Standard;
  bool replace = false;
  float km = 2;
  uint16_t total = 0, done = 0, count = 0;  // count: tiles still to fetch
  Tile *tiles = nullptr;                    // nearest first
};

inline Job job;
inline volatile Stage stage = Stage::Idle;
inline volatile bool abortFlag = false;
inline volatile uint32_t received = 0;   // bytes of the block being fetched
inline uint32_t totalReceived = 0;       // bytes fetched by this run
inline char status[96] = "";
inline TaskHandle_t task = nullptr;
inline TileId block[kMaxBlock];
inline uint8_t blockCount = 0;
inline bool searchDirty = false;
inline GeoPoint lastDone{0, 0};  // centre of the last published block, for "View on map"
inline bool anyDone = false;

inline bool running() { return stage != Stage::Idle && stage != Stage::Finished; }

// ---- card helpers --------------------------------------------------------------------------
inline void ensureFolders() {
  NetFetch::ensureDirectory("/maps");
  NetFetch::ensureDirectory(kDir);
  NetFetch::ensureDirectory("/search");
}
// A power cut between removing the old index and renaming the new one is repaired here.
inline void recover() {
  if (!SD.exists(CONFIG_MAP_INDEX) && SD.exists(kIndexTmp)) SD.rename(kIndexTmp, CONFIG_MAP_INDEX);
}

// Reads a whole file into PSRAM with a terminating zero. Caller frees.
inline char *slurp(const char *path, size_t limit, size_t &size) {
  size = 0;
  File f = SD.open(path, FILE_READ);
  if (!f) return nullptr;
  const size_t n = f.size();
  char *text = n <= limit ? (char *)heap_caps_malloc(n + 1, MALLOC_CAP_SPIRAM) : nullptr;
  if (!text) {
    f.close();
    return nullptr;
  }
  while (size < n) {
    const int got = f.read((uint8_t *)text + size, n - size > 4096 ? 4096 : n - size);
    if (got <= 0) break;
    size += size_t(got);
  }
  f.close();
  if (size != n) {
    free(text);
    return nullptr;
  }
  text[n] = 0;
  return text;
}
inline bool writeAll(File &f, const void *data, size_t size) {
  const uint8_t *p = (const uint8_t *)data;
  while (size) {
    const size_t chunk = size > 4096 ? 4096 : size;
    if (f.write(p, chunk) != chunk) return false;
    p += chunk;
    size -= chunk;
  }
  return true;
}

// The tile size of the maps already on the card, so downloaded tiles share their grid.
inline float cardTileKm() {
  float km = 2;
  size_t n = 0;
  char *text = slurp("/maps/metadata.cfg", 2048, n);
  if (text) {
    const char *p = strstr(text, "tile_km=");
    if (p) {
      const float v = atof(p + 8);
      if (v >= 0.5f && v <= 5.0f) km = v;
    }
    free(text);
  }
  return km;
}

// Tile areas listed in /maps/index.csv.
struct Coverage {
  MapGen::Pool<MapGen::Bounds> areas{20000};
  void load() {
    areas.clear();
    size_t n = 0;
    char *text = slurp(CONFIG_MAP_INDEX, 1024 * 1024, n);
    if (!text) return;
    for (char *line = text; line && *line;) {
      char *next = strchr(line, '\n');
      if (next) *next++ = 0;
      const char *comma = strchr(line, ',');
      if (comma && line[0] != '#') {
        MapGen::Bounds b;
        long v[4];
        if (sscanf(comma + 1, "%ld,%ld,%ld,%ld", &v[0], &v[1], &v[2], &v[3]) == 4) {
          b = {(int32_t)v[0], (int32_t)v[1], (int32_t)v[2], (int32_t)v[3]};
          areas.push(b);
        }
      }
      line = next;
    }
    free(text);
  }
  uint32_t count() const { return areas.size; }
  bool covers(int32_t row, int32_t col, float km) const {
    const MapGen::Bounds t = MapGen::tileBounds(row, col, km);
    const int32_t lat = t.minLat / 2 + t.maxLat / 2, lon = t.minLon / 2 + t.maxLon / 2;
    for (uint32_t i = 0; i < areas.size; ++i)
      if (areas.data[i].holds(lat, lon)) return true;
    return false;
  }
};

// ---- the saved job -------------------------------------------------------------------------
inline void freeJob() {
  free(job.tiles);
  job = Job{};
}
inline bool saveJob() {
  File f = SD.open("/maps/dl/job.tmp", FILE_WRITE);
  if (!f) return false;
  f.printf("LMJOB1,%u,%u,%.3f,%u,%u,%s\n", unsigned(job.detail), job.replace ? 1u : 0u, job.km, unsigned(job.total), unsigned(job.done), job.name);
  for (uint16_t i = 0; i < job.count; ++i) f.printf("%ld,%ld\n", (long)job.tiles[i].row, (long)job.tiles[i].col);
  f.close();
  SD.remove(kJob);
  return SD.rename("/maps/dl/job.tmp", kJob);
}
struct JobSummary {
  bool present = false;
  char name[48];
  uint16_t left, total;
};
inline bool loadJob() {
  if (running()) return false;
  freeJob();
  if (!SD.exists(kJob) && SD.exists("/maps/dl/job.tmp")) SD.rename("/maps/dl/job.tmp", kJob);
  size_t n = 0;
  char *text = slurp(kJob, 64 * 1024, n);
  if (!text) return false;
  unsigned detail = 1, replace = 0, total = 0, done = 0;
  float km = 2;
  int at = 0;
  if (sscanf(text, "LMJOB1,%u,%u,%f,%u,%u,%n", &detail, &replace, &km, &total, &done, &at) != 5 || !at || detail > 2 || km < 0.5f || km > 5) {
    free(text);
    return false;
  }
  job.tiles = (Tile *)heap_caps_malloc(kMaxTiles * sizeof(Tile), MALLOC_CAP_SPIRAM);
  if (!job.tiles) {
    free(text);
    return false;
  }
  char *line = text + at;
  char *next = strchr(line, '\n');
  if (next) *next++ = 0;
  snprintf(job.name, sizeof(job.name), "%s", line);
  job.detail = Detail(detail);
  job.replace = replace != 0;
  job.km = km;
  job.total = total;
  job.done = done;
  for (line = next; line && *line && job.count < kMaxTiles; line = next) {
    next = strchr(line, '\n');
    if (next) *next++ = 0;
    long row, col;
    if (sscanf(line, "%ld,%ld", &row, &col) == 2) job.tiles[job.count++] = Tile{(int32_t)row, (int32_t)col, 0, 0};
  }
  free(text);
  return job.count > 0;
}
inline JobSummary summary() {
  JobSummary s;
  if (!running() && !loadJob()) return s;
  s.present = job.count > 0;
  snprintf(s.name, sizeof(s.name), "%s", job.name);
  s.left = job.count;
  s.total = job.total;
  return s;
}
inline void discardJob() {
  if (running()) return;
  SD.remove(kJob);
  SD.remove("/maps/dl/job.tmp");
  freeJob();
  stage = Stage::Idle;
}

// ---- the query and the download ------------------------------------------------------------
inline size_t buildQuery(char *out, size_t size, const MapGen::Bounds &b, Detail detail) {
  int n = snprintf(out, size, "[out:json][timeout:50][maxsize:134217728][bbox:%.6f,%.6f,%.6f,%.6f];(", b.minLat / 1e6, b.minLon / 1e6,
                   b.maxLat / 1e6, b.maxLon / 1e6);
  const char *basic =
      "way[\"highway\"][\"highway\"!~\"^(path|footway|track|cycleway|bridleway|steps)$\"];"
      "way[\"waterway\"~\"^(river|canal)$\"];nwr[\"natural\"=\"water\"];nwr[\"water\"];"
      "nwr[\"leisure\"~\"^(park|nature_reserve)$\"];";
  const char *standard =
      "way[\"highway\"];way[\"waterway\"];nwr[\"natural\"=\"water\"];nwr[\"water\"];"
      "nwr[\"leisure\"~\"^(park|nature_reserve)$\"];nwr[\"boundary\"=\"protected_area\"];"
      "nwr[\"natural\"~\"^(spring|waterfall|peak|cliff|ridge)$\"];node[\"highway\"=\"trailhead\"];"
      "nwr[\"amenity\"~\"^(drinking_water|toilets|shelter|parking)$\"];"
      "nwr[\"tourism\"~\"^(camp_site|picnic_site|viewpoint)$\"];"
      "way[\"railway\"~\"^(rail|light_rail|subway|tram|narrow_gauge)$\"];node[\"railway\"~\"^(station|halt|tram_stop)$\"];";
  const char *extra =
      "nwr[\"building\"];nwr[\"amenity\"];nwr[\"tourism\"];node[\"shop\"];way[\"access\"=\"private\"];"
      "nwr[\"landuse\"~\"^(forest|recreation_ground)$\"];";
  n += snprintf(out + n, size - n, "%s%s);out geom qt;", detail == Detail::Basic ? basic : standard, detail == Detail::Full ? extra : "");
  return size_t(n);
}
inline size_t formEncode(const char *in, char *out, size_t size) {
  size_t n = snprintf(out, size, "data=");
  for (const unsigned char *p = (const unsigned char *)in; *p && n + 4 < size; ++p) {
    if (isalnum(*p) || *p == '-' || *p == '_' || *p == '.') out[n++] = char(*p);
    else n += snprintf(out + n, size - n, "%%%02X", *p);
  }
  out[n] = 0;
  return n;
}

class Sink : public Stream {
 public:
  Sink(File &file) : file_(file) {}
  size_t write(const uint8_t *data, size_t length) override {
    if (abortFlag || total + length > kMaxBlockBytes) {
      over = total + length > kMaxBlockBytes;
      return 0;
    }
    const size_t written = file_.write(data, length);
    total += written;
    check.add(data, written);
    received = total;
    for (size_t i = length; i-- > 0;)
      if (data[i] > ' ') {
        last = data[i];
        break;
      }
    return written;
  }
  size_t write(uint8_t byte) override { return write(&byte, 1); }
  int available() override { return 0; }
  int read() override { return -1; }
  int peek() override { return -1; }
  void flush() override {}
  size_t total = 0;
  uint8_t last = 0;
  bool over = false;
  NetFetch::WriteCheck check;

 private:
  File &file_;
};

// Not NetFetch::download: this runs on the worker task, which must not draw the spinner.
inline NetFetch::Outcome fetch(const char *server, const char *body, size_t length) {
  NetFetch::Outcome out;
  received = 0;
  if (!WifiLink::connected()) {
    out.result = NetFetch::Result::NoWifi;
    return out;
  }
  WiFiClientSecure client;
  NetFetch::useBundle(client);
  client.setTimeout(60);
  HTTPClient http;
  http.setTimeout(60000);  // Overpass queues queries before answering
  http.setUserAgent(kUserAgent);
  if (!http.begin(client, server)) {
    out.result = NetFetch::Result::Unreachable;
    return out;
  }
  http.addHeader("Content-Type", "application/x-www-form-urlencoded");
  out.code = http.POST((uint8_t *)body, length);
  if (out.code != 200) {
    out.result = out.code < 0 ? NetFetch::Result::Unreachable : NetFetch::Result::BadResponse;
    http.end();
    return out;
  }
  File file = SD.open(kBlockJson, FILE_WRITE);
  if (!file) {
    out.result = NetFetch::Result::NoSd;
    http.end();
    return out;
  }
  Sink sink(file);
  const int expected = http.getSize();
  const int streamed = http.writeToStream(&sink);
  file.close();
  http.end();
  out.bytes = sink.total;
  if (streamed < 0 || sink.last != '}')
    Serial.printf("[MAPDL] cut: stream %d (%s) size %d got %u last '%c' internal free %u largest %u\n", streamed,
                  streamed < 0 ? HTTPClient::errorToString(streamed).c_str() : "ok", expected, unsigned(sink.total), sink.last ? sink.last : '-',
                  unsigned(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)), unsigned(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)));
  if (sink.over) out.result = NetFetch::Result::TooLarge;
  else if (streamed < 0 || sink.last != '}') out.result = NetFetch::Result::Interrupted;
  else if (!sink.check.matches(kBlockJson, sink.total)) out.result = NetFetch::Result::NotSaved;
  return out;
}

// ---- search shards (the format of tools/build_search_tiles.py) ------------------------------
struct SearchRow {
  int16_t lat, lon;
  uint8_t type;
  uint16_t length;
  uint32_t offset;
};
// Rebuilds /search/spatial.idx and spatial.csv from places.csv. Without them the search
// still works, reading places.csv from the start, so every failure just leaves them off.
inline bool rebuildSearch() {
  SD.remove("/search/spatial.idx");
  size_t size = 0;
  char *raw = slurp(kPlaces, 3UL * 1024 * 1024, size);
  if (!raw) return false;
  const uint32_t sourceCrc = esp_rom_crc32_le(0, (const uint8_t *)raw, size);
  MapGen::Pool<SearchRow> rows(120000);
  static const char *const types[] = {"major_road", "road", "trail", "river", "water", "park", "contour",
                                      "boundary", "mountain", "summit", "railway", "building", "poi", "hazard"};
  for (size_t at = 0; at < size;) {
    const char *line = raw + at;
    const char *end = (const char *)memchr(line, '\n', size - at);
    size_t length = end ? size_t(end - line) : size - at;
    const size_t start = at;
    at += length + 1;
    if (length && line[length - 1] == '\r') --length;
    if (!length || line[0] == '#' || length > 254) continue;
    const char *c1 = (const char *)memchr(line, ',', length);
    if (!c1) continue;
    const char *c2 = (const char *)memchr(c1 + 1, ',', line + length - c1 - 1);
    if (!c2) continue;
    uint8_t type = 13;
    for (uint8_t i = 0; i < 14; ++i)
      if (strlen(types[i]) == size_t(c2 - c1 - 1) && !strncasecmp(types[i], c1 + 1, c2 - c1 - 1)) type = i + 1;
    char *after = nullptr;
    const long lat = strtol(c2 + 1, &after, 10);
    if (!after || *after != ',') continue;
    const long lon = strtol(after + 1, nullptr, 10);
    if (lat < -90000000 || lat > 90000000 || lon < -180000000 || lon >= 180000000) continue;
    const int cellLat = (int)floor(lat / 10000.0), cellLon = (int)floor(lon / 10000.0);
    if (!rows.push({(int16_t)(cellLat > 8999 ? 8999 : cellLat), (int16_t)cellLon, type, (uint16_t)length, (uint32_t)start})) break;
  }
  bool ok = !rows.failed;
  if (ok) {
    std::sort(rows.data, rows.data + rows.size, [raw](const SearchRow &a, const SearchRow &b) {
      if (a.lat != b.lat) return a.lat < b.lat;
      if (a.lon != b.lon) return a.lon < b.lon;
      if (a.type != b.type) return a.type < b.type;
      const int c = memcmp(raw + a.offset, raw + b.offset, a.length < b.length ? a.length : b.length);
      return c ? c < 0 : a.length < b.length;
    });
  }
  MapGen::Pool<uint8_t> data(3UL * 1024 * 1024 + 4096);
  MapGen::Pool<uint8_t> directory(32768 * 24);
  uint32_t cells = 0, written = 0;
  for (uint32_t i = 0; i < rows.size && ok;) {
    const SearchRow &first = rows.data[i];
    const uint32_t offset = data.size;
    uint32_t count = 0, j = i;
    for (; j < rows.size && rows.data[j].lat == first.lat && rows.data[j].lon == first.lon && rows.data[j].type == first.type; ++j) {
      const SearchRow &r = rows.data[j];
      if (j > i && r.length == rows.data[j - 1].length && !memcmp(raw + r.offset, raw + rows.data[j - 1].offset, r.length)) continue;
      ok = ok && data.append((const uint8_t *)raw + r.offset, r.length) && data.push('\n');
      ++count;
    }
    uint8_t entry[24] = {0};
    const uint32_t bytes = data.size - offset, crc = ok ? esp_rom_crc32_le(0, data.data + offset, bytes) : 0;
    memcpy(entry, &first.lat, 2);
    memcpy(entry + 2, &first.lon, 2);
    entry[4] = first.type;
    memcpy(entry + 8, &offset, 4);
    memcpy(entry + 12, &bytes, 4);
    memcpy(entry + 16, &crc, 4);
    memcpy(entry + 20, &count, 4);
    ok = ok && ++cells <= 32768 && directory.append(entry, 24);
    written += count;
    i = j;
    if ((cells & 63) == 0) vTaskDelay(1);
  }
  free(raw);
  if (!ok || !cells) return false;
  File out = SD.open("/search/spatial.csv", FILE_WRITE);
  if (!out) return false;
  ok = writeAll(out, data.data, data.size);
  out.close();
  if (!ok) return false;
  uint8_t header[28];
  memcpy(header, "FMSEAR02", 8);
  const uint32_t values[5] = {(uint32_t)size, sourceCrc, data.size, cells, written};
  memcpy(header + 8, values, 20);
  out = SD.open("/search/spatial.tmp", FILE_WRITE);
  if (!out) return false;
  ok = writeAll(out, header, 28) && writeAll(out, directory.data, directory.size);
  out.close();
  return ok && SD.rename("/search/spatial.tmp", "/search/spatial.idx");
}

// ---- the worker ----------------------------------------------------------------------------
inline int32_t floorDiv(int32_t a, int32_t b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }

// The next block: the nearest unfinished tile and its unfinished neighbours.
inline bool pickBlock() {
  blockCount = 0;
  int first = -1;
  for (uint16_t i = 0; i < job.count; ++i)
    if (job.tiles[i].tries < 2) {
      first = i;
      break;
    }
  if (first < 0) return false;
  const Tile &t = job.tiles[first];
  const int32_t side = job.detail == Detail::Full ? 2 : 3;
  block[blockCount++] = {t.row, t.col};
  if (t.solo) return true;
  for (uint16_t i = first + 1; i < job.count && blockCount < side * side; ++i) {
    const Tile &o = job.tiles[i];
    if (!o.solo && o.tries < 2 && floorDiv(o.row, side) == floorDiv(t.row, side) && floorDiv(o.col, side) == floorDiv(t.col, side))
      block[blockCount++] = {o.row, o.col};
  }
  return true;
}
inline Tile *findTile(const TileId &id) {
  for (uint16_t i = 0; i < job.count; ++i)
    if (job.tiles[i].row == id.row && job.tiles[i].col == id.col) return &job.tiles[i];
  return nullptr;
}
// A block that cannot be built is retried one tile at a time; a single tile gets two tries.
inline void penalise() {
  for (uint8_t i = 0; i < blockCount; ++i) {
    Tile *t = findTile(block[i]);
    if (!t) continue;
    if (blockCount > 1) t->solo = 1;
    else ++t->tries;
  }
}
inline bool pause(uint32_t ms) {
  for (uint32_t waited = 0; waited < ms && !abortFlag; waited += 100) vTaskDelay(pdMS_TO_TICKS(100));
  return !abortFlag;
}
inline void tmpPath(const TileId &id, char *out, size_t size) { snprintf(out, size, "%s/%ld_%ld.tmp", kDir, (long)id.row, (long)id.col); }

enum class Built : uint8_t { Ok, Split, NoCard, Aborted };
inline Built buildBlock(MapGen::Converter &converter, const MapGen::Bounds *bounds) {
  File json = SD.open(kBlockJson, FILE_READ);
  if (!json) return Built::NoCard;
  const MapGen::Parse parsed = converter.parse(json, &abortFlag);
  json.close();
  if (parsed == MapGen::Parse::Aborted) return Built::Aborted;
  if (parsed != MapGen::Parse::Ok) {
    Serial.printf("[MAPDL] block not usable: parse %d %s\n", int(parsed), converter.remark);
    return Built::Split;
  }
  for (uint8_t i = 0; i < blockCount; ++i) {
    char path[48];
    tmpPath(block[i], path, sizeof(path));
    File out = SD.open(path, FILE_WRITE);
    if (!out) return Built::NoCard;
    const MapGen::Parse wrote = converter.writeTile(bounds[i], out);
    out.close();
    if (wrote == MapGen::Parse::Overflow) return Built::Split;
    if (wrote != MapGen::Parse::Ok) return Built::NoCard;
  }
  File places = SD.open(kNewPlaces, FILE_WRITE);
  if (!places) return Built::NoCard;
  const bool ok = writeAll(places, converter.places(), converter.placeBytes());
  places.close();
  return ok ? Built::Ok : Built::NoCard;
}

inline void run() {
  char *query = (char *)heap_caps_malloc(2048, MALLOC_CAP_SPIRAM);
  char *body = (char *)heap_caps_malloc(6144, MALLOC_CAP_SPIRAM);
  uint8_t netFails = 0, server = 0;
  bool unusable[kServerCount] = {false};  // answered with something that is not map data
  auto nextServer = [&]() {
    for (uint8_t i = 0; i < kServerCount; ++i) {
      server = (server + 1) % kServerCount;
      if (!unusable[server] && (server != kBackupServer || useBackup)) return;
    }
    server = 0;
  };
  const bool wifiSleep = WiFi.getSleep();
  WiFi.setSleep(false);  // modem sleep slows long downloads badly
  const char *ending = nullptr;
  if (!query || !body) ending = "Not enough memory";
  while (!ending && !abortFlag && pickBlock()) {
    MapGen::Bounds bounds[kMaxBlock], area = {INT32_MAX, INT32_MAX, INT32_MIN, INT32_MIN};
    for (uint8_t i = 0; i < blockCount; ++i) {
      bounds[i] = MapGen::tileBounds(block[i].row, block[i].col, job.km);
      area.minLat = min(area.minLat, bounds[i].minLat);
      area.minLon = min(area.minLon, bounds[i].minLon);
      area.maxLat = max(area.maxLat, bounds[i].maxLat);
      area.maxLon = max(area.maxLon, bounds[i].maxLon);
    }
    buildQuery(query, 2048, area, job.detail);
    const size_t length = formEncode(query, body, 6144);
    stage = Stage::Fetching;
    snprintf(status, sizeof(status), "Downloading %u tile%s...", unsigned(blockCount), blockCount == 1 ? "" : "s");
    const uint32_t started = millis();
    const NetFetch::Outcome got = fetch(kServers[server], body, length);
    Serial.printf("[MAPDL] %u tiles from server %u: %s code=%d bytes=%u in %lu ms\n", unsigned(blockCount), unsigned(server),
                  NetFetch::resultText(got.result), got.code, unsigned(got.bytes), (unsigned long)(millis() - started));
    if (abortFlag) break;
    if (got.result == NetFetch::Result::NoSd) {
      ending = "SD card write failed";
      break;
    }
    if (got.result == NetFetch::Result::TooLarge) {
      penalise();
      continue;
    }
    // A short "successful" reply that is not JSON is an error or filter page: skip that server.
    if (got.result == NetFetch::Result::Interrupted && got.code == 200 && got.bytes < 4096 && server != 0) {
      unusable[server] = true;
      nextServer();
      continue;
    }
    if (got.result != NetFetch::Result::Ok) {
      ++netFails;
      nextServer();
      if (netFails >= 10) {
        ending = got.result == NetFetch::Result::NoWifi ? "Wi-Fi lost. Rejoin, then Resume." : "Map servers busy or unreachable. Resume later.";
        break;
      }
      // A timeout can mean the block is too heavy; "at capacity" (429, 502, 503) does not.
      if (netFails == 3 && blockCount > 1 && (got.code == 504 || got.code == HTTPC_ERROR_READ_TIMEOUT)) penalise();
      const uint32_t wait = netFails > 5 ? 30000UL : 3000UL * netFails;
      if (got.result == NetFetch::Result::NoWifi) snprintf(status, sizeof(status), "Waiting for Wi-Fi...");
      else snprintf(status, sizeof(status), "Server busy (%d). Retry %u in %lu s", got.code, unsigned(netFails), (unsigned long)(wait / 1000));
      pause(wait);
      continue;
    }
    netFails = 0;
    totalReceived += got.bytes;
    stage = Stage::Converting;
    if (got.bytes < 999500) snprintf(status, sizeof(status), "Building map tiles (%u KB)...", unsigned((got.bytes + 500) / 1000));
    else snprintf(status, sizeof(status), "Building map tiles (%.1f MB)...", got.bytes / 1e6);
    Built built = Built::NoCard;
    {
      MapGen::Converter *converter = new (std::nothrow) MapGen::Converter();
      if (converter) {
        converter->setTiles(bounds, blockCount);
        built = buildBlock(*converter, bounds);
        Serial.printf("[MAPDL] built %d, %lu features, %lu place bytes, %lu ms total\n", int(built), (unsigned long)converter->featureCount(),
                      (unsigned long)converter->placeBytes(), (unsigned long)(millis() - started));
        delete converter;
      }
    }
    if (built == Built::NoCard) {
      ending = "SD card write failed";
      break;
    }
    if (built == Built::Aborted) break;
    if (built == Built::Split) {
      penalise();
      continue;
    }
    stage = Stage::Publish;  // the main loop publishes, then sets another stage
    while (stage == Stage::Publish) vTaskDelay(pdMS_TO_TICKS(20));
    if (strncmp(status, "SD ", 3) == 0) {
      ending = "SD card write failed";
      break;
    }
    pause(1200);  // be polite to the public server
  }
  free(query);
  free(body);
  WiFi.setSleep(wifiSleep);
  SD.remove(kBlockJson);
  if (searchDirty) {
    stage = Stage::Indexing;
    snprintf(status, sizeof(status), "Updating offline search...");
    const bool ok = rebuildSearch();
    Serial.printf("[MAPDL] search index %s\n", ok ? "rebuilt" : "left off (search reads places.csv)");
    searchDirty = false;
  }
  if (ending) snprintf(status, sizeof(status), "%s", ending);
  else if (!job.count) snprintf(status, sizeof(status), "Done. %u tiles on the card.", unsigned(job.done));
  else if (abortFlag) snprintf(status, sizeof(status), "Paused. %u tiles left.", unsigned(job.count));
  else snprintf(status, sizeof(status), "%u tiles failed. Resume to retry them.", unsigned(job.count));
  if (!job.count) {
    SD.remove(kJob);
    SD.remove("/maps/dl/job.tmp");
  }
  stage = Stage::Finished;
}
inline void worker(void *) {
  run();
  Serial.printf("[MAPDL] finished; worker stack spare %u bytes\n", unsigned(uxTaskGetStackHighWaterMark(nullptr)));
  task = nullptr;
  vTaskDelete(nullptr);
}

inline bool launch() {
  if (running() || task || !job.count) return false;
  ensureFolders();
  recover();
  if (!SD.exists("/maps/metadata.cfg")) {
    File m = SD.open("/maps/metadata.cfg", FILE_WRITE);
    if (m) {
      m.printf("format=MPK2\nsource=Overpass\ntile_km=%g\nsimplify_m=2\ncontour_interval_m=0\n", job.km);
      m.close();
    }
  }
  for (uint16_t i = 0; i < job.count; ++i) job.tiles[i].solo = job.tiles[i].tries = 0;
  abortFlag = false;
  totalReceived = received = 0;
  searchDirty = false;
  anyDone = false;
  status[0] = 0;
  stage = Stage::Fetching;
  // Core 1 beside the UI loop: parsing yields often and TLS needs a roomy stack.
  if (xTaskCreatePinnedToCore(worker, "mapdl", 12288, nullptr, 1, &task, 1) != pdPASS) {
    task = nullptr;
    stage = Stage::Finished;
    snprintf(status, sizeof(status), "Not enough memory to start");
    return false;
  }
  return true;
}

// Creates and starts a job. `tiles` are nearest first. Tiles already on the card are
// dropped unless `replace`. Returns false with `status` explaining why.
inline bool start(const char *name, Detail detail, bool replace, float km, const TileId *tiles, uint16_t count) {
  if (running() || task) return false;
  ensureFolders();
  recover();
  Coverage *coverage = new (std::nothrow) Coverage();
  freeJob();
  job.tiles = (Tile *)heap_caps_malloc(kMaxTiles * sizeof(Tile), MALLOC_CAP_SPIRAM);
  if (!job.tiles || !coverage) {
    delete coverage;
    snprintf(status, sizeof(status), "Not enough memory");
    return false;
  }
  coverage->load();
  for (uint16_t i = 0; i < count && job.count < kMaxTiles; ++i)
    if (replace || !coverage->covers(tiles[i].row, tiles[i].col, km)) job.tiles[job.count++] = Tile{tiles[i].row, tiles[i].col, 0, 0};
  delete coverage;
  if (!job.count) {
    snprintf(status, sizeof(status), "All of that area is already on the card");
    return false;
  }
  const uint64_t need = uint64_t(job.count) * estimateKb(detail) * 1024 / 2 + kSdReserve;
  if (SD.totalBytes() - SD.usedBytes() < need) {
    snprintf(status, sizeof(status), "Not enough free space on the SD card");
    return false;
  }
  snprintf(job.name, sizeof(job.name), "%s", name);
  job.detail = detail;
  job.replace = replace;
  job.km = km;
  job.total = job.count;
  if (!saveJob()) {
    snprintf(status, sizeof(status), "Could not write to the SD card");
    return false;
  }
  return launch();
}
inline bool resume() {
  if (!loadJob()) {
    snprintf(status, sizeof(status), "No saved download");
    return false;
  }
  return launch();
}
inline void requestPause() {
  if (running()) {
    abortFlag = true;
    if (stage == Stage::Fetching) snprintf(status, sizeof(status), "Pausing...");
  }
}

// ---- publishing (main loop only) ------------------------------------------------------------
inline bool updateIndex() {
  size_t size = 0;
  char *old = slurp(CONFIG_MAP_INDEX, 1024 * 1024, size);
  if (!old && SD.exists(CONFIG_MAP_INDEX)) return false;  // never drop an index we could not read
  File out = SD.open(kIndexTmp, FILE_WRITE);
  if (!out) {
    free(old);
    return false;
  }
  bool ok = true;
  if (!old) ok = out.print("# filename,minLatE6,minLonE6,maxLatE6,maxLonE6\n") > 0;
  MapGen::Pool<char> kept(1200 * 1024);
  for (char *line = old; line && *line;) {
    char *next = strchr(line, '\n');
    if (next) *next++ = 0;
    size_t n = strlen(line);
    if (n && line[n - 1] == '\r') line[--n] = 0;
    bool replaced = false;
    for (uint8_t i = 0; i < blockCount && !replaced; ++i) {
      char name[40];
      MapGen::tileName(block[i].row, block[i].col, name, sizeof(name));
      const size_t length = strlen(name);
      replaced = !strncmp(line, name, length) && line[length] == ',';
    }
    if (n && !replaced) ok = ok && kept.append(line, n) && kept.push('\n');
    line = next;
  }
  free(old);
  ok = ok && (!kept.size || writeAll(out, kept.data, kept.size));
  for (uint8_t i = 0; i < blockCount && ok; ++i) {
    char name[40];
    MapGen::tileName(block[i].row, block[i].col, name, sizeof(name));
    const MapGen::Bounds b = MapGen::tileBounds(block[i].row, block[i].col, job.km);
    ok = out.printf("%s,%ld,%ld,%ld,%ld\n", name, (long)b.minLat, (long)b.minLon, (long)b.maxLat, (long)b.maxLon) > 0;
  }
  out.close();
  if (!ok) return false;
  SD.remove(CONFIG_MAP_INDEX);
  return SD.rename(kIndexTmp, CONFIG_MAP_INDEX);
}
inline bool appendPlaces() {
  size_t size = 0;
  char *fresh = slurp(kNewPlaces, MapGen::kMaxPlaceBytes + 16, size);
  if (!fresh) return false;
  bool ok = true;
  if (size) {
    // The shard index describes the old places.csv; drop it first so search never rejects it.
    SD.remove("/search/spatial.idx");
    const bool exists = SD.exists(kPlaces);
    bool newline = true;
    if (exists) {
      File f = SD.open(kPlaces, FILE_READ);
      if (f && f.size()) {
        f.seek(f.size() - 1);
        newline = f.read() == '\n';
      }
      if (f) f.close();
    }
    File out = SD.open(kPlaces, exists ? FILE_APPEND : FILE_WRITE);
    ok = bool(out);
    if (ok) {
      if (!exists) out.print("# name,type,latE6,lonE6,keywords\n");
      else if (!newline) out.print("\n");
      ok = writeAll(out, fresh, size);
      out.close();
      searchDirty = true;
    }
  } else if (SD.exists(kPlaces) && !SD.exists("/search/spatial.idx")) searchDirty = true;
  free(fresh);
  SD.remove(kNewPlaces);
  return ok;
}
inline bool publish() {
  for (uint8_t i = 0; i < blockCount; ++i) {
    char from[48], to[64], name[40];
    tmpPath(block[i], from, sizeof(from));
    MapGen::tileName(block[i].row, block[i].col, name, sizeof(name));
    snprintf(to, sizeof(to), "%s/%s", CONFIG_MAPS_DIR, name);
    SD.remove(to);
    if (!SD.rename(from, to)) return false;
  }
  if (!updateIndex()) return false;
  appendPlaces();
  MapGen::Bounds sum = MapGen::tileBounds(block[0].row, block[0].col, job.km);
  lastDone = {sum.minLat / 2 + sum.maxLat / 2, sum.minLon / 2 + sum.maxLon / 2};
  anyDone = true;
  uint16_t kept = 0;
  for (uint16_t i = 0; i < job.count; ++i) {
    bool finished = false;
    for (uint8_t b = 0; b < blockCount && !finished; ++b) finished = job.tiles[i].row == block[b].row && job.tiles[i].col == block[b].col;
    if (!finished) job.tiles[kept++] = job.tiles[i];
  }
  job.done += job.count - kept;
  job.count = kept;
  saveJob();
  return true;
}
// Returns true when a block was published (the caller then drops its map cache).
inline bool poll() {
  if (stage != Stage::Publish) return false;
  const bool ok = publish();
  snprintf(status, sizeof(status), ok ? "Saved %u tiles" : "SD card write failed", unsigned(blockCount));
  stage = Stage::Converting;  // releases the worker
  return ok;
}
}  // namespace MapDl
