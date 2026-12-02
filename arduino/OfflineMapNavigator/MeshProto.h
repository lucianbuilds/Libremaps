#pragma once
#include <stdint.h>
#include <stddef.h>
#include <cstring>

// Small bounded protobuf wire reader/writer, not a second copy of generated
// Meshtastic structs. Field numbers are documented in MESH_INTEGRATION.md.
// Unknown varint/fixed32/fixed64/length fields are skipped; groups are rejected.
namespace MeshProto {
struct Field {uint32_t number=0;uint8_t wire=0;uint64_t value=0;const uint8_t *bytes=nullptr;size_t size=0;};
class Reader {
 public:
  Reader(const uint8_t *data,size_t size):data_(data),size_(size){}
  bool next(Field &f){
    f={};if(!good_||pos_==size_)return false;uint64_t tag;
    if(!varint(tag)||!(tag>>3)||(tag>>3)>0x1fffffffUL){good_=false;return false;}
    f.number=uint32_t(tag>>3);f.wire=tag&7;
    if(f.wire==0){if(!varint(f.value))return false;}
    else if(f.wire==1||f.wire==5){const size_t n=f.wire==1?8:4;
      if(n>size_-pos_){good_=false;return false;}
      for(size_t i=0;i<n;++i)f.value|=uint64_t(data_[pos_++])<<(8*i);
    }else if(f.wire==2){uint64_t n;if(!varint(n)||n>size_-pos_){good_=false;return false;}
      f.bytes=data_+pos_;f.size=size_t(n);pos_+=f.size;
    }else{good_=false;return false;}return true;
  }
  bool good()const{return good_&&pos_==size_;}
 private:
  const uint8_t *data_;size_t size_,pos_=0;bool good_=true;
  bool varint(uint64_t &value){value=0;
    for(uint8_t i=0;i<10;++i){if(pos_>=size_){good_=false;return false;}const uint8_t b=data_[pos_++];
      if(i==9&&(b&0xfe)){good_=false;return false;}value|=uint64_t(b&0x7f)<<(7*i);if(!(b&0x80))return true;
    }good_=false;return false;
  }
};
class Writer {
 public:
  Writer(uint8_t *data,size_t capacity):data_(data),capacity_(capacity){}
  bool integer(uint32_t field,uint32_t value){return varint(uint64_t(field)<<3)&&varint(value);}
  bool fixed(uint32_t field,uint32_t value){if(!varint((uint64_t(field)<<3)|5))return false;
    for(uint8_t i=0;i<4;++i)if(!byte(value>>(8*i)))return false;return true;}
  bool bytes(uint32_t field,const uint8_t *data,size_t length){
    if(!varint((uint64_t(field)<<3)|2)||!varint(length)||length>capacity_-used_){good_=false;return false;}
    if(length)memcpy(data_+used_,data,length);used_+=length;return true;
  }
  size_t size()const{return good_?used_:0;}
 private:
  uint8_t *data_;size_t capacity_,used_=0;bool good_=true;
  bool byte(uint8_t b){if(!good_||used_==capacity_){good_=false;return false;}data_[used_++]=b;return true;}
  bool varint(uint64_t value){do{uint8_t b=value&0x7f;value>>=7;if(value)b|=0x80;if(!byte(b))return false;}while(value);return true;}
};
inline bool unsigned32(const Field &f,uint8_t wire){return f.wire==wire&&f.value<=0xffffffffULL;}
inline uint32_t hash(const uint8_t *data,size_t length){uint32_t h=2166136261UL;for(size_t i=0;i<length;++i){h^=data[i];h*=16777619UL;}return h;}
// Keep valid UTF-8 byte sequences intact; never let radio control bytes draw
// terminal commands, extra UI lines, or a partial multibyte character.
inline size_t cleanText(const uint8_t *data,size_t length,char *out,size_t capacity){
  if(!capacity)return 0;size_t i=0,used=0;
  while(i<length&&used+1<capacity){const uint8_t b=data[i];size_t n=1;bool valid=true;
    if(b>=0xc2&&b<=0xdf)n=2;else if(b>=0xe0&&b<=0xef)n=3;else if(b>=0xf0&&b<=0xf4)n=4;
    else if(b>=0x80)valid=false;
    if(n>length-i)valid=false;
    if(valid&&n>1){for(size_t j=1;j<n;++j)if((data[i+j]&0xc0)!=0x80)valid=false;
      if(n==3&&((b==0xe0&&data[i+1]<0xa0)||(b==0xed&&data[i+1]>=0xa0)))valid=false;
      if(n==4&&((b==0xf0&&data[i+1]<0x90)||(b==0xf4&&data[i+1]>=0x90)))valid=false;
    }
    if(!valid){out[used++]='?';++i;continue;}
    if(used+n>=capacity)break;
    if(n==1&&(b<32||b==127))out[used++]=' ';else{memcpy(out+used,data+i,n);used+=n;}i+=n;
  }out[used]=0;return used;
}
}
