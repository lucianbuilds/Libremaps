#pragma once
#include "MapFileReader.h"
#include "BackgroundService.h"
#if defined(ARDUINO_ARCH_ESP32)
#include <esp_heap_caps.h>
#endif

// Read-only map/index bytes. Entries are pinned while a reader uses them.
class MapTileCache {
 public:
  struct Lease {const uint8_t *data=nullptr;size_t size=0;int slot=-1;};
  explicit MapTileCache(fs::FS &fs):fs_(fs){}
  MapTileCache(const MapTileCache&)=delete;
  MapTileCache &operator=(const MapTileCache&)=delete;
  ~MapTileCache(){clear();}
  void configure(size_t bytes){clear();budget_=bytes;}
  void clear(){for(auto &entry:entries_){if(!entry.pins){free(entry.data);entry=Entry{};}else entry.stale=true;}++generation_;}
  bool enabled()const{return budget_!=0;}
  uint32_t generation()const{return generation_;}
  size_t bytes()const{size_t n=0;for(const auto &entry:entries_)n+=entry.size;return n;}
  uint32_t hits()const{return hits_;}
  uint32_t misses()const{return misses_;}
  bool contains(const char *path)const{for(const auto &entry:entries_)if(entry.data&&!entry.stale&&!strcmp(entry.path,path))return true;return false;}
  fs::FS &filesystem(){return fs_;}
  Lease acquire(const char *path){
    if(!budget_||strlen(path)>=sizeof(entries_[0].path))return {};
    ++clock_;
    for(int i=0;i<kSlots;++i)if(entries_[i].data&&!entries_[i].stale&&!strcmp(entries_[i].path,path)){
      auto &entry=entries_[i];++entry.pins;entry.touched=clock_;++hits_;return {entry.data,entry.size,i};
    }
    ++misses_;File file=fs_.open(path,FILE_READ);if(!file)return {};
    const size_t size=file.size();
    if(!size||size>budget_||size>512UL*1024){file.close();return {};}
    int slot=-1;
    for(;;){
      for(int i=0;i<kSlots;++i)if(!entries_[i].data){slot=i;break;}
      if(slot>=0&&bytes()+size<=budget_)break;
      int oldest=-1;
      for(int i=0;i<kSlots;++i)if(entries_[i].data&&!entries_[i].pins&&
          (oldest<0||uint32_t(clock_-entries_[i].touched)>uint32_t(clock_-entries_[oldest].touched)))oldest=i;
      if(oldest<0){file.close();return {};}
      free(entries_[oldest].data);entries_[oldest]=Entry{};
    }
#if defined(ARDUINO_ARCH_ESP32)
    auto *data=(uint8_t*)heap_caps_malloc(size,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
#else
    auto *data=(uint8_t*)malloc(size);
#endif
    if(!data){file.close();return {};}
    size_t used=0;
    while(used<size){
      BackgroundService::run();const size_t chunk=(size-used)>4096?4096:size-used;
      const size_t got=file.read(data+used,chunk);
      if(!got||got>chunk){free(data);file.close();return {};}
      used+=got;
    }
    file.close();auto &entry=entries_[slot];
    snprintf(entry.path,sizeof(entry.path),"%s",path);entry.data=data;entry.size=size;entry.pins=1;entry.touched=clock_;
    return {data,size,slot};
  }
  void release(int slot){if(slot>=0&&slot<kSlots&&entries_[slot].pins){
    auto &entry=entries_[slot];--entry.pins;
    if(!entry.pins&&entry.stale){free(entry.data);entry=Entry{};}
  }}
 private:
  static constexpr int kSlots=24;
  struct Entry {char path[96]{};uint8_t *data=nullptr;size_t size=0;uint32_t touched=0;uint16_t pins=0;bool stale=false;};
  fs::FS &fs_;Entry entries_[kSlots];
  size_t budget_=0;uint32_t clock_=0,generation_=0,hits_=0,misses_=0;
};

class CachedMapReader {
 public:
  CachedMapReader(MapTileCache &cache,const char *path):cache_(cache),lease_(cache.acquire(path)),
    reader_(lease_.data?File{}:cache.filesystem().open(path,FILE_READ),lease_.data,lease_.size){}
  ~CachedMapReader(){reader_.close();cache_.release(lease_.slot);}
  explicit operator bool()const{return bool(reader_);}
  size_t size()const{return reader_.size();}
  size_t position()const{return reader_.position();}
  bool available()const{return reader_.available();}
  bool seek(uint32_t offset){return reader_.seek(offset);}
  void close(){reader_.close();}
  int read(){return reader_.read();}
  size_t read(uint8_t *out,size_t length){return reader_.read(out,length);}
  size_t readBytes(char *out,size_t length){return reader_.readBytes(out,length);}
 private:
  MapTileCache &cache_;MapTileCache::Lease lease_;
  MapFileReader reader_;
};
