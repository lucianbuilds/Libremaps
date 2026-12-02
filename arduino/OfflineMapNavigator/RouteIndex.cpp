#include "RouteIndex.h"
#include "BackgroundService.h"
#include "BackcountryTools.h"
#include "config.h"
#include <algorithm>
#include <cstring>

namespace {
uint32_t hash(const uint8_t *bytes,size_t size,uint32_t seed=2166136261UL){
  for(size_t i=0;i<size;++i){seed^=bytes[i];seed*=16777619UL;}return seed;
}
void put32(uint8_t *bytes,uint32_t value){for(uint8_t i=0;i<4;++i)bytes[i]=value>>(8*i);}
uint32_t get32(const uint8_t *bytes){return uint32_t(bytes[0])|(uint32_t(bytes[1])<<8)|(uint32_t(bytes[2])<<16)|(uint32_t(bytes[3])<<24);}
void putFloat(uint8_t *bytes,float value){uint32_t bits;static_assert(sizeof(value)==4,"Route index needs 32-bit floats");memcpy(&bits,&value,4);put32(bytes,bits);}
float getFloat(const uint8_t *bytes){uint32_t bits=get32(bytes);float value;memcpy(&value,&bits,4);return value;}
bool valid(const GeoPoint &point){return point.latE6>=-90000000L&&point.latE6<=90000000L&&point.lonE6>=-180000000L&&point.lonE6<=180000000L;}
struct Point{GeoPoint point;float altitude,cumulative;bool gap;};
void encode(uint8_t *bytes,const GeoPoint &point,float altitude,float cumulative,bool gap){
  put32(bytes,uint32_t(point.latE6));put32(bytes+4,uint32_t(point.lonE6));
  putFloat(bytes+8,altitude);putFloat(bytes+12,cumulative);bytes[16]=gap?1:0;
  put32(bytes+17,hash(bytes,17));
}
bool decode(const uint8_t *bytes,Point &point,float total){
  if(get32(bytes+17)!=hash(bytes,17)||bytes[16]>1)return false;
  point.point={int32_t(get32(bytes)),int32_t(get32(bytes+4))};
  point.altitude=getFloat(bytes+8);point.cumulative=getFloat(bytes+12);point.gap=bytes[16];
  return valid(point.point)&&(isnan(point.altitude)||(isfinite(point.altitude)&&fabsf(point.altitude)<=12000))&&
    isfinite(point.cumulative)&&point.cumulative>=0&&point.cumulative<=total+0.05f;
}
void paths(char *temporary,char *backup){
  snprintf(temporary,112,"%s.tmp",CONFIG_ROUTE_INDEX_PATH);
  snprintf(backup,112,"%s.bak",CONFIG_ROUTE_INDEX_PATH);
}
// Conservative spherical distance to the latitude/longitude rectangle. For
// dateline-spanning blocks use no longitude bound; correctness beats pruning.
float lowerBound(const GeoPoint &p,int32_t minLat,int32_t minLon,int32_t maxLat,int32_t maxLon){
  constexpr double radians=0.017453292519943295, radius=6371008.8;
  const double latGap=p.latE6<minLat?double(minLat)-p.latE6:p.latE6>maxLat?double(p.latE6)-maxLat:0;
  double lower=latGap*1e-6*radians*radius;
  if((int64_t)maxLon-minLon<=180000000LL&&(p.lonE6<minLon||p.lonE6>maxLon)){
    auto difference=[](double delta){delta=fmod(delta+540,360)-180;return fabs(delta);};
    const double delta=std::min(difference((p.lonE6-double(minLon))*1e-6),difference((p.lonE6-double(maxLon))*1e-6));
    if(delta<=90){const double sine=fabs(cos(p.latE6*1e-6*radians)*sin(delta*radians));
      lower=std::max(lower,radius*asin(std::min(1.0,sine)));}
  }
  return float(std::max(0.0,lower-2.0));
}
}

