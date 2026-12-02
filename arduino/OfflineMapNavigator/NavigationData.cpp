#include "NavigationData.h"
#include "BackgroundService.h"

#include <algorithm>
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <new>

namespace {
constexpr double kRadians = 0.017453292519943295;
constexpr double kEarthMeters = 6371008.8;
constexpr float kElevationStepMeters = CONFIG_ALTITUDE_CHANGE_METERS;
constexpr char kHomePath[] = "/waypoints/home.csv";
constexpr char kWeatherPath[] = "/notes/weather.txt";

bool validPoint(const GeoPoint &point) {
  return point.latE6 >= -90000000L && point.latE6 <= 90000000L &&
         point.lonE6 >= -180000000L && point.lonE6 <= 180000000L;
}

void copyText(char *out, size_t capacity, const char *text) {
  if (!capacity) return;
  strncpy(out, text ? text : "", capacity - 1);
  out[capacity - 1] = '\0';
}

void safeLabel(char *out, size_t capacity, const char *text) {
  copyText(out, capacity, text);
  for (char *p = out; *p; ++p) {
    // Labels stay readable and cannot add a CSV column or a new record.
    if (*p == ',' || *p == '\r' || *p == '\n' || (uint8_t)*p < 32) *p = ' ';
  }
}

bool ensureParent(fs::FS &filesystem, const char *path) {
  char directory[96];
  copyText(directory, sizeof(directory), path);
  char *slash = strrchr(directory, '/');
  if (!slash || slash == directory) return true;
  *slash = '\0';
  return filesystem.exists(directory) || filesystem.mkdir(directory);
}

bool readLine(File &file, char *line, size_t capacity, bool *terminated = nullptr) {
  size_t used = 0;
  bool oversized = false;
  bool complete = false;
  while (file.available()) {
    BackgroundService::run();
    const int value=file.read();
    if(value<0){file.close();line[0]=0;if(terminated)*terminated=false;return false;}
    const char c = (char)value;
    if (c == '\n') { complete = true; break; }
    if (c == '\r') continue;
    if (used + 1 < capacity) line[used++] = c;
    else oversized = true;
  }
  line[used] = '\0';
  if (terminated) *terminated = complete;
  // Drain oversized records so their tail cannot become a new waypoint.
  return !oversized && used != 0;
}

uint32_t recordChecksum(const char *data, size_t length) {
  uint32_t checksum = 0xffffffffUL;
  for (size_t i = 0; i < length; ++i) {
    checksum ^= (uint8_t)data[i];
    for (uint8_t bit = 0; bit < 8; ++bit)
      checksum = (checksum >> 1) ^ ((checksum & 1) ? 0xedb88320UL : 0);
  }
  return checksum ^ 0xffffffffUL;
}

bool checksumValid(const char *record) {
  const char *lastComma = strrchr(record, ',');
  if (!lastComma || strlen(lastComma + 1) != 8) return false;
  for (const char *p = lastComma + 1; *p; ++p)
    if (!isxdigit((unsigned char)*p)) return false;
  return recordChecksum(record, (size_t)(lastComma - record)) ==
         (uint32_t)strtoul(lastComma + 1, nullptr, 16);
}

bool finishRecord(char *record, size_t capacity, size_t &length) {
  const size_t prefix = strlen(record);
  const int added = snprintf(record + prefix, capacity - prefix, ",%08lX\n",
      (unsigned long)recordChecksum(record, prefix));
  if (added < 0 || (size_t)added >= capacity - prefix) return false;
  length = prefix + (size_t)added;
  return true;
}

bool recoveryPaths(const char *path, char *temporary, char *backup, size_t capacity) {
  if (!path || strlen(path) + 5 >= capacity) return false;
  snprintf(temporary, capacity, "%s.tmp", path);
  snprintf(backup, capacity, "%s.bak", path);
  return true;
}

// FAT rename is not a transaction. Keep the previous committed file so a
// restart between the two renames can roll back instead of losing saved data.
bool recoverReplacement(fs::FS &filesystem, const char *path) {
  char temporary[112], backup[112];
  if (!recoveryPaths(path, temporary, backup, sizeof(temporary))) return false;
  if (!filesystem.exists(path) && filesystem.exists(backup))
    return filesystem.rename(backup, path);
  return true;
}

bool restoreInvalidFile(fs::FS &filesystem, const char *path, const char *backup) {
  char damaged[128]; uint8_t suffix = 0;
  do {
    snprintf(damaged, sizeof(damaged), "%s.damaged_%u", path, suffix++);
  } while (filesystem.exists(damaged) && suffix < 64);
  if (filesystem.exists(damaged) || !filesystem.rename(path, damaged)) return false;
  if (filesystem.rename(backup, path)) return true;
  filesystem.rename(damaged, path);
  return false;
}

bool replaceFile(fs::FS &filesystem, const char *path, const char *data, size_t length,
                 bool appendExisting = false, size_t prefixBytes = (size_t)-1) {
  char temporary[112], backup[112];
  if (!recoveryPaths(path, temporary, backup, sizeof(temporary)) ||
      !recoverReplacement(filesystem, path) || !ensureParent(filesystem, path)) return false;
  if (filesystem.exists(temporary) && !filesystem.remove(temporary)) return false;
  File output = filesystem.open(temporary, FILE_WRITE);
  if (!output) return false;
  size_t expected = 0;
  bool success = true;
  if (appendExisting || prefixBytes != (size_t)-1) {
    File input = filesystem.open(path, FILE_READ);
    const size_t bytes = input ? (prefixBytes == (size_t)-1 ? input.size() : prefixBytes) : 0;
    if ((!input && prefixBytes != 0 && prefixBytes != (size_t)-1) ||
        (input && bytes > input.size())) success = false;
    uint8_t buffer[256]; uint8_t last = '\n';
    while (success && expected < bytes) {
      BackgroundService::run();
      const size_t wanted = bytes - expected < sizeof(buffer) ? bytes - expected : sizeof(buffer);
      const size_t used = input.readBytes((char *)buffer, wanted);
      if (used != wanted || output.write(buffer, used) != used) { success = false; break; }
      expected += used; last = buffer[used - 1];
    }
    input.close();
    if (success && appendExisting && expected && last != '\n') {
      const uint8_t newline = '\n';
      success = output.write(&newline, 1) == 1; ++expected;
    }
  }
  if (success && length) success = output.write((const uint8_t *)data, length) == length;
  expected += length;
  output.flush();
  success = success && output.size() == expected;
  output.close();
  if (!success) return false; // The live file was never opened in write mode.
  if (filesystem.exists(path)) {
    if (filesystem.exists(backup) && !filesystem.remove(backup)) return false;
    if (!filesystem.rename(path, backup)) return false;
  }
  if (!filesystem.rename(temporary, path)) {
    if (!filesystem.exists(path) && filesystem.exists(backup)) filesystem.rename(backup, path);
    return false;
  }
  return true;
}

uint8_t splitCsv(char *line, char **fields, uint8_t capacity) {
  uint8_t count = 1;
  fields[0] = line;
  for (char *p = line; *p && count < capacity; ++p) {
    if (*p == ',') { *p = '\0'; fields[count++] = p + 1; }
  }
  return count;
}

bool parseNumber(const char *text, double &value) {
  if (!text || !*text) return false;
  char *end = nullptr;
  value = strtod(text, &end);
  if (end == text || !isfinite(value)) return false;
  while (*end && isspace((unsigned char)*end)) ++end;
  return *end == '\0';
}

bool parseCoordinate(const char *lat, const char *lon, GeoPoint &point) {
  double latitude = 0, longitude = 0;
  if (!parseNumber(lat, latitude) || !parseNumber(lon, longitude) ||
      floor(latitude) != latitude || floor(longitude) != longitude ||
      latitude < -90000000.0 || latitude > 90000000.0 ||
      longitude < -180000000.0 || longitude > 180000000.0) return false;
  point = {(int32_t)latitude, (int32_t)longitude};
  return validPoint(point);
}

NavigationData::WaypointType parseType(const char *text) {
  using Type = NavigationData::WaypointType;
  if (!strcmp(text, "Camp")) return Type::Camp;
  if (!strcmp(text, "Trailhead")) return Type::Trailhead;
  if (!strcmp(text, "Water")) return Type::Water;
  if (!strcmp(text, "Vehicle")) return Type::Vehicle;
  if (!strcmp(text, "Hazard")) return Type::Hazard;
  if (!strcmp(text, "Home")) return Type::Home;
  return Type::Custom;
}

bool parseWaypoint(char *line, NavigationData::Waypoint &waypoint) {
  uint8_t commas = 0;
  for (const char *p = line; *p; ++p) if (*p == ',') ++commas;
  if ((commas == 5||commas==6) && !checksumValid(line)) return false;
  char *fields[8];
  const uint8_t count = splitCsv(line, fields, 8);
  if (count > 7 || commas > 6 || count < 3) return false;
  const bool typed = count >= 5;
  const uint8_t offset = typed ? 1 : 0;
  if (count < 3 + offset || !parseCoordinate(fields[1 + offset],
                                            fields[2 + offset], waypoint.point)) return false;
  waypoint.type = typed ? parseType(fields[0]) : NavigationData::WaypointType::Custom;
  safeLabel(waypoint.label, sizeof(waypoint.label), fields[offset]);
  waypoint.time = count > 3 + offset ? (uint32_t)strtoul(fields[3 + offset], nullptr, 10) : 0;
  if(count==7){char *end=nullptr;unsigned long long id=strtoull(fields[5],&end,10);if(!*fields[5]||*end||id>UINT32_MAX)return false;waypoint.recordId=(uint32_t)id;}
  return true;
}

bool parseTrack(char *line, NavigationData::RoutePoint &point) {
  uint8_t commas = 0;
  for (const char *p = line; *p; ++p) if (*p == ',') ++commas;
  if (commas > 5 || (commas == 5 && !checksumValid(line))) return false;
  char *fields[6]; const uint8_t count = splitCsv(line, fields, 6);
  if (count < 2 || !parseCoordinate(fields[0], fields[1], point.point)) return false;
  if (count >= 3) {
    double time = 0;
    if (!parseNumber(fields[2], time) || time < 0 || time > 4294967295.0 || floor(time) != time)
      return false;
  }
  if (count >= 4 && fields[3][0]) {
    double altitude = 0;
    if (!parseNumber(fields[3], altitude) || altitude < -12000 || altitude > 12000) return false;
    point.altitudeMeters = (float)altitude;
  }
  if (count >= 5) {
    if (strcmp(fields[4], "0") && strcmp(fields[4], "1")) return false;
    point.breakBefore = fields[4][0] == '1';
  }
  return true;
}

// cursor starts at the current record's beginning. Read the preceding line
// using blocks, rather than performing an SD seek for every character.
bool previousTrackLine(File &file, size_t &cursor, char *line, size_t capacity) {
  uint8_t block[128]; size_t used = 0; bool started = false, oversized = false;
  while (cursor) {
    BackgroundService::run();
    const size_t start = cursor > sizeof(block) ? cursor - sizeof(block) : 0;
    const size_t count = cursor - start;
    if (!file.seek((uint32_t)start) || file.readBytes((char *)block, count) != count) return false;
    for (size_t i = count; i > 0; --i) {
      const char c = (char)block[i - 1];
      if (!started && (c == '\n' || c == '\r')) continue;
      if (c == '\n') {
        cursor = start + i;
        std::reverse(line, line + used);
        line[used] = '\0'; return !oversized && used;
      }
      if (c == '\r') continue;
      started = true;
      if (used + 1 < capacity) line[used++] = c;
      else oversized = true;
    }
    cursor = start;
  }
  std::reverse(line, line + used);
  line[used] = '\0'; return !oversized && used;
}

void addElevation(float elevation, bool newSegment, float &anchor,
                  float &ascent, float &descent) {
  if (newSegment || !isfinite(elevation)) { anchor = elevation; return; }
  if (!isfinite(anchor)) { anchor = elevation; return; }
  const float change = elevation - anchor;
  // A deadband retains gentle climbs while suppressing small GPS noise.
  if (fabsf(change) >= kElevationStepMeters) {
    if (change > 0) ascent += change;
    else descent -= change;
    anchor = elevation;
  }
}

// Read one XML tag without allocating a String. Quotes can contain '>'.
bool readTag(File &file, char *tag, size_t capacity) {
  size_t used = 0;
  char quote = 0;
  bool oversized = false;
  bool comment = false, cdata = false;
  char previous = 0, beforePrevious = 0;
  while (file.available()) {
    BackgroundService::run();
    const int value=file.read();
    if(value<0){file.close();return false;}
    const char c = (char)value;
    if (comment || cdata) {
      if (c == '>' && ((comment && previous == '-' && beforePrevious == '-') ||
                       (cdata && previous == ']' && beforePrevious == ']'))) {
        tag[used] = '\0'; return true;
      }
    } else if (!quote && c == '>') { tag[used] = '\0'; return !oversized; }
    if (!comment && !cdata && (c == '\'' || c == '"')) {
      if (!quote) quote = c;
      else if (quote == c) quote = 0;
    }
    if (used + 1 < capacity) tag[used++] = c;
    else oversized = true;
    if (used == 3 && !memcmp(tag, "!--", 3)) { comment = true; quote = 0; }
    if (used == 8 && !memcmp(tag, "![CDATA[", 8)) { cdata = true; quote = 0; }
    beforePrevious = previous; previous = c;
  }
  tag[used] = '\0';
  return false;
}

bool attributeNumber(const char *tag, const char *wanted, double &number) {
  const char *p = tag;
  while (*p && !isspace((unsigned char)*p)) ++p; // Skip the element name.
  while (*p) {
    while (*p && (isspace((unsigned char)*p) || *p == '/')) ++p;
    const char *name = p;
    while (*p && *p != '=' && !isspace((unsigned char)*p)) ++p;
    const size_t nameLength = (size_t)(p - name);
    while (isspace((unsigned char)*p)) ++p;
    if (*p != '=') { if (*p) ++p; continue; }
    ++p;
    while (isspace((unsigned char)*p)) ++p;
    if (*p != '\'' && *p != '"') return false;
    const char quote = *p++;
    const char *value = p;
    while (*p && *p != quote) ++p;
    if (!*p) return false;
    if (nameLength == strlen(wanted) && !strncmp(name, wanted, nameLength)) {
      char numeric[48];
      const size_t length = (size_t)(p - value);
      if (!length || length >= sizeof(numeric)) return false;
      memcpy(numeric, value, length); numeric[length] = '\0';
      return parseNumber(numeric, number);
    }
    ++p;
  }
  return false;
}

using GpxVisitor = void (*)(const NavigationData::RoutePoint &, void *);

bool scanGpx(File &file, GpxVisitor visitor, void *context) {
  char tag[1024];
  bool inPoint = false, pendingBreak = true, rootSeen = false, rootClosed = false;
  NavigationData::RoutePoint point;
  while (file.available()) {
    BackgroundService::run();
    const int value=file.read();
    if(value<0){file.close();return false;}
    if (value != '<') continue;
    if (!readTag(file, tag, sizeof(tag))) return false;
    char *name = tag;
    while (isspace((unsigned char)*name)) ++name;
    const bool closing = *name == '/';
    if (closing) ++name;
    if (*name == '!' || *name == '?') continue;
    char localName[24];
    size_t n = 0;
    while (name[n] && !isspace((unsigned char)name[n]) && name[n] != '/') ++n;
    if (!n || n >= sizeof(localName)) continue;
    memcpy(localName, name, n); localName[n] = '\0';
    const char *local = strrchr(localName, ':');
    local = local ? local + 1 : localName;
    const size_t tagLength = strlen(tag);
    const bool selfClosing = tagLength && tag[tagLength - 1] == '/';
    if (!strcmp(local, "gpx")) {
      if (closing) rootClosed = true;
      else rootSeen = true;
    }
    const bool coordinateTag = !strcmp(local, "trkpt") || !strcmp(local, "rtept");
    if (!strcmp(local, "trkseg") || !strcmp(local, "trk") || !strcmp(local, "rte")) {
      pendingBreak = true;
    } else if (coordinateTag && !closing) {
      double lat = 0, lon = 0;
      inPoint = attributeNumber(name, "lat", lat) && attributeNumber(name, "lon", lon) &&
                lat >= -90.0 && lat <= 90.0 && lon >= -180.0 && lon <= 180.0;
      if (inPoint) {
        point = NavigationData::RoutePoint{};
        point.point = {(int32_t)lround(lat * 1000000.0), (int32_t)lround(lon * 1000000.0)};
        point.breakBefore = pendingBreak;
        if (selfClosing) { visitor(point, context); inPoint = false; pendingBreak = false; }
      } else pendingBreak = true;
    } else if (!strcmp(local, "ele") && !closing && inPoint) {
      char text[48]; size_t used = 0;
      while (file.available() && file.peek() != '<') {
        BackgroundService::run();
          const int value=file.read();
          if(value<0){file.close();return false;}
          const char c = (char)value;
        if (used + 1 < sizeof(text)) text[used++] = c;
      }
      text[used] = '\0';
      double elevation = 0;
      if (parseNumber(text, elevation) && elevation >= -12000.0 && elevation <= 12000.0)
        point.altitudeMeters = (float)elevation;
    } else if (coordinateTag && closing && inPoint) {
      visitor(point, context); inPoint = false; pendingBreak = false;
    }
  }
  return rootSeen && rootClosed && !inPoint;
}

struct RouteScan {
  NavigationData *data;
  bool retain = false;
  uint32_t count = 0;
  uint16_t wantedCount = 0;
  uint16_t selected = 0;
  float cumulative = 0;
  float altitudeAnchor = NAN;
  NavigationData::RoutePoint previous;
  bool havePrevious = false;
  bool crossedBreak = true;
  bool connected = false, indexGood = true;
  uint32_t fingerprint = 2166136261UL;
  RouteIndex *index = nullptr;
};

void visitRoute(const NavigationData::RoutePoint &source, void *context) {
  RouteScan &scan = *static_cast<RouteScan *>(context);
  NavigationData &data = *scan.data;
  if (scan.havePrevious && !source.breakBefore)
    scan.cumulative += NavigationData::distanceMeters(scan.previous.point, source.point);
  if(scan.havePrevious&&!source.breakBefore&&scan.cumulative>scan.previous.cumulativeMeters)scan.connected=true;
  scan.fingerprint=RouteIndex::fingerprint(scan.fingerprint,source.point,source.altitudeMeters,scan.cumulative,source.breakBefore);
  if(scan.index&&scan.indexGood)scan.indexGood=scan.index->append(source.point,source.altitudeMeters,scan.cumulative,source.breakBefore);
  if (!scan.retain) {
    addElevation(source.altitudeMeters, source.breakBefore, scan.altitudeAnchor,
                 data.routeAscentMeters, data.routeDescentMeters);
    if (isfinite(source.altitudeMeters)) {
      if (!data.routeHasElevation) data.routeMinAltitude = data.routeMaxAltitude = source.altitudeMeters;
      else {
        data.routeMinAltitude = fminf(data.routeMinAltitude, source.altitudeMeters);
        data.routeMaxAltitude = fmaxf(data.routeMaxAltitude, source.altitudeMeters);
      }
      data.routeHasElevation = true;
    }
  } else {
    scan.crossedBreak = scan.crossedBreak || source.breakBefore;
    // Two passes allow uniform thinning, with both endpoints guaranteed.
    const uint32_t wantedIndex = scan.wantedCount <= 1 ? 0 :
      (uint32_t)((uint64_t)scan.selected * (data.sourceRoutePointCount - 1) /
                 (scan.wantedCount - 1));
    if (scan.selected < scan.wantedCount && scan.count == wantedIndex) {
      NavigationData::RoutePoint &kept = data.route[scan.selected++];
      kept = source;
      kept.cumulativeMeters = scan.cumulative;
      kept.breakBefore = scan.crossedBreak;
      scan.crossedBreak = false;
    }
  }
  scan.previous = source;
  scan.previous.cumulativeMeters=scan.cumulative;
  scan.havePrevious = true;
  ++scan.count;
}

} // namespace

