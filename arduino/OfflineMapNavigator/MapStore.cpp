#include "MapStore.h"
#include "BackgroundService.h"
#include "config.h"
#include "MapQuality.h"
#include "MapFileReader.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace {
constexpr size_t kPackHeaderSize = 26;
constexpr size_t kLegacyRecordSize = 4;
constexpr size_t kGeometryRecordSize = 6;
struct PackHeader {
  uint16_t version;
  int32_t minLatE6;
  int32_t minLonE6;
  int32_t maxLatE6;
  int32_t maxLonE6;
  uint32_t featureCount;
};

struct FeatureHeader {
  uint8_t type;
  uint8_t minZoom;
  uint8_t pointCount;
  uint8_t nameLength;
  uint8_t kind;
  uint8_t flags;
};

static_assert(sizeof(GeoPoint) == 8, "Map pack point layout changed");

uint16_t little16(const uint8_t *p) {
  return uint16_t(p[0]) | uint16_t(uint16_t(p[1]) << 8);
}
uint32_t little32(const uint8_t *p) {
  return uint32_t(p[0]) | uint32_t(p[1]) << 8 |
         uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
}
template<class Reader> bool readPackHeader(Reader &pack, PackHeader &header) {
  uint8_t bytes[kPackHeaderSize];
  if (pack.size() < sizeof(bytes) || pack.size() > UINT32_MAX ||
      pack.read(bytes,sizeof(bytes)) != sizeof(bytes))
    return false;
  header.version = little16(bytes+4);
  if (!((!memcmp(bytes,"MPK1",4) && header.version == 1) ||
        (!memcmp(bytes,"MPK2",4) && header.version == 2))) return false;
  header.minLatE6 = int32_t(little32(bytes+6));
  header.minLonE6 = int32_t(little32(bytes+10));
  header.maxLatE6 = int32_t(little32(bytes+14));
  header.maxLonE6 = int32_t(little32(bytes+18));
  header.featureCount = little32(bytes+22);
  const size_t recordSize = header.version == 1 ? kLegacyRecordSize : kGeometryRecordSize;
  return header.featureCount <= (pack.size()-kPackHeaderSize)/(recordSize+sizeof(GeoPoint));
}

template<class Reader> bool readIndexLine(Reader &file, char *line, size_t capacity) {
  size_t used = 0;
  bool oversized = false;
  while (file.available()) {
    BackgroundService::run();
    const int value=file.read();
    if(value<0){file.close();line[0]=0;return false;}
    const char c = (char)value;
    if (c == '\n') break;
    if (c == '\r') continue;
    if (used + 1 < capacity) line[used++] = c;
    else oversized = true;
  }
  line[used] = '\0';
  // Consume the whole row, including an oversized row's tail.
  return !oversized && used != 0;
}

bool coordinateValue(const char *text, int32_t lower, int32_t upper, int32_t &value) {
  char *end = nullptr;
  if (!text || !*text) return false;
  const long long parsed = strtoll(text, &end, 10);
  if (end == text) return false;
  while (*end && isspace((unsigned char)*end)) ++end;
  if (*end || parsed < lower || parsed > upper) return false;
  value = (int32_t)parsed;
  return true;
}

bool boundsValid(int32_t minLat, int32_t minLon, int32_t maxLat, int32_t maxLon) {
  return minLat >= -90000000L && maxLat <= 90000000L &&
         minLon >= -180000000L && maxLon <= 180000000L &&
         minLat < maxLat && minLon < maxLon;
}

bool validPoint(const GeoPoint &point) {
  return point.latE6 >= -90000000L && point.latE6 <= 90000000L &&
         point.lonE6 >= -180000000L && point.lonE6 <= 180000000L;
}

bool intersects(int32_t minLat, int32_t minLon, int32_t maxLat, int32_t maxLon,
                int32_t otherMinLat, int32_t otherMinLon,
                int32_t otherMaxLat, int32_t otherMaxLon) {
  return minLat <= otherMaxLat && maxLat >= otherMinLat &&
         minLon <= otherMaxLon && maxLon >= otherMinLon;
}
} // namespace

bool MapStore::begin() {
  current_ = Tile{};
  CachedMapReader index(cache_,CONFIG_MAP_INDEX);
  if (!index) return false;
  index.close();
  return true;
}

