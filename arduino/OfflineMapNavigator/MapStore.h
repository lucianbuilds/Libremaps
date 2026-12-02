#pragma once

#include <Arduino.h>
#include <FS.h>
#include "MapTypes.h"
#include "MapTileCache.h"

// An MPK1/MPK2 reader. Features stay on the SD card and are streamed at render
// time; MPK2 preserves complete polygon/ring groups in bounded vertex chunks.
class MapStore {
 public:
  explicit MapStore(fs::FS &fs) : fs_(fs),cache_(fs) {}
  void enableCache(size_t bytes){cache_.configure(bytes);}
  void clearCache(){cache_.clear();}
  // Time budget for one map frame, as a millis() deadline; 0 disables it. Past the
  // deadline the visit stops, so the loop can answer touches, and truncated() is
  // set so the caller draws the rest on a later frame.
  static inline uint32_t frameDeadline = 0;
  bool truncated() const { return truncated_; }
  bool verifyCache(){return cache_.verify();}
  uint32_t cacheRepairs()const{return cache_.repairs();}
  uint32_t cacheEvictions()const{return cache_.evictions();}
  uint32_t cacheGeneration()const{return cache_.generation();}
  size_t cachedBytes()const{return cache_.bytes();}
  uint32_t cacheHits()const{return cache_.hits();}
  uint32_t cacheMisses()const{return cache_.misses();}
  void prefetchNearby();

  bool begin();
  bool selectFor(const GeoPoint &position);
  bool hasCurrent() const { return current_.valid; }
  const char *currentName() const { return current_.fileName; }

  typedef bool (*FeatureVisitor)(FeatureType type, uint8_t minZoom,
                                 const char *name, const GeoPoint *points,
                                 uint16_t pointCount,
                                 const FeatureGeometry &geometry, void *context);
  bool visitVisible(const MapView &view, const LayerSettings &layers,
                    FeatureVisitor visitor, void *context,
                    uint16_t screenWidth, uint16_t screenHeight,
                    uint8_t activeZoom = 255, uint8_t quality = 100, bool overview = false);

 private:
  struct Tile {
    char fileName[40]{};
    int32_t minLatE6 = 0;
    int32_t minLonE6 = 0;
    int32_t maxLatE6 = 0;
    int32_t maxLonE6 = 0;
    bool valid = false;
  };

  struct ViewBounds {
    int32_t minLatE6;
    int32_t minLonE6;
    int32_t maxLatE6;
    int32_t maxLonE6;
  };

  static constexpr uint16_t kMaxFeaturePoints = 96;
  static constexpr uint8_t kMaxNameLength = 47;
  fs::FS &fs_;
  MapTileCache cache_;
  Tile current_;
  bool parseIndexLine(char *line, Tile &tile) const;
  bool isLayerEnabled(FeatureType type, const LayerSettings &layers) const;
  ViewBounds viewportBounds(const MapView &view, uint16_t screenWidth,
                            uint16_t screenHeight) const;
  bool viewCouldContain(const ViewBounds &bounds, const GeoPoint *points,
                        uint16_t pointCount) const;
  bool truncated_ = false;
  bool visitTile(const Tile &tile, const ViewBounds &bounds,
                 const LayerSettings &layers, FeatureVisitor visitor,
                 void *context, uint8_t activeZoom, uint8_t quality, bool overview, bool &stopped);
};