NavigationData::NavigationData(fs::FS &filesystem) : _fs(filesystem), _routeIndex(filesystem) {
  copyText(_waypointPath, sizeof(_waypointPath), CONFIG_WAYPOINT_PATH);
  copyText(_trackPath, sizeof(_trackPath), CONFIG_TRACK_LOG_PATH);
  copyText(_trackReadPath, sizeof(_trackReadPath), CONFIG_TRACK_LOG_PATH);
}

void NavigationData::error(const char *message) { copyText(lastError, sizeof(lastError), message); }

const char *NavigationData::waypointTypeLabel(WaypointType type) {
  switch (type) {
    case WaypointType::Camp: return "Camp";
    case WaypointType::Trailhead: return "Trailhead";
    case WaypointType::Water: return "Water";
    case WaypointType::Vehicle: return "Vehicle";
    case WaypointType::Hazard: return "Hazard";
    case WaypointType::Home: return "Home";
    default: return "Custom";
  }
}

float NavigationData::distanceMeters(const GeoPoint &a, const GeoPoint &b) {
  const double lat1 = a.latE6 / 1000000.0 * kRadians;
  const double lat2 = b.latE6 / 1000000.0 * kRadians;
  const double dLat = lat2 - lat1;
  const double dLon = ((double)b.lonE6 - a.lonE6) / 1000000.0 * kRadians;
  const double haversine = pow(sin(dLat / 2), 2) + cos(lat1) * cos(lat2) * pow(sin(dLon / 2), 2);
  return (float)(2 * kEarthMeters * asin(sqrt(fmax(0.0, fmin(1.0, haversine)))));
}

