#pragma once
#include <stdint.h>
#include <stdio.h>

namespace UiOptions {
enum class Kind:uint8_t {Orientation,Units,Theme,LocalTime,Volume,MeshBaud,GpsSource,GpsBaud,GpsReceiverBaud,GpsRate,GpsGnss,GpsPower};
static constexpr uint32_t bauds[]={4800,9600,19200,38400,57600,115200};
static constexpr uint8_t rates[]={1,2,5,10};
struct Zone {int16_t minutes;const char *region;};
// Fixed UTC offsets, not a timezone/DST rules database. Name the offset explicitly.
static constexpr Zone zones[]={
 {-720,"Baker Island"},{-660,"American Samoa"},{-600,"Hawaii"},{-570,"Marquesas"},
 {-540,"Alaska standard"},{-480,"Pacific standard"},{-420,"Pacific daylight"},
 {-360,"Mountain daylight"},{-300,"Central daylight"},{-240,"Eastern daylight"},
 {-210,"Newfoundland std"},{-180,"Argentina"},{-120,"South Georgia"},{-60,"Azores standard"},
 {0,"UTC / London winter"},{60,"Central Europe std"},{120,"Eastern Europe std"},
 {180,"East Africa"},{210,"Iran"},{240,"Gulf"},{270,"Afghanistan"},
 {300,"Pakistan"},{330,"India"},{345,"Nepal"},{360,"Bangladesh"},
 {390,"Myanmar"},{420,"Thailand"},{480,"China / Singapore"},{525,"Eucla"},
 {540,"Japan / Korea"},{570,"Darwin / Adelaide std"},{600,"Sydney standard"},
 {630,"Adelaide daylight"},{660,"Sydney daylight"},{720,"New Zealand std"},
 {765,"Chatham standard"},{780,"New Zealand daylight"},{825,"Chatham daylight"},{840,"Line Islands"}
};
inline uint8_t count(Kind kind){return kind==Kind::Volume||kind==Kind::MeshBaud||kind==Kind::GpsBaud||kind==Kind::GpsReceiverBaud?6:kind==Kind::GpsRate?4:
 kind==Kind::LocalTime?sizeof(zones)/sizeof(zones[0]):kind==Kind::Orientation?4:kind==Kind::Theme||kind==Kind::GpsGnss?3:2;}
inline int value(Kind kind,uint8_t index){return kind==Kind::Volume?index*20:kind==Kind::MeshBaud||kind==Kind::GpsBaud||kind==Kind::GpsReceiverBaud?bauds[index]:
 kind==Kind::GpsRate?rates[index]:kind==Kind::LocalTime?zones[index].minutes:index;}
inline void timeLabel(int minutes,const char *region,char *out,size_t size){
  const int absolute=minutes<0?-minutes:minutes;
  if(absolute%60)snprintf(out,size,"UTC%c%d:%02d %s",minutes<0?'-':'+',absolute/60,absolute%60,region);
  else snprintf(out,size,"UTC%+d %s",minutes/60,region);
}
inline void offsetLabel(int minutes,char *out,size_t size){
  for(const auto &zone:zones)if(zone.minutes==minutes){timeLabel(minutes,zone.region,out,size);return;}
  timeLabel(minutes,"Custom",out,size);
}
inline void label(Kind kind,uint8_t index,char *out,size_t size){
  if(kind==Kind::GpsSource){snprintf(out,size,"%s",index?"XIAO gateway GPS":"Direct GPS UART");return;}
  if(kind==Kind::Volume){snprintf(out,size,"%u%%",index*20);return;}
  if(kind==Kind::MeshBaud||kind==Kind::GpsBaud||kind==Kind::GpsReceiverBaud){snprintf(out,size,"%lu baud",(unsigned long)bauds[index]);return;}
  if(kind==Kind::GpsRate){snprintf(out,size,"%u Hz",rates[index]);return;}
  if(kind==Kind::GpsGnss){const char *names[]={"GPS (+ existing SBAS/QZSS)","GPS + GLONASS","GPS + Galileo"};snprintf(out,size,"%s",names[index]);return;}
  if(kind==Kind::GpsPower){snprintf(out,size,"%s",index?"GPS power save (GPS-only)":"GPS continuous tracking");return;}
  if(kind==Kind::LocalTime){timeLabel(zones[index].minutes,zones[index].region,out,size);return;}
  const char *orientations[]={"Portrait","Landscape","Portrait flipped","Landscape flipped"};
  const char *themes[]={"Light","Night","Red light"};
  const char *units[]={"Metric","Imperial"};
  snprintf(out,size,"%s",kind==Kind::Orientation?orientations[index]:kind==Kind::Theme?themes[index]:units[index]);
}
}
