#pragma once

#include "MapTypes.h"
#include <stdlib.h>
#include <string.h>

// Rendering only: never changes saved layers, map data, or navigation accuracy.
namespace MapQuality {
inline uint8_t normalized(uint8_t value) { return value>100?100:((value+12)/25)*25; }
inline uint8_t fromSlider(int x,int left,int right) {
  if(right<=left||x<=left)return 0;
  if(x>=right)return 100;
  return normalized((x-left)*100/(right-left));
}
inline const char *name(uint8_t quality) {
  return quality==0?"Fast":quality<=25?"Light":quality<=50?"Balanced":quality<=75?"Detailed":"Full";
}
inline uint8_t labelLimit(uint8_t quality) {
  return quality==0?0:quality<=25?8:quality<=50?20:quality<=75?40:64;
}
inline uint8_t linePixels(uint8_t quality) { return quality<=25?4:quality<=50?2:0; }
inline bool includes(FeatureType type,const char *name,uint8_t quality) {
  if(type==FeatureType::Poi&&quality==0)return false;
  if(quality<75&&(type==FeatureType::Building||type==FeatureType::Railway||type==FeatureType::Boundary))return false;
  if(type==FeatureType::Contour&&quality<=50){
    if(!quality)return false;
    char *end=nullptr;const long height=strtol(name,&end,10);
    return end!=name&&!strcmp(end," m")&&height%100==0;
  }
  return true;
}
}