float NavigationData::bearingDegrees(const GeoPoint &a, const GeoPoint &b) {
  const double lat1 = a.latE6 / 1000000.0 * kRadians;
  const double lat2 = b.latE6 / 1000000.0 * kRadians;
  const double dLon = ((double)b.lonE6 - a.lonE6) / 1000000.0 * kRadians;
  const double y = sin(dLon) * cos(lat2);
  const double x = cos(lat1) * sin(lat2) - sin(lat1) * cos(lat2) * cos(dLon);
  double degrees = atan2(y, x) / kRadians;
  if (degrees < 0) degrees += 360;
  return (float)degrees;
}

bool NavigationData::loadRoute(const char *path) {
  _routeIndex.invalidate();
  routeCount = 0; sourceRoutePointCount = 0;
  routeDistanceMeters = routeAscentMeters = routeDescentMeters = 0;
  routeMinAltitude = routeMaxAltitude = NAN; routeHasElevation = false;
  File file = _fs.open(path, FILE_READ);
  if (!file) { error("Put your planned hike in /routes/active.gpx"); return false; }
  RouteScan countScan{}; countScan.data = this;
  if (!scanGpx(file, visitRoute, &countScan)) {
    const bool readFailed=!file;
    file.close(); error(readFailed?"GPX SD read failed; reload route":"GPX is incomplete or has oversized XML tags"); return false;
  }
  file.close();
  sourceRoutePointCount = countScan.count;
  routeDistanceMeters = countScan.cumulative;
  if (sourceRoutePointCount < 2) { error("GPX needs at least two route or track points"); return false; }
  if(sourceRoutePointCount>CONFIG_MAX_ROUTE_SOURCE_POINTS){error("GPX exceeds source point limit in config.h");return false;}
  if(!countScan.connected){error("GPX has no connected route segments");return false;}
  if(!_routeIndex.beginWrite(sourceRoutePointCount,routeDistanceMeters,countScan.fingerprint)){
    error("Cannot create full GPX guidance index on SD");return false;
  }
  file = _fs.open(path, FILE_READ);
  if (!file) { error("Cannot reopen GPX file"); return false; }
  RouteScan keepScan{}; keepScan.data = this; keepScan.retain = true;
  keepScan.index=&_routeIndex;
  keepScan.wantedCount = (uint16_t)(sourceRoutePointCount < MAX_ROUTE_POINTS ? sourceRoutePointCount : MAX_ROUTE_POINTS);
  const bool complete = scanGpx(file, visitRoute, &keepScan);
  const bool readFailed=!file;
  file.close();
  if (!complete || keepScan.count != sourceRoutePointCount || keepScan.fingerprint!=countScan.fingerprint) {
    _routeIndex.invalidate();
    error(readFailed?"GPX SD read failed; reload route":"GPX changed while it was loading"); return false;
  }
  routeCount = keepScan.selected;
  if (!keepScan.indexGood||!_routeIndex.finish()) {
    routeCount = 0;
    error("GPX guidance index write failed; reload route"); return false;
  }
  error("");
  return routeCount >= 2;
}