void RouteIndex::invalidate(){output_.close();ready_=writeGood_=haveLast_=false;buffered_=0;}
uint32_t RouteIndex::expectedBytes() const{return kHeaderBytes+blocks_*24+(count_+blocks_-1)*kRecordBytes;}
uint32_t RouteIndex::fingerprint(uint32_t seed,const GeoPoint &point,float altitude,float cumulative,bool gap){
  uint8_t record[kRecordBytes];encode(record,point,altitude,cumulative,gap);return hash(record,17,seed);
}
bool RouteIndex::beginWrite(uint32_t count,float distance,uint32_t fingerprint){
  invalidate();if(count<2||count>CONFIG_MAX_ROUTE_SOURCE_POINTS||!isfinite(distance)||distance<=0)return false;
  count_=count;distance_=distance;fingerprint_=fingerprint;blocks_=(count-2)/64+1;appended_=writtenBlocks_=0;
  char temporary[112],backup[112];paths(temporary,backup);
  card_.mkdir("/routes");output_=card_.open(temporary,FILE_WRITE);if(!output_)return false;
  uint8_t header[kHeaderBytes]{};memcpy(header,"RTE2",4);put32(header+4,count);putFloat(header+8,distance);
  put32(header+12,blocks_);put32(header+16,fingerprint);put32(header+20,hash(header,20));
  writeGood_=output_.write(header,sizeof(header))==sizeof(header);
  if(!writeGood_)invalidate();return writeGood_;
}
bool RouteIndex::flushBlock(){
  if(!writeGood_||buffered_<2)return false;
  int32_t minLat=90000000,minLon=180000000,maxLat=-90000000,maxLon=-180000000;
  for(uint16_t i=0;i<buffered_;++i){Point point;if(!decode(buffer_+i*kRecordBytes,point,distance_))return writeGood_=false;
    minLat=std::min(minLat,point.point.latE6);maxLat=std::max(maxLat,point.point.latE6);
    minLon=std::min(minLon,point.point.lonE6);maxLon=std::max(maxLon,point.point.lonE6);
  }
  uint8_t header[24];put32(header,buffered_);put32(header+4,minLat);put32(header+8,minLon);
  put32(header+12,maxLat);put32(header+16,maxLon);put32(header+20,hash(header,20));
  writeGood_=output_.write(header,sizeof(header))==sizeof(header)&&
    output_.write(buffer_,buffered_*kRecordBytes)==size_t(buffered_*kRecordBytes);
  if(writeGood_){++writtenBlocks_;memmove(buffer_,buffer_+(buffered_-1)*kRecordBytes,kRecordBytes);buffered_=1;}
  return writeGood_;
}
bool RouteIndex::append(const GeoPoint &point,float altitude,float cumulative,bool gap){
  if(!writeGood_||appended_>=count_||!valid(point))return false;
  encode(buffer_+buffered_*kRecordBytes,point,altitude,cumulative,gap);++buffered_;++appended_;
  return buffered_<kBlockPoints||flushBlock();
}
bool RouteIndex::finish(){
  if(!writeGood_||appended_!=count_||(buffered_>1&&!flushBlock())||writtenBlocks_!=blocks_){invalidate();return false;}
  output_.flush();const bool complete=output_.size()==expectedBytes();output_.close();if(!complete)return false;
  char temporary[112],backup[112];paths(temporary,backup);
  if(card_.exists(CONFIG_ROUTE_INDEX_PATH)){
    if(card_.exists(backup)&&!card_.remove(backup))return false;
    if(!card_.rename(CONFIG_ROUTE_INDEX_PATH,backup))return false;
  }
  if(!card_.rename(temporary,CONFIG_ROUTE_INDEX_PATH)){
    if(!card_.exists(CONFIG_ROUTE_INDEX_PATH)&&card_.exists(backup))card_.rename(backup,CONFIG_ROUTE_INDEX_PATH);
    return false;
  }ready_=true;return true;
}

