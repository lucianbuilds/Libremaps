#pragma once

#include <Arduino.h>
#include <FS.h>
#include <math.h>
#include "MapTypes.h"
#include "MapFileReader.h"
#include <memory>

struct SearchResult {
  GeoPoint point{};
  FeatureType type = FeatureType::Poi;
  char name[40]{};
  float distanceMeters = NAN;
  uint8_t relevance=2;
};

class SearchIndex {
 public:
  explicit SearchIndex(fs::FS &fs) : fs_(fs) {}
  ~SearchIndex(){cancel();}
  // Keep only the nearest capacity matches; the index stays streamed on SD.
  uint8_t find(const char *query, SearchResult *results, uint8_t capacity,
               const GeoPoint *near = nullptr);
  bool readFailed() const { return readFailed_; }
  bool begin(const char *query,SearchResult *results,uint8_t capacity,const GeoPoint *near=nullptr);
  bool step(uint16_t byteBudget=2048,uint32_t timeBudgetMs=6);
  void cancel();
  bool searching()const{return active_;}
  uint8_t count()const{return found_;}
  uint8_t progress()const;
  const char *phase()const;
  const char *category()const{return category_;}
  bool spatial()const{return spatial_;}

 private:
  fs::FS &fs_;
  bool readFailed_=false;
  std::unique_ptr<MapFileReader> reader_;
  SearchResult *results_=nullptr;
  GeoPoint near_{};
  char query_[64]{},remainder_[64]{},line_[256]{};
  size_t lineLength_=0;
  uint8_t capacity_=0,found_=0;
  bool active_=false,hasNear_=false,oversized_=false;
  struct Cell {int16_t lat=0,lon=0;uint8_t type=0,padding[3]{};uint32_t offset=0,bytes=0,crc=0,records=0;float distance=0;};
  Cell *cells_=nullptr;
  File directory_;
  uint32_t mask_=0,cellCount_=0,loaded_=0,cell_=0,sourceBytes_=0,dataBytes_=0,readBytes_=0,cellBytes_=0,cellCrc_=0xffffffff;
  bool spatial_=false,loading_=false,legacyPreferred_=false,legacySecond_=false;
  bool verifying_=false;
  uint32_t expectedSourceCrc_=0,sourceCrc_=0xffffffff,sourceRead_=0;
  const char *category_="All categories";
  bool preferred(FeatureType type)const{return mask_&(1u<<(unsigned)type);}
  void infer();bool loadDirectory(uint16_t budget,uint32_t timeBudget);bool nextCell();void fail();
  bool processLine();
  static bool matches(const char *haystack, const char *needle);
  static FeatureType parseType(const char *text);
};