NavigationData::RouteProjection NavigationData::projectRoute(
    const GeoPoint &position, float progressHintMeters, float headingHintDegrees) const {
  RouteProjection result;
  if(!routeCount)return result;
  const auto full=_routeIndex.project(position,progressHintMeters,headingHintDegrees);
  result.valid=full.valid;result.dataError=full.dataError;
  if(!full.valid)return result;
  result.offRouteMeters=full.offRouteMeters;result.traveledMeters=full.traveledMeters;
  result.remainingMeters=full.remainingMeters;result.altitudeMeters=full.altitudeMeters;
  result.nextSourceIndex=full.nextSourceIndex;result.target=full.target;result.nearest=full.nearest;
  uint16_t displayIndex=1;
  while(displayIndex+1<routeCount&&route[displayIndex].cumulativeMeters<full.traveledMeters)++displayIndex;
  result.nextIndex=displayIndex;
  return result;
}

bool NavigationData::loadWaypointState(){
  _waypointStateCount=0;_waypointState.reset();
  constexpr const char *path="/waypoints/.state.bin";recoverReplacement(_fs,path);
  File f=_fs.open(path,FILE_READ);if(!f)return true;
  char magic[8];uint32_t count=0,checksum=0;
  static_assert(sizeof(WaypointState)==120,"Waypoint state layout");
  if(f.read((uint8_t*)magic,8)!=8||memcmp(magic,"FMWPTS01",8)||f.read((uint8_t*)&count,4)!=4||f.read((uint8_t*)&checksum,4)!=4||count>128||f.size()!=16+count*sizeof(WaypointState)){
    error("Waypoint state invalid; legacy data preserved");return false;
  }
  _waypointState.reset(new(std::nothrow) WaypointState[128]);if(!_waypointState){error("Waypoint state memory unavailable");return false;}
  const size_t bytes=count*sizeof(WaypointState);
  if(f.read((uint8_t*)_waypointState.get(),bytes)!=bytes||recordChecksum((char*)_waypointState.get(),bytes)!=checksum){error("Waypoint state read / checksum failed");_waypointState.reset();return false;}
  for(unsigned i=0;i<count;++i){auto &s=_waypointState[i];if(s.originType>6||s.type>6||s.flags>7||!validPoint({s.lat,s.lon})||!validPoint({s.originLat,s.originLon})||!memchr(s.name,0,40)||!memchr(s.originName,0,40)){error("Waypoint state record invalid");_waypointState.reset();return false;}}
  _waypointStateCount=count;return true;
}
bool NavigationData::applyWaypointState(Waypoint &w,uint32_t ordinal)const{
  for(unsigned i=0;i<_waypointStateCount;++i){const auto &s=_waypointState[i];
    if(s.originOrdinal==ordinal&&s.originLat==w.point.latE6&&s.originLon==w.point.lonE6&&s.originTime==w.time&&s.originType==(uint32_t)w.type&&!strcmp(s.originName,w.label)){
      if(s.flags&6)return false;w.point={s.lat,s.lon};w.time=s.time;w.type=(WaypointType)s.type;safeLabel(w.label,sizeof(w.label),s.name);w.favorite=s.flags&1;return true;
    }
  }return true;
}
bool NavigationData::writeWaypointState(uint16_t index,const Waypoint &updated,uint32_t flags){
  if(index>=waypointCount||!validPoint(updated.point)){error("Waypoint selection invalid");return false;}
  const Waypoint origin=_waypointOriginal[index];const uint32_t ordinal=_waypointOriginalIndex[index];
  if(!loadWaypointState())return false;
  if(!_waypointState)_waypointState.reset(new(std::nothrow) WaypointState[128]);
  if(!_waypointState){error("Waypoint state memory unavailable");return false;}
  unsigned entry=0;
  for(;entry<_waypointStateCount;++entry){const auto &s=_waypointState[entry];if(s.originOrdinal==ordinal&&s.originLat==origin.point.latE6&&s.originLon==origin.point.lonE6&&s.originTime==origin.time&&s.originType==(uint32_t)origin.type&&!strcmp(s.originName,origin.label))break;}
  if(entry>=128){error("Waypoint edit history full (128 entries)");return false;}
  WaypointState state;state.originLat=origin.point.latE6;state.originLon=origin.point.lonE6;state.originTime=origin.time;state.originType=(uint32_t)origin.type;state.originOrdinal=ordinal;safeLabel(state.originName,40,origin.label);
  state.lat=updated.point.latE6;state.lon=updated.point.lonE6;state.time=updated.time;state.type=(uint32_t)updated.type;safeLabel(state.name,40,updated.label);state.flags=flags;
  if(flags&2){
    const char *archive="/waypoints/.hidden.bin";File existing=_fs.open(archive,FILE_READ);const bool first=!existing;
    char magic[8];if(existing&&(existing.read((uint8_t*)magic,8)!=8||memcmp(magic,"FMHIDE01",8)||(existing.size()-8)%124)){error("Hidden waypoint archive invalid; originals kept");return false;}const size_t archivePrefix=first?0:existing.size();existing.close();
    char bytes[132];size_t offset=first?8:0;if(first)memcpy(bytes,"FMHIDE01",8);memcpy(bytes+offset,&state,sizeof(state));uint32_t crc=recordChecksum((char*)&state,sizeof(state));memcpy(bytes+offset+sizeof(state),&crc,4);
    if(!replaceFile(_fs,archive,bytes,offset+124,false,archivePrefix)){error("Hidden waypoint archive write failed");return false;}
  }
  const uint32_t count=std::max<uint32_t>(_waypointStateCount,entry+1);
  const size_t size=16+count*sizeof(WaypointState);std::unique_ptr<char[]> payload(new(std::nothrow) char[size]);if(!payload){error("Waypoint save memory unavailable");return false;}
  _waypointState[entry]=state;
  memcpy(payload.get(),"FMWPTS01",8);memcpy(payload.get()+8,&count,4);uint32_t crc=recordChecksum((char*)_waypointState.get(),count*sizeof(WaypointState));memcpy(payload.get()+12,&crc,4);memcpy(payload.get()+16,_waypointState.get(),count*sizeof(WaypointState));
  if(!replaceFile(_fs,"/waypoints/.state.bin",payload.get(),size)){loadWaypointState();error("Waypoint edit failed; previous state kept");return false;}
  char path[96];copyText(path,sizeof(path),_waypointPath);return loadWaypoints(path);
}
bool NavigationData::editWaypoint(uint16_t index,const char *label,const GeoPoint *point,bool favorite){
  if(index>=waypointCount){error("Waypoint selection invalid");return false;}Waypoint next=waypoints[index];if(label)safeLabel(next.label,sizeof(next.label),label);if(point)next.point=*point;next.favorite=favorite;
  return writeWaypointState(index,next,favorite?1:0);
}
bool NavigationData::removeWaypoint(uint16_t index,bool hide){
  if(index>=waypointCount){error("Waypoint selection invalid");return false;}return writeWaypointState(index,waypoints[index],(waypoints[index].favorite?1:0)|(hide?2:4));
}
bool NavigationData::loadHome() {
  _homeReadFailed=false;
  _homeFallbackUnrestored = false;
  recoverReplacement(_fs, kHomePath);
  File file = _fs.open(kHomePath, FILE_READ);
  if (!file) file = _fs.open("/waypoints/home.csv.bak", FILE_READ);
  if (!file) return false;
  char line[160]; Waypoint loaded;
  const bool valid = readLine(file, line, sizeof(line)) && parseWaypoint(line, loaded);
  if(!file){_homeReadFailed=true;error("Home SD read failed; saved files untouched");return false;}
  file.close();
  if (!valid) {
    file = _fs.open("/waypoints/home.csv.bak", FILE_READ);
    if (!file || !readLine(file, line, sizeof(line)) || !parseWaypoint(line, loaded)) {
      if(!file&&_fs.exists("/waypoints/home.csv.bak")){
        _homeReadFailed=true;error("Home backup SD read failed; saved files untouched");
      }
      file.close(); return false;
    }
    file.close();
    _homeFallbackUnrestored = !restoreInvalidFile(_fs, kHomePath, "/waypoints/home.csv.bak");
  }
  loaded.type = WaypointType::Home;_homeOriginal=loaded;_homeOriginalIndex=loaded.recordId;_homeSuppressed=!applyWaypointState(loaded,loaded.recordId);
  if(_homeSuppressed){homeValid=false;return true;}home = loaded; homeValid = true;
  return true;
}

