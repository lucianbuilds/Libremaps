#include "SearchIndex.h"
#include "BackgroundService.h"
#include "config.h"
#include "BackcountryTools.h"
#include <ctype.h>
#if defined(_MSC_VER)
#define strcasecmp _stricmp
#else
#include <strings.h>
#endif
#include <stdlib.h>

namespace {
bool coordinate(const char *text,int32_t low,int32_t high,int32_t &value) {
  if(!text||!*text)return false;
  char *end=nullptr;const long long parsed=strtoll(text,&end,10);
  if(end==text||*end||parsed<low||parsed>high)return false;
  value=(int32_t)parsed;return true;
}
bool readLine(File &file,char *line,size_t capacity) {
  size_t n=0;bool tooLong=false;
  while(file.available()){
    BackgroundService::run();
    const int value=file.read();
    if(value<0){file.close();line[0]=0;return false;}
    const char c=(char)value;if(c=='\n')break;if(c=='\r')continue;
    if(n+1<capacity)line[n++]=c;else tooLong=true;
  }line[n]=0;return n&&!tooLong;
}
}

bool SearchIndex::matches(const char *haystack, const char *needle) {
  if (!needle || !needle[0]) return false;
  for (; *haystack; ++haystack) {
    const char *a = haystack;
    const char *b = needle;
    while (*a && *b && tolower((unsigned char)*a) == tolower((unsigned char)*b)) { ++a; ++b; }
    if (!*b) return true;
  }
  return false;
}

FeatureType SearchIndex::parseType(const char *text) {
  if (!strcasecmp(text, "trail")) return FeatureType::Trail;
  if (!strcasecmp(text, "river")) return FeatureType::River;
  if (!strcasecmp(text, "water")) return FeatureType::Water;
  if (!strcasecmp(text, "park")) return FeatureType::Park;
  if (!strcasecmp(text, "summit")) return FeatureType::Summit;
  if (!strcasecmp(text, "mountain")) return FeatureType::Mountain;
  if (!strcasecmp(text, "major_road")) return FeatureType::RoadMajor;
  if (!strcasecmp(text, "road")) return FeatureType::RoadMinor;
  if (!strcasecmp(text, "contour")) return FeatureType::Contour;
  if (!strcasecmp(text, "boundary")) return FeatureType::Boundary;
  if (!strcasecmp(text, "railway")) return FeatureType::Railway;
  if (!strcasecmp(text, "building")) return FeatureType::Building;
  if (!strcasecmp(text, "hazard")) return FeatureType::Hazard;
  return FeatureType::Poi;
}

uint8_t SearchIndex::find(const char *query, SearchResult *results, uint8_t capacity,
                         const GeoPoint *near) {
  readFailed_=false;
  if(!query||!query[0]||!results||!capacity)return 0;
  File file = fs_.open(CONFIG_SEARCH_INDEX, FILE_READ);
  if (!file) { readFailed_=true;return 0; }
  char line[256];
  uint8_t found = 0;
  while (file.available()) {
    if(!readLine(file,line,sizeof(line))||line[0]=='#')continue;
    char *fields[5]={line};uint8_t count=1;bool extra=false;
    for(char *p=line;*p;++p){if(*p!=',')continue;
      if(count==5){extra=true;break;}*p=0;fields[count++]=p+1;
    }
    if(extra||count<4||!fields[0][0]||!fields[1][0])continue;
    if(!matches(fields[0],query)&&!matches(fields[1],query)&&
       !(count==5&&matches(fields[4],query)))continue;
    SearchResult result{};
    if(!coordinate(fields[2],-90000000L,90000000L,result.point.latE6)||
       !coordinate(fields[3],-180000000L,180000000L,result.point.lonE6))continue;
    snprintf(result.name,sizeof(result.name),"%s",fields[0]);result.type=parseType(fields[1]);
    if(near)result.distanceMeters=Backcountry::distanceMeters(*near,result.point);
    uint8_t insertion=found;
    if(near){
      insertion=0;
      while(insertion<found&&results[insertion].distanceMeters<=result.distanceMeters)++insertion;
    }
    if(insertion>=capacity)continue;
    if(found<capacity)++found;
    for(uint8_t i=found-1;i>insertion;--i)results[i]=results[i-1];
    results[insertion]=result;
    if(!near&&found==capacity)break;
  }
  readFailed_=!file;
  file.close();
  if(readFailed_)return 0; // Partial matches are not a complete nearest search.
  return found;
}
