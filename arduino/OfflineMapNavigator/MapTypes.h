#pragma once

#include <Arduino.h>

enum class FeatureType : uint8_t {
  RoadMajor = 1,
  RoadMinor = 2,
  Trail = 3,
  River = 4,
  Water = 5,
  Park = 6,
  Contour = 7,
  Boundary = 8,
  Mountain = 9,
  Summit = 10,
  Railway = 11,
  Building = 12,
  Poi = 13,
  Hazard = 14,
};

struct GeoPoint {
  int32_t latE6;
  int32_t lonE6;
};

enum class GeometryKind : uint8_t { Point = 0, Line = 1, Polygon = 2 };
enum FeatureGeometryFlags : uint8_t {
  FeatureStart = 1,
  FeatureEnd = 2,
  RingStart = 4,
  RingEnd = 8,
  RingHole = 16,
};
struct FeatureGeometry {
  GeometryKind kind = GeometryKind::Line;
  uint8_t flags = FeatureStart | FeatureEnd;
  // Full MPK2 polygon rings may extend outside the tile; the renderer clips
  // their filled area to these tile bounds to avoid duplicate seam fills.
  int32_t minLatE6 = 0, minLonE6 = 0, maxLatE6 = 0, maxLonE6 = 0;
};

struct MapView {
  GeoPoint center;
  float metersPerPixel;
};

struct LayerSettings {
  bool contours = false;
  bool streetNames = true;
  bool trails = true;
  bool riverNames = true;
  bool water = true;
  bool countyLines = true;
  bool mountains = true;
  bool summits = true;
  bool parks = true;
  bool railways = false;
  bool buildings = false;
  bool hazards = true;
};

struct Destination {
  bool active = false;
  GeoPoint point{};
  char name[40]{};
};

inline bool contains(const GeoPoint &point, int32_t minLat, int32_t minLon,
                     int32_t maxLat, int32_t maxLon) {
  return point.latE6 >= minLat && point.latE6 <= maxLat &&
         point.lonE6 >= minLon && point.lonE6 <= maxLon;
}