bool NavigationData::loadWaypoints(const char *path) {
  _waypointSourceLoaded=false;
  if (!path || strlen(path) >= sizeof(_waypointPath)) {
    error("Waypoint path is too long"); return false;
  }
  recoverReplacement(_fs, path);
  if(!loadWaypointState()){waypointCount=0;homeValid=false;return false;}_homeSuppressed=false;
  copyText(_waypointPath, sizeof(_waypointPath), path);
  waypointCount = 0; homeValid = false;_sourceWaypointCount=0;
  File file = _fs.open(path, FILE_READ);
  if (!file) {
    char backup[112]; snprintf(backup, sizeof(backup), "%s.bak", path);
    file = _fs.open(backup, FILE_READ);
  }
  if (file) {
    char line[160];
    while (file.available()) {
      Waypoint loaded;
      const bool readable=readLine(file,line,sizeof(line));
      if(!file){waypointCount=0;homeValid=false;error("Waypoint SD read failed; reload required");return false;}
      if (!readable || !parseWaypoint(line, loaded)) continue;
      const Waypoint original=loaded;const uint32_t ordinal=_sourceWaypointCount++;if(!applyWaypointState(loaded,ordinal))continue;
      if (loaded.type == WaypointType::Home) { home = loaded; homeValid = true;_homeOriginal=original;_homeOriginalIndex=ordinal; }
      if (waypointCount < MAX_WAYPOINTS){_waypointOriginal[waypointCount]=original;_waypointOriginalIndex[waypointCount]=ordinal;waypoints[waypointCount++]=loaded;}
    }
    file.close();
  }
  loadHome();
  if(_homeReadFailed){waypointCount=0;homeValid=false;return false;}
  if(_homeSuppressed){for(unsigned i=0;i<waypointCount;){if(waypoints[i].type==WaypointType::Home){for(unsigned j=i;j+1<waypointCount;++j){waypoints[j]=waypoints[j+1];_waypointOriginal[j]=_waypointOriginal[j+1];_waypointOriginalIndex[j]=_waypointOriginalIndex[j+1];}--waypointCount;}else ++i;}}
  if (homeValid) {
    bool found = false;
    for (uint16_t i = 0; i < waypointCount; ++i) {
      if (waypoints[i].type == WaypointType::Home) { waypoints[i] = home;_waypointOriginal[i]=_homeOriginal;_waypointOriginalIndex[i]=_homeOriginalIndex; found = true; break; }
    }
    if (!found && waypointCount < MAX_WAYPOINTS){_waypointOriginal[waypointCount]=_homeOriginal;_waypointOriginalIndex[waypointCount]=_homeOriginalIndex;waypoints[waypointCount++] = home;}
  }
  _waypointSourceLoaded=true;error("");
  return true;
}

