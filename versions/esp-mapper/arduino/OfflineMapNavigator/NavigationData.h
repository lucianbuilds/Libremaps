#pragma once

#include <Arduino.h>
#include <FS.h>
#include <math.h>
#include "MapTypes.h"
#include "config.h"
#include "RouteIndex.h"

// All retained data has fixed bounds. GPX and track files are streamed from SD.
class NavigationData {
 public:
  static constexpr uint16_t MAX_ROUTE_POINTS = 384;
  static constexpr uint16_t MAX_BREADCRUMBS = 384;
  static constexpr uint16_t MAX_WAYPOINTS = 64;

  enum class WaypointType : uint8_t {
    Camp, Trailhead, Water, Vehicle, Hazard, Custom, Home
  };
  struct RoutePoint {
    GeoPoint point{};
    float altitudeMeters = NAN; // GPX <ele>; NAN means the file supplied none.
    float cumulativeMeters = 0;
    bool breakBefore = false; // Never draw/join across different GPX segments.
  };
  struct RouteProjection {
    bool valid = false;
    bool dataError = false;
    float offRouteMeters = 0;
    float remainingMeters = 0;
    float traveledMeters = 0;
    float altitudeMeters = NAN;
    uint16_t nextIndex = 0;
    uint32_t nextSourceIndex = 0;
    GeoPoint target{}, nearest{};
  };
  struct Waypoint {
    GeoPoint point{};
    WaypointType type = WaypointType::Custom;
    char label[40]{};
    uint32_t time = 0;
  };
  struct MapBookmark {
    char name[28]{};
    GeoPoint center{};
    float metersPerPixel = CONFIG_DEFAULT_METERS_PER_PIXEL;
  };

  explicit NavigationData(fs::FS &filesystem);

  RoutePoint route[MAX_ROUTE_POINTS];
  uint16_t routeCount = 0;
  uint32_t sourceRoutePointCount = 0;
  float routeDistanceMeters = 0;
  float routeAscentMeters = 0;
  float routeDescentMeters = 0;
  float routeMinAltitude = NAN;
  float routeMaxAltitude = NAN;
  bool routeHasElevation = false;

  RoutePoint breadcrumbs[MAX_BREADCRUMBS];
  uint16_t breadcrumbCount = 0;
  uint32_t sourceBreadcrumbCount = 0;
  float trackDistanceMeters = 0;
  float trackAscentMeters = 0;
  float trackDescentMeters = 0;
  bool backtrackActive = false;
  uint16_t backtrackIndex = 0;
  Waypoint waypoints[MAX_WAYPOINTS];
  uint16_t waypointCount = 0;
  Waypoint home;
  bool homeValid = false;
  char lastError[80]{};

  bool loadRoute(const char *path = CONFIG_ROUTE_PATH);
  RouteProjection projectRoute(const GeoPoint &position,
                               float progressHintMeters = NAN,
                               float headingHintDegrees = NAN) const;
  bool visitRouteSegments(int32_t minLat,int32_t minLon,int32_t maxLat,int32_t maxLon,
                          RouteIndex::SegmentVisitor visitor,void *context) const {
    return routeCount&&_routeIndex.visit(minLat,minLon,maxLat,maxLon,visitor,context);
  }
  bool loadWaypoints(const char *path = CONFIG_WAYPOINT_PATH);
  bool saveWaypoint(WaypointType type, const GeoPoint &point,
                    const char *label, uint32_t time = 0);
  bool setHome(const GeoPoint &point, const char *label = "Home", uint32_t time = 0);
  bool loadBreadcrumbs(const char *path = CONFIG_TRACK_LOG_PATH);
  // Called only for accepted, meaningful GPS fixes. Disk keeps every point;
  // the display cache thins older points while preserving start and newest.
  bool appendBreadcrumb(const GeoPoint &point, uint32_t time = 0,
                        float altitudeMeters = NAN, bool breakBefore = false);
  bool beginBacktrack(const GeoPoint &position, float arrivalMeters = 12.0f);
  bool updateBacktrack(const GeoPoint &position, float arrivalMeters = 12.0f);
  float backtrackRemaining(const GeoPoint &position) const;
  bool backtrackSegmentOnly() const { return _lastSegmentStartIndex!=0; }
  float backtrackSegmentStartDistance() const { return _lastSegmentStartMeters; }
  // The active target comes from the original SD record, not the thinned map
  // display cache. Use this for guidance arrows and target markers.
  const GeoPoint &backtrackTarget() const { return _backtrackTarget.point; }
  bool readWeatherNote(char *buffer, size_t capacity) const;
  bool saveWeatherNote(const char *text);
  bool saveMapBookmark(const GeoPoint &center, float metersPerPixel, const char *name);
  uint8_t loadMapBookmarks(MapBookmark *bookmarks, uint8_t capacity) const;
  static const char *waypointTypeLabel(WaypointType type);
  static float distanceMeters(const GeoPoint &a, const GeoPoint &b);
  static float bearingDegrees(const GeoPoint &a, const GeoPoint &b);

 private:
  fs::FS &_fs;
  RouteIndex _routeIndex;
  char _waypointPath[96]{};
  char _trackPath[96]{};
  char _trackReadPath[112]{};
  float _trackElevationAnchor = NAN;
  size_t _trackCompleteBytes = 0;
  size_t _lastTrackRecordStart = 0;
  bool _trackTailDamaged = false;
  uint32_t _lastSegmentStartIndex=0;
  float _lastSegmentStartMeters=0;
  bool _trackBreakNext = false;
  bool _homeFallbackUnrestored = false;
  bool _homeReadFailed=false;
  bool _trackReadFailed=false;
  File _backtrackFile;
  RoutePoint _backtrackTarget;
  size_t _backtrackCursor = 0;
  size_t _backtrackFileSize = 0;
  uint32_t _backtrackSourceIndex = 0;
  void retainBreadcrumb(const RoutePoint &point);
  bool loadHome();
  void error(const char *message);
};