bool RouteIndex::checkFile(File &input) const{
  uint8_t header[kHeaderBytes];
  return ready_&&input&&input.size()==expectedBytes()&&input.read(header,sizeof(header))==sizeof(header)&&!memcmp(header,"RTE2",4)&&
    get32(header+20)==hash(header,20)&&get32(header+4)==count_&&get32(header+12)==blocks_&&
    get32(header+16)==fingerprint_&&getFloat(header+8)==distance_;
}
RouteIndex::Projection RouteIndex::project(const GeoPoint &position,float progressHint,float headingHint) const{
  Projection result;if(!ready_||!valid(position)){result.dataError=!ready_;return result;}
  File input=card_.open(CONFIG_ROUTE_INDEX_PATH,FILE_READ);
  auto failed=[&](){result.valid=false;result.dataError=true;haveLast_=false;return result;};
  if(!checkFile(input))return failed();
  const bool hinted=isfinite(progressHint)||isfinite(headingHint);
  float nearest=haveLast_?lastDistance_+Backcountry::distanceMeters(position,lastPosition_)+2:INFINITY;
  float selectedScore=INFINITY;bool found=false;
  uint8_t records[kBlockPoints*kRecordBytes];
  for(uint8_t pass=0;pass<(hinted?2:1);++pass){
    if(!input.seek(kHeaderBytes))return failed();uint32_t firstIndex=0;
    for(uint32_t block=0;block<blocks_;++block){
      BackgroundService::run();
      uint8_t blockHeader[24];if(input.read(blockHeader,24)!=24||get32(blockHeader+20)!=hash(blockHeader,20))return failed();
      const uint32_t used=get32(blockHeader);
      const int32_t minLat=int32_t(get32(blockHeader+4)),minLon=int32_t(get32(blockHeader+8));
      const int32_t maxLat=int32_t(get32(blockHeader+12)),maxLon=int32_t(get32(blockHeader+16));
      if(used!=std::min<uint32_t>(kBlockPoints,count_-firstIndex)||minLat>maxLat||minLon>maxLon||
         !valid({minLat,minLon})||!valid({maxLat,maxLon}))return failed();
      const float threshold=nearest+(pass?12.0f:0.0f);
      if(lowerBound(position,minLat,minLon,maxLat,maxLon)>threshold){
        if(!input.seek(input.position()+used*kRecordBytes))return failed();
      }else{
        if(input.read(records,used*kRecordBytes)!=used*kRecordBytes)return failed();
        Point previous{};
        for(uint32_t i=0;i<used;++i){
          Point point;if(!decode(records+i*kRecordBytes,point,distance_)||
            !contains(point.point,minLat,minLon,maxLat,maxLon))return failed();
          if(i&&point.cumulative<previous.cumulative)return failed();
          if(i&&!point.gap&&point.cumulative>previous.cumulative){
            float fraction,distance;GeoPoint onSegment;
            Backcountry::projectToSegment(position,previous.point,point.point,fraction,onSegment,distance);
            const float progress=previous.cumulative+fraction*(point.cumulative-previous.cumulative);
            bool select=false;
            if(!pass){if(distance<=nearest){nearest=distance;result.nearest=onSegment;select=true;found=true;}}
            else if(distance<=nearest+12){
              float score=(distance-nearest)*2;
              if(isfinite(progressHint)){const float change=progress-std::max(0.0f,std::min(distance_,progressHint));
                score+=fabsf(change);if(change<-10)score+=std::min(50.0f,-change-10);else if(change<0)score+=0.25f;}
              if(isfinite(headingHint)){const float angle=Backcountry::relativeBearing(Backcountry::bearingDegrees(previous.point,point.point),headingHint);
                score+=30*(1-cosf(angle*DEG_TO_RAD));}
              if(score<selectedScore){selectedScore=score;select=true;}
            }
            if(select){result.traveledMeters=progress;result.target=point.point;result.nextSourceIndex=firstIndex+i;
              result.altitudeMeters=isfinite(point.altitude)&&isfinite(previous.altitude)?
                previous.altitude+fraction*(point.altitude-previous.altitude):NAN;}
          }previous=point;
        }
      }firstIndex+=used-1;
    }
    if(input.position()!=expectedBytes()||firstIndex!=count_-1)return failed();
    if(!found&&pass==0&&haveLast_){
      // If a very long/sparse segment's tangent-plane projection defeats the
      // last-position search bound, retry once unbounded instead of inventing
      // an SD fault. Ordinary hiking segments stay on the spatial fast path.
      haveLast_=false;input.close();return project(position,progressHint,headingHint);
    }
    if(!found)return failed();
  }
  result.valid=true;result.offRouteMeters=nearest;result.remainingMeters=std::max(0.0f,distance_-result.traveledMeters);
  haveLast_=true;lastPosition_=position;lastDistance_=nearest;return result;
}

bool RouteIndex::visit(int32_t minLat,int32_t minLon,int32_t maxLat,int32_t maxLon,
                       SegmentVisitor visitor,void *context) const{
  if(!visitor||minLat>maxLat||minLon>maxLon||!valid({minLat,minLon})||!valid({maxLat,maxLon}))return false;
  File input=card_.open(CONFIG_ROUTE_INDEX_PATH,FILE_READ);if(!checkFile(input))return false;
  uint8_t records[kBlockPoints*kRecordBytes];uint32_t firstIndex=0;
  for(uint32_t block=0;block<blocks_;++block){
    BackgroundService::run();
    uint8_t header[24];if(input.read(header,24)!=24||get32(header+20)!=hash(header,20))return false;
    const uint32_t used=get32(header);
    const int32_t south=int32_t(get32(header+4)),west=int32_t(get32(header+8));
    const int32_t north=int32_t(get32(header+12)),east=int32_t(get32(header+16));
    if(used!=std::min<uint32_t>(kBlockPoints,count_-firstIndex)||south>north||west>east||
       !valid({south,west})||!valid({north,east}))return false;
    const bool spansDateline=(int64_t)east-west>180000000LL;
    if(south>maxLat||north<minLat||(!spansDateline&&(west>maxLon||east<minLon))){
      if(!input.seek(input.position()+used*kRecordBytes))return false;
    }else{
      if(input.read(records,used*kRecordBytes)!=used*kRecordBytes)return false;
      Point previous{};
      for(uint32_t i=0;i<used;++i){Point point;
        if(!decode(records+i*kRecordBytes,point,distance_)||!contains(point.point,south,west,north,east))return false;
        if(i&&point.cumulative<previous.cumulative)return false;
        if(i&&!point.gap&&point.cumulative>previous.cumulative){
          const int32_t segmentWest=std::min(previous.point.lonE6,point.point.lonE6),segmentEast=std::max(previous.point.lonE6,point.point.lonE6);
          const bool dateline=(int64_t)segmentEast-segmentWest>180000000LL;
          if(std::min(previous.point.latE6,point.point.latE6)<=maxLat&&std::max(previous.point.latE6,point.point.latE6)>=minLat&&
             (dateline||(segmentWest<=maxLon&&segmentEast>=minLon))&&!visitor(previous.point,point.point,context))return true;
        }previous=point;
      }
    }firstIndex+=used-1;
  }
  return firstIndex==count_-1&&input.position()==expectedBytes();
}