bool NavigationData::setHome(const GeoPoint &point, const char *label, uint32_t time) {
  if (!validPoint(point)) { error("Home needs a valid GPS coordinate"); return false; }
  if(!_waypointSourceLoaded){char path[96];copyText(path,sizeof(path),_waypointPath);if(!loadWaypoints(path))return false;}
  loadHome();
  if(_homeReadFailed){error("Home SD read failed; saved home kept");return false;}
  if (_homeFallbackUnrestored) {
    error("Damaged home cannot be replaced; good backup kept"); return false;
  }
  if (!ensureParent(_fs, kHomePath)) { error("Cannot create waypoint folder"); return false; }
  Waypoint saved; saved.point = point; saved.time = time; saved.type = WaypointType::Home;
  saved.recordId=_homeOriginal.recordId>=UINT32_MAX-1||_homeOriginal.recordId<0x80000000UL?0x80000000UL:_homeOriginal.recordId+1;
  safeLabel(saved.label, sizeof(saved.label), label && *label ? label : "Home");
  char record[160];
  const int prefix = snprintf(record, sizeof(record), "Home,%s,%ld,%ld,%lu,%lu", saved.label,
                              (long)point.latE6, (long)point.lonE6, (unsigned long)time,(unsigned long)saved.recordId);
  size_t length = 0;
  if (prefix < 0 || (size_t)prefix >= sizeof(record) || !finishRecord(record, sizeof(record), length) ||
      !replaceFile(_fs, kHomePath, record, length)) {
    error("Home save failed; previous home kept"); return false;
  }
  home = saved; homeValid = true;_homeOriginal=saved;_homeOriginalIndex=saved.recordId;_homeSuppressed=false;
  bool found = false;
  for (uint16_t i = 0; i < waypointCount; ++i) {
    if (waypoints[i].type == WaypointType::Home) { waypoints[i] = saved;_waypointOriginal[i]=saved;_waypointOriginalIndex[i]=saved.recordId; found = true; break; }
  }
  if (!found && waypointCount < MAX_WAYPOINTS){_waypointOriginal[waypointCount]=saved;_waypointOriginalIndex[waypointCount]=saved.recordId;waypoints[waypointCount++] = saved;}
  error(""); return true;
}

bool NavigationData::saveWaypoint(WaypointType type, const GeoPoint &point,
                                  const char *label, uint32_t time) {
  if (type == WaypointType::Home) return setHome(point, label, time);
  if(!_waypointSourceLoaded){char path[96];copyText(path,sizeof(path),_waypointPath);if(!loadWaypoints(path))return false;}
  if (!validPoint(point)) { error("Waypoint needs a valid GPS coordinate"); return false; }
  if (waypointCount == MAX_WAYPOINTS) { error("Waypoint list is full (64 saved places)"); return false; }
  if (!ensureParent(_fs, _waypointPath)) { error("Cannot create waypoint folder"); return false; }
  Waypoint saved; saved.point = point; saved.time = time; saved.type = type;
  safeLabel(saved.label, sizeof(saved.label), label && *label ? label : waypointTypeLabel(type));
  char record[160];
  const int prefix = snprintf(record, sizeof(record), "%s,%s,%ld,%ld,%lu", waypointTypeLabel(type),
                              saved.label, (long)point.latE6, (long)point.lonE6, (unsigned long)time);
  size_t length = 0;
  if (prefix < 0 || (size_t)prefix >= sizeof(record) || !finishRecord(record, sizeof(record), length) ||
      !replaceFile(_fs, _waypointPath, record, length, true)) {
    error("Waypoint save failed; previous places kept"); return false;
  }
  _waypointOriginal[waypointCount]=saved;_waypointOriginalIndex[waypointCount]=_sourceWaypointCount++;waypoints[waypointCount++] = saved;
  error(""); return true;
}

void NavigationData::retainBreadcrumb(const RoutePoint &point) {
  if (breadcrumbCount == MAX_BREADCRUMBS) {
    uint16_t used = 0;
    bool crossedBreak = false;
    for (uint16_t i = 0; i < breadcrumbCount; ++i) {
      crossedBreak = crossedBreak || breadcrumbs[i].breakBefore;
      if ((i % 2) == 0 || i + 1 == breadcrumbCount) {
        breadcrumbs[used] = breadcrumbs[i];
        breadcrumbs[used++].breakBefore = crossedBreak;
        crossedBreak = false;
      }
    }
    breadcrumbCount = used;
  }
  breadcrumbs[breadcrumbCount++] = point;
}