bool MapStore::parseIndexLine(char *line, Tile &tile) const {
  // filename,minLatE6,minLonE6,maxLatE6,maxLonE6
  if (!line[0] || line[0] == '#') return false;
  char *fields[5]{};
  uint8_t count = 1;
  fields[0] = line;
  for (char *p = line; *p; ++p) {
    if (*p != ',') continue;
    if (count == 5) return false;
    *p = '\0'; fields[count++] = p + 1;
  }
  if (count != 5 || !fields[0][0] || strlen(fields[0]) >= sizeof(tile.fileName) ||
      strchr(fields[0], '/') || strchr(fields[0], '\\') || strchr(fields[0], ':') ||
      !strcmp(fields[0], ".") || !strcmp(fields[0], "..")) return false;
  if (!coordinateValue(fields[1], -90000000L, 90000000L, tile.minLatE6) ||
      !coordinateValue(fields[2], -180000000L, 180000000L, tile.minLonE6) ||
      !coordinateValue(fields[3], -90000000L, 90000000L, tile.maxLatE6) ||
      !coordinateValue(fields[4], -180000000L, 180000000L, tile.maxLonE6) ||
      !boundsValid(tile.minLatE6, tile.minLonE6, tile.maxLatE6, tile.maxLonE6)) return false;
  memcpy(tile.fileName,fields[0],strlen(fields[0])+1);
  tile.valid = true;
  return true;
}

