#pragma once

#include <Arduino.h>
#include <FS.h>
#include <math.h>
#include "MapTypes.h"

struct SearchResult {
  GeoPoint point{};
  FeatureType type = FeatureType::Poi;
  char name[40]{};
  float distanceMeters = NAN;
};

class SearchIndex {
 public:
  explicit SearchIndex(fs::FS &fs) : fs_(fs) {}
  // Keep only the nearest capacity matches; the index stays streamed on SD.
  uint8_t find(const char *query, SearchResult *results, uint8_t capacity,
               const GeoPoint *near = nullptr);
  bool readFailed() const { return readFailed_; }

 private:
  fs::FS &fs_;
  bool readFailed_=false;
  static bool matches(const char *haystack, const char *needle);
  static FeatureType parseType(const char *text);
};