bool NavigationData::loadBreadcrumbs(const char *path) {
  if (!path || strlen(path) >= sizeof(_trackPath)) {
    error("Track path is too long"); return false;
  }
  recoverReplacement(_fs, path);
  copyText(_trackPath, sizeof(_trackPath), path);
  copyText(_trackReadPath, sizeof(_trackReadPath), path);
  breadcrumbCount = 0; sourceBreadcrumbCount = 0;
  backtrackActive = false; backtrackIndex = 0; _backtrackFile.close();
  trackDistanceMeters = trackAscentMeters = trackDescentMeters = 0;
  _trackElevationAnchor = NAN; _trackCompleteBytes = 0;
  _lastTrackRecordStart = 0; _trackTailDamaged = false;
  _trackReadFailed=false;
  _lastSegmentStartIndex=0;_lastSegmentStartMeters=0;_trackBreakNext = false;
  File file = _fs.open(path, FILE_READ);
  if (!file) {
    snprintf(_trackReadPath, sizeof(_trackReadPath), "%s.bak", path);
    file = _fs.open(_trackReadPath, FILE_READ);
  }
  if (!file) { error(""); return true; }
  char line[160]; bool pendingBreak = false;
  while (file.available()) {
    const size_t recordStart = file.position();
    bool terminated = false;
    const bool readable = readLine(file, line, sizeof(line), &terminated);
    if(!file){
      _trackReadFailed=true;breadcrumbCount=0;sourceBreadcrumbCount=0;
      trackDistanceMeters=trackAscentMeters=trackDescentMeters=0;
      _trackCompleteBytes=0;_trackTailDamaged=false;
      error("Track SD read failed; reload before recording/backtrack");return false;
    }
    if (!terminated) {
      // An append is committed only once its final newline reaches the card.
      // Keep the interrupted bytes for recovery, but never navigate to them.
      _trackTailDamaged = true; _trackBreakNext = true; break;
    }
    _trackCompleteBytes = file.position();
    if (!readable && !line[0]) continue;
    RoutePoint loaded;
    if (!readable || !parseTrack(line, loaded)) {
      if (sourceBreadcrumbCount) pendingBreak = true;
      continue;
    }
    loaded.breakBefore = !sourceBreadcrumbCount || loaded.breakBefore || pendingBreak;
    pendingBreak = false;
    if (breadcrumbCount && !loaded.breakBefore)
      trackDistanceMeters += distanceMeters(breadcrumbs[breadcrumbCount - 1].point, loaded.point);
    loaded.cumulativeMeters = trackDistanceMeters;
    if(loaded.breakBefore){_lastSegmentStartIndex=sourceBreadcrumbCount;_lastSegmentStartMeters=trackDistanceMeters;}
    addElevation(loaded.altitudeMeters, loaded.breakBefore, _trackElevationAnchor,
                 trackAscentMeters, trackDescentMeters);
    retainBreadcrumb(loaded);
    ++sourceBreadcrumbCount; _lastTrackRecordStart = recordStart;
  }
  file.close();
  // Loading preserves the old trail for Backtrack. A later append starts a
  // recording session; the path while switched off cannot be reconstructed.
  if (pendingBreak || sourceBreadcrumbCount) _trackBreakNext = true;
  error(_trackTailDamaged ? "Interrupted track tail ignored; saved path kept" : "");
  return true;
}

bool NavigationData::appendBreadcrumb(const GeoPoint &point, uint32_t time,
                                      float altitudeMeters, bool breakBefore) {
  if(_trackReadFailed){error("Track read failed; reload before recording");return false;}
  if (backtrackActive) return true;
  _backtrackFile.close();
  if (!validPoint(point)) { error("Track point needs a valid coordinate"); return false; }
  if (!recoverReplacement(_fs, _trackPath)) {
    error("Track backup kept; SD recovery is unavailable"); return false;
  }
  copyText(_trackReadPath, sizeof(_trackReadPath), _trackPath);
  if (!ensureParent(_fs, _trackPath)) { error("Cannot create track folder"); return false; }
  const bool startSegment = !sourceBreadcrumbCount || breakBefore || _trackBreakNext;
  if (isfinite(altitudeMeters) && (altitudeMeters < -12000 || altitudeMeters > 12000))
    altitudeMeters = NAN;
  char record[112]; int prefix;
  if (isfinite(altitudeMeters))
    prefix = snprintf(record, sizeof(record), "%ld,%ld,%lu,%.2f,%u", (long)point.latE6,
                       (long)point.lonE6, (unsigned long)time, altitudeMeters, startSegment ? 1 : 0);
  else
    prefix = snprintf(record, sizeof(record), "%ld,%ld,%lu,,%u", (long)point.latE6,
                       (long)point.lonE6, (unsigned long)time, startSegment ? 1 : 0);
  size_t length = 0;
  if (prefix < 0 || (size_t)prefix >= sizeof(record) || !finishRecord(record, sizeof(record), length)) {
    error("Track record is out of range"); return false;
  }
  size_t recordStart = _trackCompleteBytes;
  if (_trackTailDamaged) {
    // Copy only committed rows to a new file. The old interrupted file remains
    // in .bak, so recovery does not erase the original bytes.
    if (!replaceFile(_fs, _trackPath, record, length, false, _trackCompleteBytes)) {
      error("Track recovery failed; previous path kept"); return false;
    }
    _trackTailDamaged = false;
  } else {
    File file = _fs.open(_trackPath, FILE_APPEND);
    if (!file) { error("Cannot open track file on SD"); return false; }
    recordStart = file.size();
    if (recordStart != _trackCompleteBytes) {
      file.close(); error("Track changed; reload it before recording"); return false;
    }
    const size_t written = file.write((const uint8_t *)record, length);
    file.flush();
    const bool complete = written == length && file.size() == recordStart + length;
    file.close();
    if (!complete) {
      _trackTailDamaged = true; _trackBreakNext = true;
      error("Interrupted track write; previous path kept"); return false;
    }
  }
  if (breadcrumbCount && !startSegment)
    trackDistanceMeters += distanceMeters(breadcrumbs[breadcrumbCount - 1].point, point);
  RoutePoint kept; kept.point = point; kept.altitudeMeters = altitudeMeters;
  kept.breakBefore = startSegment; kept.cumulativeMeters = trackDistanceMeters;
  addElevation(altitudeMeters, startSegment, _trackElevationAnchor, trackAscentMeters, trackDescentMeters);
  if(startSegment){_lastSegmentStartIndex=sourceBreadcrumbCount;_lastSegmentStartMeters=trackDistanceMeters;}
  retainBreadcrumb(kept); ++sourceBreadcrumbCount;
  _lastTrackRecordStart = recordStart; _trackCompleteBytes = recordStart + length;
  _trackBreakNext = false;
  error(""); return true;
}