bool MapStore::loadRows() {
  if (!cache_.enabled()) return false;
  if (rowsValid_ && rowsGeneration_ == cache_.generation()) return true;
  rowsValid_ = false; rowCount_ = 0;
  CachedMapReader index(cache_,CONFIG_MAP_INDEX);
  if (!index) return false;
  uint32_t capacity = 0;
  free(rows_); rows_ = nullptr;
  char line[128];
  while (index.available()) {
    if (!readIndexLine(index, line, sizeof(line))) continue;
    Tile tile;
    if (!parseIndexLine(line, tile)) continue;
    if (rowCount_ == capacity) {
      const uint32_t wanted = capacity ? capacity * 2 : 256;
#if defined(ARDUINO_ARCH_ESP32)
      auto *grown = (Tile *)heap_caps_realloc(rows_, wanted * sizeof(Tile), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#else
      auto *grown = (Tile *)realloc(rows_, wanted * sizeof(Tile));
#endif
      if (!grown) { free(rows_); rows_ = nullptr; rowCount_ = 0; return false; }
      rows_ = grown; capacity = wanted;
    }
    rows_[rowCount_++] = tile;
  }
  if (!index) return false;  // the card failed part way: do not keep half an index
  rowsGeneration_ = cache_.generation();
  rowsValid_ = true;
  return true;
}

// Calls visit(tile) for every index row until it returns false. False means the
// index could not be read to the end.
template<class Visit> bool MapStore::forEachTile(Visit visit) {
  if (loadRows()) {
    for (uint32_t i = 0; i < rowCount_; ++i) if (!visit(rows_[i])) break;
    return true;
  }
  CachedMapReader index(cache_,CONFIG_MAP_INDEX);
  if (!index) return false;
  char line[128];
  while (index.available()) {
    if (!readIndexLine(index, line, sizeof(line))) continue;
    Tile tile;
    if (parseIndexLine(line, tile) && !visit(tile)) break;
  }
  return bool(index);
}

bool MapStore::selectFor(const GeoPoint &position) {
  if (!validPoint(position)) { current_ = Tile{}; return false; }
  if (current_.valid && contains(position, current_.minLatE6, current_.minLonE6,
                                 current_.maxLatE6, current_.maxLonE6)) return true;
  // A failed selection must not leave the previous area's name/coverage live.
  current_ = Tile{};
  forEachTile([&](const Tile &tile) {
    if (!contains(position, tile.minLatE6, tile.minLonE6, tile.maxLatE6, tile.maxLonE6)) return true;
    char path[96];
    snprintf(path, sizeof(path), "%s/%s", CONFIG_MAPS_DIR, tile.fileName);
    CachedMapReader pack(cache_,path);
    PackHeader header{};
    const bool headerValid = pack && readPackHeader(pack,header) &&
        header.minLatE6 == tile.minLatE6 && header.minLonE6 == tile.minLonE6 &&
        header.maxLatE6 == tile.maxLatE6 && header.maxLonE6 == tile.maxLonE6;
    pack.close();
    if (!headerValid) return true;
    current_ = tile;
    return false;
  });
  return current_.valid;
}

bool MapStore::isLayerEnabled(FeatureType type, const LayerSettings &l) const {
  switch (type) {
    case FeatureType::Trail: return l.trails;
    case FeatureType::River: return l.riverNames;
    case FeatureType::Water: return l.water;
    case FeatureType::Park: return l.parks;
    case FeatureType::Contour: return l.contours;
    case FeatureType::Boundary: return l.countyLines;
    case FeatureType::Mountain: return l.mountains;
    case FeatureType::Summit: return l.summits;
    case FeatureType::Railway: return l.railways;
    case FeatureType::Building: return l.buildings;
    case FeatureType::Poi: return l.buildings;
    case FeatureType::Hazard: return l.hazards;
    default: return true;
  }
}

MapStore::ViewBounds MapStore::viewportBounds(const MapView &view,
                                            uint16_t screenWidth,
                                            uint16_t screenHeight) const {
  const double halfWidthMeters = screenWidth * view.metersPerPixel * 0.58;
  const double halfHeightMeters = screenHeight * view.metersPerPixel * 0.58;
  const double latMeters = 0.11132;
  const double lonMeters = fmax(0.000001, latMeters *
      fabs(cos(view.center.latE6 * 0.000001 * 0.017453292519943295)));
  // Saturate at the geographic limits, including near a pole.
  const double latRadius = fmin(180000000.0, ceil(halfHeightMeters / latMeters));
  const double lonRadius = fmin(360000000.0, ceil(halfWidthMeters / lonMeters));
  return {(int32_t)fmax(-90000000.0, view.center.latE6 - latRadius),
          (int32_t)fmax(-180000000.0, view.center.lonE6 - lonRadius),
          (int32_t)fmin(90000000.0, view.center.latE6 + latRadius),
          (int32_t)fmin(180000000.0, view.center.lonE6 + lonRadius)};
}

bool MapStore::viewCouldContain(const ViewBounds &bounds, const GeoPoint *points,
                                uint16_t count) const {
  for (uint16_t i = 0; i < count; ++i) {
    if (contains(points[i], bounds.minLatE6, bounds.minLonE6,
                 bounds.maxLatE6, bounds.maxLonE6)) return true;
    if (!i) continue;
    // A road or river can cross the whole screen with both endpoints outside.
    const int32_t minLat = points[i - 1].latE6 < points[i].latE6 ? points[i - 1].latE6 : points[i].latE6;
    const int32_t maxLat = points[i - 1].latE6 > points[i].latE6 ? points[i - 1].latE6 : points[i].latE6;
    const int32_t minLon = points[i - 1].lonE6 < points[i].lonE6 ? points[i - 1].lonE6 : points[i].lonE6;
    const int32_t maxLon = points[i - 1].lonE6 > points[i].lonE6 ? points[i - 1].lonE6 : points[i].lonE6;
    if (intersects(minLat, minLon, maxLat, maxLon, bounds.minLatE6,
                   bounds.minLonE6, bounds.maxLatE6, bounds.maxLonE6)) return true;
  }
  return false;
}

bool MapStore::visitTile(const Tile &tile, const ViewBounds &bounds,
                         const LayerSettings &layers, FeatureVisitor visitor,
                         void *context, uint8_t activeZoom, uint8_t quality, bool overview, bool &stopped) {
  char path[96];
  snprintf(path, sizeof(path), "%s/%s", CONFIG_MAPS_DIR, tile.fileName);
  CachedMapReader pack(cache_,path);
  if (!pack) return false;
  const size_t packSize = pack.size();
  PackHeader header{};
  if (!readPackHeader(pack,header) ||
      !boundsValid(header.minLatE6, header.minLonE6, header.maxLatE6, header.maxLonE6) ||
      header.minLatE6 != tile.minLatE6 || header.minLonE6 != tile.minLonE6 ||
      header.maxLatE6 != tile.maxLatE6 || header.maxLonE6 != tile.maxLonE6) {
    pack.close(); return false;
  }
  GeoPoint points[kMaxFeaturePoints];
  char name[kMaxNameLength + 1];
  char groupName[kMaxNameLength + 1]{};
  const size_t recordSize = header.version == 1 ? kLegacyRecordSize : kGeometryRecordSize;
  bool inFeature = false,inRing = false,haveOuter = false,ringHole = false;
  uint8_t groupType = 0,groupZoom = 0,groupKind = 0,groupNameLength = 0;
  GeoPoint previousEnd{},ringFirst{};
  uint32_t ringPoints = 0;
  bool valid = true;
  for (uint32_t i = 0; i < header.featureCount; ++i) {
    BackgroundService::run();
    if (pack.position() > packSize || packSize - pack.position() < recordSize) {
      valid = false; break;
    }
    uint8_t record[kGeometryRecordSize]{};
    if (pack.read(record,recordSize) != recordSize) {
      valid = false; break;
    }
    FeatureHeader feature{record[0],record[1],record[2],record[3],record[4],record[5]};
    if (header.version == 1) {
      feature.kind = uint8_t(feature.pointCount == 1 ? GeometryKind::Point : GeometryKind::Line);
      feature.flags = FeatureStart | FeatureEnd;
    }
    const size_t bytes = (size_t)feature.pointCount * sizeof(GeoPoint);
    const size_t remaining = (size_t)feature.nameLength + bytes;
    if (pack.position() > packSize || remaining > packSize - pack.position() ||
        !feature.pointCount || feature.pointCount > kMaxFeaturePoints ||
        feature.nameLength > kMaxNameLength || feature.type < (uint8_t)FeatureType::RoadMajor ||
        feature.type > (uint8_t)FeatureType::Hazard || feature.minZoom > 6 ||
        feature.kind > uint8_t(GeometryKind::Polygon) || (feature.flags & ~31U)) {
      valid = false; break;
    }
    const auto type = static_cast<FeatureType>(feature.type);
    const auto kind = static_cast<GeometryKind>(feature.kind);
    const bool starts = feature.flags & FeatureStart,ends = feature.flags & FeatureEnd;
    const bool startsRing = feature.flags & RingStart,endsRing = feature.flags & RingEnd;
    const bool hole = feature.flags & RingHole;
    const bool continuedRing = inRing;
    if (pack.readBytes(name,feature.nameLength) != feature.nameLength ||
        memchr(name,'\0',feature.nameLength)) {
      valid = false; break;
    }
    name[feature.nameLength] = '\0';
    if (starts) {
      if (inFeature) { valid = false; break; }
      inFeature = true; inRing = false; haveOuter = false;
      groupType = feature.type; groupZoom = feature.minZoom; groupKind = feature.kind;
      groupNameLength = feature.nameLength;
      memcpy(groupName,name,feature.nameLength+1);
    } else if (!inFeature || groupType != feature.type || groupZoom != feature.minZoom ||
               groupKind != feature.kind || groupNameLength != feature.nameLength ||
               memcmp(groupName,name,feature.nameLength)) {
      valid = false; break;
    }
    if (kind == GeometryKind::Point) {
      if (feature.pointCount != 1 || feature.flags != (FeatureStart|FeatureEnd)) {
        valid = false; break;
      }
    } else if (kind == GeometryKind::Line) {
      if (feature.pointCount < 2 || startsRing || endsRing || hole) {
        valid = false; break;
      }
    } else {
      if (feature.pointCount < 2 || (starts && (!startsRing || hole)) ||
          (ends && !endsRing)) { valid = false; break; }
      if (startsRing) {
        if (inRing || (haveOuter && !hole) || (!haveOuter && hole)) {
          valid = false; break;
        }
        inRing = true; ringHole = hole; ringPoints = 0;
        haveOuter = true;
      } else if (!inRing || hole != ringHole) { valid = false; break; }
    }
    const bool enabled = isLayerEnabled(type,layers) && feature.minZoom <= activeZoom &&
                         MapQuality::includes(type,name,quality)&&
                         (!overview||type==FeatureType::RoadMajor||type==FeatureType::Water);
    GeoPoint first{},last{};
    if (enabled) {
      if (pack.readBytes(reinterpret_cast<char *>(points),bytes) != bytes) {
        valid = false; break;
      }
      for (uint8_t j = 0; j < feature.pointCount; ++j) {
        if (!validPoint(points[j])) { valid = false; break; }
      }
      if (!valid) break;
      first = points[0]; last = points[feature.pointCount-1];
    } else {
      // Validate seam/closure framing even for hidden groups, but avoid reading
      // all their coordinates into RAM or scanning every hidden vertex.
      if (pack.readBytes(reinterpret_cast<char *>(&first),sizeof(first)) != sizeof(first)) {
        valid = false; break;
      }
      last = first;
      if (feature.pointCount > 1 &&
          (!pack.seek(uint32_t(pack.position()+bytes-2*sizeof(GeoPoint))) ||
           pack.readBytes(reinterpret_cast<char *>(&last),sizeof(last)) != sizeof(last))) {
        valid = false; break;
      }
      if (!validPoint(first) || !validPoint(last)) { valid = false; break; }
    }
    const bool needsSharedEnd = kind == GeometryKind::Line ? !starts :
                               kind == GeometryKind::Polygon && continuedRing && !startsRing;
    if (needsSharedEnd && (first.latE6 != previousEnd.latE6 || first.lonE6 != previousEnd.lonE6)) {
      valid = false; break;
    }
    if (kind == GeometryKind::Polygon) {
      if (startsRing) ringFirst = first;
      // Only the minimum closed-ring size is needed; saturate the counter so a
      // corrupt multi-gigabyte group cannot wrap around.
      if (ringPoints < 4) ringPoints += feature.pointCount-(startsRing ? 0 : 1);
      if (endsRing) {
        if (!inRing || ringPoints < 4 || last.latE6 != ringFirst.latE6 ||
            last.lonE6 != ringFirst.lonE6) { valid = false; break; }
        inRing = false;
      }
    }
    previousEnd = last;
    if (ends) {
      if (inRing) { valid = false; break; }
      inFeature = false;
    }
    if (frameOver()) {
      truncated_ = true;
      stopped = true;
      break;
    }
    FeatureGeometry geometry;
    geometry.kind = kind; geometry.flags = feature.flags;
    geometry.minLatE6 = tile.minLatE6; geometry.minLonE6 = tile.minLonE6;
    geometry.maxLatE6 = tile.maxLatE6; geometry.maxLonE6 = tile.maxLonE6;
    // A closed polygon can surround the whole viewport while every boundary
    // vertex/edge is outside it. Its complete group is needed by scanline fill.
    if (enabled && (kind == GeometryKind::Polygon || viewCouldContain(bounds,points,feature.pointCount)) &&
        !visitor(type,feature.minZoom,name,points,feature.pointCount,geometry,context)) {
      stopped = true; break;
    }
  }
  // A completed pack must contain exactly the declared records.
  if (!stopped && valid && (inFeature || inRing || pack.position() != packSize)) valid = false;
  pack.close();
  return valid;
}

bool MapStore::visitVisible(const MapView &view, const LayerSettings &layers,
                            FeatureVisitor visitor, void *context,
                            uint16_t screenWidth, uint16_t screenHeight,
                            uint8_t activeZoom, uint8_t quality, bool overview) {
  if (!visitor || !validPoint(view.center) || !isfinite(view.metersPerPixel) ||
      view.metersPerPixel <= 0 || !screenWidth || !screenHeight) return false;
  const ViewBounds bounds = viewportBounds(view, screenWidth, screenHeight);
  bool found = false, valid = true, stopped = false;
  truncated_ = false;
  // Visit every overlapping clipped tile once. No separate current-tile pass:
  // viewports near a seam need neighboring tiles even before the GPS crosses it.
  const bool indexRead = forEachTile([&](const Tile &tile) {
    if (!intersects(tile.minLatE6, tile.minLonE6, tile.maxLatE6, tile.maxLonE6,
                    bounds.minLatE6, bounds.minLonE6, bounds.maxLatE6, bounds.maxLonE6)) return true;
    if (frameOver()) {
      truncated_ = true;
      return false;
    }
    found = true;
    valid = visitTile(tile, bounds, layers, visitor, context, activeZoom, quality, overview, stopped) && valid;
    return !stopped;
  });
  valid = valid && indexRead;
  return found && valid;
}

void MapStore::prefetchNearby(){
  if(!current_.valid||!cache_.enabled())return;
  const int32_t latPad=(current_.maxLatE6-current_.minLatE6)/2;
  const int32_t lonPad=(current_.maxLonE6-current_.minLonE6)/2;
  forEachTile([&](const Tile &tile){
    if(!intersects(tile.minLatE6,tile.minLonE6,tile.maxLatE6,tile.maxLonE6,
        current_.minLatE6-latPad,current_.minLonE6-lonPad,current_.maxLatE6+latPad,current_.maxLonE6+lonPad))return true;
    char path[96];snprintf(path,sizeof(path),"%s/%s",CONFIG_MAPS_DIR,tile.fileName);
    if(cache_.contains(path))return true;
    const auto lease=cache_.acquire(path,false);cache_.release(lease.slot);return false;
  });
}
