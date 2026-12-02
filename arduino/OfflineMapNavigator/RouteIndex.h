#pragma once
#include <FS.h>
#include <math.h>
#include "MapTypes.h"

// Derived, checksummed SD index of every original GPX point. Blocks overlap by
// one endpoint so spatial skipping never loses the segment between blocks.
class RouteIndex {
 public:
  explicit RouteIndex(fs::FS &card):card_(card){}
  struct Projection {
    bool valid=false, dataError=false;
    float offRouteMeters=0, traveledMeters=0, remainingMeters=0, altitudeMeters=NAN;
    uint32_t nextSourceIndex=0;
    GeoPoint target{}, nearest{};
  };
  void invalidate();
  bool beginWrite(uint32_t count,float distance,uint32_t fingerprint);
  bool append(const GeoPoint &point,float altitude,float cumulative,bool gap);
  bool finish();
  Projection project(const GeoPoint &position,float progressHint=NAN,float headingHint=NAN) const;
  typedef bool (*SegmentVisitor)(const GeoPoint &start,const GeoPoint &end,void *context);
  bool visit(int32_t minLat,int32_t minLon,int32_t maxLat,int32_t maxLon,
             SegmentVisitor visitor,void *context) const;
  static uint32_t fingerprint(uint32_t seed,const GeoPoint &point,float altitude,float cumulative,bool gap);

 private:
  static constexpr uint16_t kBlockPoints=65, kRecordBytes=21, kHeaderBytes=24;
  fs::FS &card_;
  File output_;
  uint8_t buffer_[kBlockPoints*kRecordBytes]{};
  uint16_t buffered_=0;
  uint32_t count_=0, blocks_=0, fingerprint_=0, appended_=0, writtenBlocks_=0;
  float distance_=0;
  bool ready_=false, writeGood_=false;
  mutable bool haveLast_=false;
  mutable GeoPoint lastPosition_{};
  mutable float lastDistance_=0;
  bool flushBlock();
  bool checkFile(File &input) const;
  uint32_t expectedBytes() const;
};
