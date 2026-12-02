#pragma once

#include <FS.h>
#include <stdlib.h>
#include <string.h>

// Map records are small; avoid a filesystem call for every header/name/vertex.
// Keep logical offsets independent of read-ahead, including seeks within a block.
class MapFileReader {
 public:
  explicit MapFileReader(File file):MapFileReader(file,nullptr,0){}
  MapFileReader(File file,const uint8_t *data,size_t size):file_(file),memory_(data),memorySource_(data!=nullptr){
    if(memorySource_)size_=size;
    else{buffer_=(uint8_t*)malloc(4096);size_=file_?file_.size():0;}
  }
  MapFileReader(const uint8_t *data,size_t size):MapFileReader(File{},data,size){}
  ~MapFileReader(){free(buffer_);}
  MapFileReader(const MapFileReader&)=delete;
  MapFileReader &operator=(const MapFileReader&)=delete;
  explicit operator bool()const{return memorySource_?memory_!=nullptr:bool(file_);}
  size_t size()const{return size_;}
  size_t position()const{return position_;}
  bool available()const{return bool(*this)&&position_<size_;}
  void close(){file_.close();used_=0;memory_=nullptr;}
  bool seek(uint32_t offset){
    if(!*this||offset>size_)return false;
    if(memorySource_){position_=offset;return true;}
    if(buffer_&&offset>=start_&&offset-start_<=used_){position_=offset;return true;}
    if(!file_.seek(offset))return false;
    position_=offset;start_=offset;used_=0;return true;
  }
  size_t read(uint8_t *out,size_t length){
    if(!*this)return 0;
    if(memorySource_){size_t count=size_-position_;if(count>length)count=length;
      memcpy(out,memory_+position_,count);position_+=count;return count;}
    if(!buffer_){const size_t count=file_.read(out,length);position_+=count;
      if(!count&&length&&position_<size_)close();return count;}
    size_t copied=0;
    while(copied<length&&available()){
      if(position_<start_||position_-start_>=used_){
        if(!file_.seek(uint32_t(position_))){close();break;}
        start_=position_;used_=file_.read(buffer_,4096);
        if(!used_){close();break;}
      }
      const size_t offset=position_-start_;
      size_t count=used_-offset;if(count>length-copied)count=length-copied;
      memcpy(out+copied,buffer_+offset,count);copied+=count;position_+=count;
    }
    return copied;
  }
  size_t readBytes(char *out,size_t length){return read((uint8_t*)out,length);}
  int read(){uint8_t value=0;return read(&value,1)==1?value:-1;}
 private:
  File file_;
  uint8_t *buffer_=nullptr;
  const uint8_t *memory_=nullptr;
  bool memorySource_=false;
  size_t position_=0,start_=0,used_=0,size_=0;
};