bool NavigationData::beginBacktrack(const GeoPoint &position, float arrivalMeters) {
  if (!validPoint(position) || !isfinite(arrivalMeters) || arrivalMeters <= 0) {
    error("Backtrack needs a valid position and arrival radius"); return false;
  }
  if (sourceBreadcrumbCount < 2) { error("Record a track before using Backtrack"); return false; }
  if(_lastSegmentStartIndex==sourceBreadcrumbCount-1){
    error("Latest trail segment needs two points");return false;
  }
  _backtrackFile.close();
  _backtrackFile = _fs.open(_trackReadPath, FILE_READ);
  if (!_backtrackFile || _backtrackFile.size() < _trackCompleteBytes) {
    _backtrackFile.close(); error("Saved track is unavailable or truncated"); return false;
  }
  _backtrackFileSize = _backtrackFile.size();
  _backtrackCursor = _lastTrackRecordStart;
  _backtrackSourceIndex = sourceBreadcrumbCount - 1;
  _backtrackTarget = breadcrumbs[breadcrumbCount - 1];
  backtrackIndex = breadcrumbCount - 1; backtrackActive = true;
  error("");
  updateBacktrack(position, arrivalMeters);
  return !lastError[0];
}

bool NavigationData::updateBacktrack(const GeoPoint &position, float arrivalMeters) {
  if (!backtrackActive) { _backtrackFile.close(); return false; }
  if (!validPoint(position) || !isfinite(arrivalMeters) || arrivalMeters <= 0) return false;
  if (!_backtrackFile || _backtrackFile.size() != _backtrackFileSize) {
    backtrackActive = false; _backtrackFile.close();
    error("Saved track changed; Backtrack stopped"); return true;
  }
  bool changed = false;
  while (distanceMeters(position, _backtrackTarget.point) <= arrivalMeters) {
    if(_backtrackSourceIndex&&_backtrackTarget.breakBefore){
      backtrackActive=false;_backtrackFile.close();
      error("Trail gap reached; Backtrack stopped");return true;
    }
    if (!_backtrackSourceIndex) {
      backtrackActive = false; _backtrackFile.close(); return true;
    }
    char line[160]; RoutePoint previous;
    if (!previousTrackLine(_backtrackFile, _backtrackCursor, line, sizeof(line)) ||
        !parseTrack(line, previous)) {
      backtrackActive = false; _backtrackFile.close();
      error("Saved track is damaged; Backtrack stopped"); return true;
    }
    previous.cumulativeMeters = fmaxf(0, _backtrackTarget.cumulativeMeters -
        distanceMeters(previous.point, _backtrackTarget.point));
    _backtrackTarget = previous; --_backtrackSourceIndex; changed = true;
    while (backtrackIndex && breadcrumbs[backtrackIndex].cumulativeMeters >
                                _backtrackTarget.cumulativeMeters + 0.01f) --backtrackIndex;
  }
  return changed;
}

float NavigationData::backtrackRemaining(const GeoPoint &position) const {
  if (!backtrackActive) return 0;
  return distanceMeters(position, _backtrackTarget.point) +
         fmaxf(0,_backtrackTarget.cumulativeMeters-_lastSegmentStartMeters);
}

bool NavigationData::readWeatherNote(char *buffer, size_t capacity) const {
  if (!buffer || !capacity) return false;
  buffer[0] = '\0';
  recoverReplacement(_fs, kWeatherPath);
  File file = _fs.open(kWeatherPath, FILE_READ);
  if (!file) file = _fs.open("/notes/weather.txt.bak", FILE_READ);
  if (!file) return false;
  size_t used = 0;
  while (file.available() && used + 1 < capacity) {
    BackgroundService::run();
    const int value=file.read();
    if(value<0){file.close();buffer[0]=0;return false;}
    const char c = (char)value;
    if (c == '\r') continue;
    buffer[used++] = c;
  }
  buffer[used] = '\0'; file.close(); return true;
}

bool NavigationData::saveWeatherNote(const char *text) {
  if (!text || !ensureParent(_fs, kWeatherPath)) { error("Cannot create notes folder"); return false; }
  const size_t length = strlen(text);
  if (!replaceFile(_fs, kWeatherPath, text, length)) {
    error("Weather save failed; previous note kept"); return false;
  }
  error(""); return true;
}

bool NavigationData::saveMapBookmark(const GeoPoint &center,float scale,const char *name) {
  if(!validPoint(center)||!isfinite(scale)||scale<CONFIG_MIN_METERS_PER_PIXEL||scale>CONFIG_MAX_METERS_PER_PIXEL){
    error("Invalid map bookmark");return false;
  }
  char label[28];safeLabel(label,sizeof(label),name&&*name?name:"Map bookmark");
  char record[128];snprintf(record,sizeof(record),"%s,%ld,%ld,%.4f",label,
    (long)center.latE6,(long)center.lonE6,scale);
  size_t length=0;
  if(!finishRecord(record,sizeof(record),length)||
     !replaceFile(_fs,CONFIG_BOOKMARK_PATH,record,length,true)){
    error("Bookmark save failed; previous list kept");return false;
  }error("");return true;
}

uint8_t NavigationData::loadMapBookmarks(MapBookmark *bookmarks,uint8_t capacity) const {
  if(!bookmarks||!capacity)return 0;
  recoverReplacement(_fs,CONFIG_BOOKMARK_PATH);
  File file=_fs.open(CONFIG_BOOKMARK_PATH,FILE_READ);
  if(!file){char backup[112];snprintf(backup,sizeof(backup),"%s.bak",CONFIG_BOOKMARK_PATH);file=_fs.open(backup,FILE_READ);}
  if(!file)return 0;
  uint8_t count=0;char line[128];
  while(file.available()){
    bool terminated=false;
    if(!readLine(file,line,sizeof(line),&terminated)||!terminated||line[0]=='#')continue;
    const bool validChecksum=checksumValid(line);
    char *fields[6]{};const uint8_t columns=splitCsv(line,fields,6);
    if((columns!=4&&columns!=5)||(columns==5&&!validChecksum)||!*fields[0])continue;
    MapBookmark bookmark{};double scale;
    if(!parseCoordinate(fields[1],fields[2],bookmark.center)||!parseNumber(fields[3],scale)||
       scale<CONFIG_MIN_METERS_PER_PIXEL||scale>CONFIG_MAX_METERS_PER_PIXEL)continue;
    safeLabel(bookmark.name,sizeof(bookmark.name),fields[0]);bookmark.metersPerPixel=(float)scale;
    if(count==capacity){memmove(bookmarks,bookmarks+1,(capacity-1)*sizeof(MapBookmark));--count;}
    bookmarks[count++]=bookmark;
  }const bool valid=bool(file);file.close();return valid?count:0;
}
