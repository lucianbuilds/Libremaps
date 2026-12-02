#include "SearchIndex.h"
#include "BackgroundService.h"
#include "config.h"
#include "BackcountryTools.h"
#include <ctype.h>
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <cstddef>
#if defined(ARDUINO_ARCH_ESP32)
#include <esp_heap_caps.h>
#endif
#if defined(_MSC_VER)
#define strcasecmp _stricmp
#else
#include <strings.h>
#endif
namespace {
bool coordinate(const char *text,int32_t low,int32_t high,int32_t &value){if(!text||!*text)return false;char *end=nullptr;const long long n=strtoll(text,&end,10);if(end==text||*end||n<low||n>high)return false;value=(int32_t)n;return true;}
uint32_t crcByte(uint32_t crc,uint8_t value){crc^=value;for(unsigned b=0;b<8;++b)crc=(crc>>1)^(0xedb88320u&uint32_t(-int(crc&1)));return crc;}
}
bool SearchIndex::matches(const char *haystack,const char *needle){
  if(!needle||!*needle)return false;for(;*haystack;++haystack){const char *a=haystack,*b=needle;while(*a&&*b&&tolower((unsigned char)*a)==tolower((unsigned char)*b)){++a;++b;}if(!*b)return true;}return false;
}
FeatureType SearchIndex::parseType(const char *text){
  static const char *names[]={"","major_road","road","trail","river","water","park","contour","boundary","mountain","summit","railway","building","poi","hazard"};
  for(unsigned i=1;i<15;++i)if(!strcasecmp(text,names[i]))return (FeatureType)i;return FeatureType::Poi;
}
void SearchIndex::infer(){
  mask_=0;remainder_[0]=0;category_="All categories";
  char token[32]{};const char *start=query_;while(isspace((unsigned char)*start))++start;
  const char *end=start;unsigned length=0;while(isalnum((unsigned char)*end)){if(length+1<sizeof(token))token[length++]=tolower((unsigned char)*end);++end;}
  struct Rule{const char *words,*name;uint32_t mask;};
  static const Rule rules[]={
    {"lake pond reservoir ocean bay beach water","Water",(1u<<5)|(1u<<4)},
    {"river stream creek brook canal","Rivers / water",(1u<<4)|(1u<<5)},
    {"park garden forest reserve preserve recreation","Parks",1u<<6},
    {"trail path hike hiking footpath trailhead","Trails",(1u<<3)|(1u<<13)},
    {"mount mountain mt summit peak hill","Summits / mountains",(1u<<9)|(1u<<10)},
    {"road street st avenue ave boulevard blvd highway motorway bridge","Roads",(1u<<1)|(1u<<2)},
    {"rail railway railroad station","Railways",1u<<11},
    {"building church school library museum hospital","Buildings / places",(1u<<12)|(1u<<13)},
    {"hazard cliff avalanche ford landslide","Hazards",1u<<14},
    {"camp campsite campground parking shelter cafe restaurant shop store market hotel motel lodging fuel gas pharmacy toilet restroom picnic playground viewpoint airport","Places",1u<<13},
    {"contour elevation","Contours",1u<<7},{"boundary border county","Boundaries",1u<<8}
  };
  if(!length)return;
  for(const auto &rule:rules){const char *p=rule.words;while(*p){const char *space=strchr(p,' ');const size_t n=space?size_t(space-p):strlen(p);
      if(n==length&&!memcmp(p,token,n)){mask_=rule.mask;category_=rule.name;while(*end&&!isalnum((unsigned char)*end))++end;snprintf(remainder_,sizeof(remainder_),"%s",end);return;}if(!space)break;p=space+1;}}
}
void SearchIndex::cancel(){reader_.reset();directory_.close();free(cells_);cells_=nullptr;active_=loading_=false;}
void SearchIndex::fail(){readFailed_=true;found_=0;cancel();}
uint8_t SearchIndex::progress()const{
  if(!active_)return 100;
  if(spatial_){if(loading_)return cellCount_?uint8_t(loaded_*10ULL/cellCount_):0;if(verifying_)return sourceBytes_?uint8_t(90+sourceRead_*10ULL/sourceBytes_):100;return dataBytes_?uint8_t(10+readBytes_*80ULL/dataBytes_):90;}
  const unsigned p=reader_&&reader_->size()?reader_->position()*100ULL/reader_->size():0;
  return mask_?uint8_t((legacySecond_?50:0)+p/2):p;
}
const char *SearchIndex::phase()const{
  if(!active_)return readFailed_?"Search incomplete":"All indexed features searched";
  if(loading_)return "Ordering nearby tiles";
  if(verifying_)return "Checking search index freshness";
  if(spatial_)return cell_<cellCount_&&preferred((FeatureType)cells_[cell_].type)?"Category first / nearest tiles":"All categories / nearest tiles";
  return legacyPreferred_?"Category first / legacy index":"Whole legacy index (distance ranked)";
}
uint8_t SearchIndex::find(const char *q,SearchResult*r,uint8_t capacity,const GeoPoint*near){if(!begin(q,r,capacity,near))return 0;while(searching())step(4096,0);return readFailed_?0:found_;}
bool SearchIndex::begin(const char *q,SearchResult*r,uint8_t capacity,const GeoPoint*near){
  cancel();readFailed_=false;found_=0;lineLength_=0;oversized_=false;cell_=loaded_=readBytes_=cellBytes_=0;legacySecond_=verifying_=false;
  if(!q||!*q||!r||!capacity)return false;results_=r;capacity_=capacity;hasNear_=near!=nullptr;if(near)near_=*near;
  while(isspace((unsigned char)*q))++q;snprintf(query_,sizeof(query_),"%s",q);size_t length=strlen(query_);while(length&&isspace((unsigned char)query_[length-1]))query_[--length]=0;
  if(!length)return false;infer();legacyPreferred_=mask_!=0;
  File source=fs_.open(CONFIG_SEARCH_INDEX,FILE_READ);if(!source){readFailed_=true;return false;}
  spatial_=fs_.exists("/search/spatial.idx");
  if(!spatial_){reader_.reset(new MapFileReader(source));active_=true;return true;}
  directory_=fs_.open("/search/spatial.idx");uint8_t h[28];
  if(!directory_||directory_.read(h,28)!=28||memcmp(h,"FMSEAR02",8)){fail();return false;}
  memcpy(&sourceBytes_,h+8,4);memcpy(&expectedSourceCrc_,h+12,4);memcpy(&dataBytes_,h+16,4);memcpy(&cellCount_,h+20,4);
  File data=fs_.open("/search/spatial.csv");
  if(source.size()!=sourceBytes_||!data||data.size()!=dataBytes_||cellCount_>32768||directory_.size()!=28+cellCount_*24){fail();return false;}
  if(cellCount_){
#if defined(ARDUINO_ARCH_ESP32)
    cells_=(Cell*)heap_caps_malloc(cellCount_*sizeof(Cell),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if(!cells_)cells_=(Cell*)malloc(cellCount_*sizeof(Cell));
#else
    cells_=(Cell*)malloc(cellCount_*sizeof(Cell));
#endif
    if(!cells_){fail();return false;}
  }
  reader_.reset(new MapFileReader(data));active_=loading_=true;return true;
}
bool SearchIndex::loadDirectory(uint16_t budget,uint32_t timeBudget){
  static_assert(offsetof(Cell,distance)==24,"Spatial search directory layout");
  const unsigned records=std::max(1u,unsigned(budget/24));
  const uint32_t started=millis();
  for(unsigned batch=0;batch<records&&loaded_<cellCount_;++batch){
    BackgroundService::run();Cell &c=cells_[loaded_];
    if(directory_.read((uint8_t*)&c,24)!=24||c.lat< -9000||c.lat>8999||c.lon< -18000||c.lon>17999||c.type<1||c.type>14||c.padding[0]||c.padding[1]||c.padding[2]||c.offset!=readBytes_||!c.bytes||uint64_t(c.offset)+c.bytes>dataBytes_||!c.records){fail();return false;}
    readBytes_+=c.bytes;
    if(hasNear_){
      const double latitude=std::max(c.lat/100.0,std::min((c.lat+1)/100.0,near_.latE6/1e6));
      double longitude=near_.lonE6/1e6,center=(c.lon+.5)/100.0;
      while(longitude-center>180)longitude-=360;while(longitude-center< -180)longitude+=360;
      longitude=std::max(c.lon/100.0,std::min((c.lon+1)/100.0,longitude));
      while(longitude>=180)longitude-=360;while(longitude< -180)longitude+=360;
      c.distance=Backcountry::distanceMeters(near_,{(int32_t)lround(latitude*1e6),(int32_t)lround(longitude*1e6)});
    }else c.distance=0;
    ++loaded_;
    if(timeBudget&&uint32_t(millis()-started)>=timeBudget)break;
  }
  if(loaded_<cellCount_)return false;
  if(readBytes_!=dataBytes_){fail();return false;}
  unsigned comparisons=0;
  if(cellCount_>1)std::sort(cells_,cells_+cellCount_,[this,&comparisons](const Cell&a,const Cell&b){
    if((++comparisons&255)==0)BackgroundService::run();
    const bool pa=preferred((FeatureType)a.type),pb=preferred((FeatureType)b.type);if(pa!=pb)return pa;
    if(a.distance!=b.distance)return a.distance<b.distance;if(a.lat!=b.lat)return a.lat<b.lat;if(a.lon!=b.lon)return a.lon<b.lon;return a.type<b.type;
  });
  directory_.close();readBytes_=0;loading_=false;cell_=0;
  return nextCell();
}
bool SearchIndex::nextCell(){
  if(cell_>=cellCount_){
    reader_.reset(new MapFileReader(fs_.open(CONFIG_SEARCH_INDEX,FILE_READ)));verifying_=true;sourceRead_=0;sourceCrc_=0xffffffff;
    if(!*reader_||reader_->size()!=sourceBytes_)fail();return false;
  }
  if(!reader_->seek(cells_[cell_].offset)){fail();return false;}
  lineLength_=0;oversized_=false;cellBytes_=0;cellCrc_=0xffffffff;return true;
}
bool SearchIndex::processLine(){
  line_[lineLength_]=0;if(oversized_||!lineLength_||line_[0]=='#')return false;
  char *fields[5]={line_};uint8_t count=1;bool extra=false;
  for(char *p=line_;*p;++p)if(*p==','){if(count==5){extra=true;break;}*p=0;fields[count++]=p+1;}
  if(extra||count<4||!*fields[0]||!*fields[1])return false;
  SearchResult result{};result.type=parseType(fields[1]);const bool priority=preferred(result.type);
  if(!spatial_&&mask_&&(legacyPreferred_?!priority:priority))return false;
  const bool full=matches(fields[0],query_)||matches(fields[1],query_)||(count==5&&matches(fields[4],query_));
  const bool inferred=priority&&((*remainder_&&(matches(fields[0],remainder_)||(count==5&&matches(fields[4],remainder_))))||(!*remainder_&&result.type!=FeatureType::Poi));
  if(!full&&!inferred)return false;
  result.relevance=!strcasecmp(fields[0],query_)?0:priority&&*remainder_&&!strcasecmp(fields[0],remainder_)?1:2;
  if(!coordinate(fields[2],-90000000,90000000,result.point.latE6)||!coordinate(fields[3],-180000000,180000000,result.point.lonE6))return false;
  snprintf(result.name,sizeof(result.name),"%s",fields[0]);if(hasNear_)result.distanceMeters=Backcountry::distanceMeters(near_,result.point);
  uint8_t insertion=0;
  while(insertion<found_){const bool other=preferred(results_[insertion].type);
    if(priority!=other){if(priority)break;}
    else if(result.relevance!=results_[insertion].relevance){if(result.relevance<results_[insertion].relevance)break;}
    else if(hasNear_&&result.distanceMeters<results_[insertion].distanceMeters)break;
    ++insertion;
  }
  if(insertion>=capacity_)return false;if(found_<capacity_)++found_;
  for(uint8_t i=found_-1;i>insertion;--i)results_[i]=results_[i-1];results_[insertion]=result;return true;
}
bool SearchIndex::step(uint16_t budget,uint32_t timeBudget){
  if(!active_)return false;if(loading_){loadDirectory(budget,timeBudget);return readFailed_;}
  const uint32_t started=millis();bool changed=false;
  for(unsigned used=0;used<budget&&active_;++used){
    BackgroundService::run();
    if(verifying_){
      if(!reader_->available()){
        if(!*reader_||sourceRead_!=sourceBytes_||(sourceCrc_^0xffffffff)!=expectedSourceCrc_)fail();else cancel();break;
      }
      const int b=reader_->read();if(b<0){fail();return true;}sourceCrc_=crcByte(sourceCrc_,b);++sourceRead_;
      if(timeBudget&&uint32_t(millis()-started)>=timeBudget)break;continue;
    }
    if(spatial_&&cellBytes_==cells_[cell_].bytes){
      if(lineLength_||((cellCrc_^0xffffffff)!=cells_[cell_].crc)){fail();return true;}
      ++cell_;if(!nextCell())break;continue;
    }
    if(!reader_->available()){
      if(!*reader_||spatial_){fail();return true;}
      if(lineLength_&&!oversized_)changed=processLine()||changed;
      if(legacyPreferred_){legacyPreferred_=false;legacySecond_=true;lineLength_=0;oversized_=false;if(!reader_->seek(0)){fail();return true;}}
      else cancel();continue;
    }
    const int value=reader_->read();if(value<0){fail();return true;}
    if(spatial_){cellCrc_=crcByte(cellCrc_,value);++cellBytes_;++readBytes_;}
    if(value=='\n'){changed=processLine()||changed;lineLength_=0;oversized_=false;}
    else if(value!='\r'){if(lineLength_+1<sizeof(line_))line_[lineLength_++]=(char)value;else oversized_=true;}
    if(timeBudget&&uint32_t(millis()-started)>=timeBudget)break;
  }
  return changed;
}
