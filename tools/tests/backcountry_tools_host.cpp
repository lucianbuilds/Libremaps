#include "BackcountryTools.h"
#include <Wire.h>
#include <cmath>
#include <iostream>
#include <fstream>
#include <iterator>
#include <limits>
#include <string>
#include <vector>

namespace {
int failures=0,checks=0;
void check(bool condition,const char *expression,int line) {
  ++checks;
  if(!condition){++failures;std::cerr<<"FAIL line "<<line<<": "<<expression<<"\n";}
}
#define CHECK(expression) check(bool(expression),#expression,__LINE__)
bool close(float a,float b,float tolerance=0.01f){return std::fabs(a-b)<=tolerance;}
GeoPoint point(double lat,double lon){return {int32_t(std::llround(lat*1e6)),int32_t(std::llround(lon*1e6))};}
void writePixel(std::vector<uint8_t>&bytes,uint32_t side,uint32_t x,uint32_t y,int16_t value) {
  const size_t offset=(size_t(y)*side+x)*2;
  bytes[offset]=uint16_t(value)>>8;bytes[offset+1]=uint16_t(value)&255;
}
std::vector<uint8_t> tile(uint32_t side,int16_t value) {
  std::vector<uint8_t> bytes(size_t(side)*side*2);
  for(size_t i=0;i<bytes.size();i+=2){bytes[i]=uint16_t(value)>>8;bytes[i+1]=uint16_t(value)&255;}
  return bytes;
}

void coordinates() {
  char utm[64],mgrs[64];
  // Independent reference coordinates: Eiffel Tower WGS84 and Sydney CBD.
  CHECK(Backcountry::formatCoordinates(point(48.8582,2.2945),utm,sizeof(utm),mgrs,sizeof(mgrs)));
  CHECK(std::string(utm)=="31N 448252E 5411933N");
  CHECK(std::string(mgrs)=="31U DQ 48251 11932");
  CHECK(Backcountry::formatCoordinates(point(-33.8688,151.2093),utm,sizeof(utm),mgrs,sizeof(mgrs)));
  CHECK(std::string(utm)=="56S 334369E 6250948N");
  CHECK(std::string(mgrs)=="56H LH 34368 50948");
  CHECK(Backcountry::formatCoordinates(point(60,6),utm,sizeof(utm),mgrs,sizeof(mgrs)));
  CHECK(std::string(mgrs).substr(0,3)=="32V");
  CHECK(Backcountry::formatCoordinates(point(76,15),utm,sizeof(utm),mgrs,sizeof(mgrs)));
  CHECK(std::string(mgrs).substr(0,3)=="33X");
  CHECK(Backcountry::formatCoordinates(point(76,30),utm,sizeof(utm),mgrs,sizeof(mgrs)));
  CHECK(std::string(mgrs).substr(0,3)=="35X");
  CHECK(Backcountry::formatCoordinates(point(0,180),utm,sizeof(utm),mgrs,sizeof(mgrs)));
  CHECK(std::string(mgrs).substr(0,3)=="60N");
  CHECK(!Backcountry::formatCoordinates(point(85,0),utm,sizeof(utm),mgrs,sizeof(mgrs)));
  CHECK(std::string(utm)=="Unavailable"&&std::string(mgrs)=="Unavailable");
  CHECK(!Backcountry::formatCoordinates(point(0,181),utm,sizeof(utm),mgrs,sizeof(mgrs)));
}

void navigationMath() {
  const GeoPoint origin=point(0,0);
  CHECK(close(Backcountry::distanceMeters(origin,point(1,0)),111195.0802f,0.1f));
  CHECK(close(Backcountry::distanceMeters(point(0,179.999),point(0,-179.999)),222.39016f,0.01f));
  CHECK(close(Backcountry::bearingDegrees(origin,point(1,0)),0));
  CHECK(close(Backcountry::bearingDegrees(origin,point(0,1)),90));
  CHECK(close(Backcountry::bearingDegrees(origin,point(-1,0)),180));
  CHECK(close(Backcountry::bearingDegrees(origin,point(0,-1)),270));
  CHECK(close(Backcountry::relativeBearing(10,350),20));
  CHECK(close(Backcountry::relativeBearing(350,10),-20));
  float fraction,distance;GeoPoint nearest;
  Backcountry::projectToSegment(point(0.001,0.005),origin,point(0,0.01),fraction,nearest,distance);
  CHECK(close(fraction,0.5));CHECK(nearest.latE6==0&&nearest.lonE6==5000);
  CHECK(close(distance,111.19508f,0.01f));
  Backcountry::projectToSegment(point(0,-0.005),origin,point(0,0.01),fraction,nearest,distance);
  CHECK(fraction==0&&nearest.lonE6==0);
  Backcountry::projectToSegment(point(0,0.02),origin,point(0,0.01),fraction,nearest,distance);
  CHECK(fraction==1&&nearest.lonE6==10000);
  CHECK(Backcountry::projectToSegment(point(0,0.01),origin,origin,fraction,nearest,distance)==0);
  CHECK(fraction==0&&close(distance,1111.9508f,0.1f));
  Backcountry::projectToSegment(point(0,180),point(0,179.99),point(0,-179.99),fraction,nearest,distance);
  CHECK(close(fraction,0.5)&&nearest.lonE6==-180000000&&distance<0.01f);
}

void daylight() {
  float rise,set;
  CHECK(Backcountry::solarTimes(2026,3,20,0,0,rise,set));
  CHECK(rise>350&&rise<380&&set>1070&&set<1110);
  CHECK(!Backcountry::solarTimes(2026,6,21,80,0,rise,set));
  CHECK(std::isnan(rise)&&std::isnan(set));
  CHECK(!Backcountry::solarTimes(2026,12,21,80,0,rise,set));
  CHECK(!Backcountry::solarTimes(2026,2,29,0,0,rise,set));
  CHECK(Backcountry::solarTimes(2024,2,29,0,0,rise,set));
  CHECK(!Backcountry::solarTimes(2026,13,1,0,0,rise,set));
  CHECK(Backcountry::solarTimes(2026,10,3,37.8017,-122.2728,rise,set));
  CHECK(rise>845&&rise<855&&set>100&&set<120);
  std::cout<<"Oakland Oct 3 UTC rise/set minutes: "<<rise<<" / "<<set<<"\n";
  CHECK(Backcountry::solarTimes(2026,6,21,-33.8688,151.2093,rise,set));
  CHECK(rise>=0&&rise<1440&&set>=0&&set<1440);
}

void elevation() {
  fs::FS card;
  auto bytes=tile(1201,100);
  writePixel(bytes,1201,600,600,100);writePixel(bytes,1201,601,600,200);
  writePixel(bytes,1201,600,601,300);writePixel(bytes,1201,601,601,400);
  card.putBytes("/elevation/N37W123.hgt",bytes);
  float meters;
  CHECK(Backcountry::sampleElevation(card,37.5-0.5/1200,-122.5+0.5/1200,meters));
  CHECK(close(meters,250,0.01f));
  CHECK(Backcountry::sampleElevation(card,37.5,-122.5,meters));CHECK(close(meters,100));
  CHECK(!Backcountry::sampleElevation(card,37.5,-121.5,meters));CHECK(std::isnan(meters));
  auto voids=tile(1201,INT16_MIN);writePixel(voids,1201,0,600,42);
  card.putBytes("/voids/N37W123.hgt",voids);
  CHECK(Backcountry::sampleElevation(card,37.5,-123,meters,"/voids"));CHECK(close(meters,42));
  CHECK(!Backcountry::sampleElevation(card,37.5,-123+0.5/1200,meters,"/voids"));
  card.putBytes("/uppercase/N37W123.HGT",tile(1201,-25));
  CHECK(Backcountry::sampleElevation(card,37.5,-122.5,meters,"/uppercase"));CHECK(close(meters,-25));
  CHECK(Backcountry::sampleElevation(card,37.6,-122.4,meters,"/uppercase"));CHECK(close(meters,-25));
  card.putBytes("/onearc/N37W123.hgt",tile(3601,-50));
  CHECK(Backcountry::sampleElevation(card,37.5,-122.5,meters,"/onearc"));CHECK(close(meters,-50));
  card.put("/bad/N37W123.hgt","bad");
  CHECK(!Backcountry::sampleElevation(card,37.5,-122.5,meters,"/bad"));
  CHECK(!Backcountry::sampleElevation(card,91,0,meters));
}
void suppliedTerrain() {
  fs::FS card;
  const char *names[]={"N37W123.hgt","N37W122.hgt"};
  for(uint8_t i=0;i<2;++i){
    std::ifstream input(std::string("sdcard/elevation/")+names[i],std::ios::binary);
    if(!input){std::cout<<"Terrain fixture not supplied: "<<names[i]<<"\n";continue;}
    std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(input)),{});
    CHECK(bytes.size()==1201UL*1201*2);
    if(bytes.size()!=1201UL*1201*2)continue;
    card.putBytes(std::string("/supplied/")+names[i],bytes);
    const uint32_t x=i?600:1000,y=i?600:200;
    const size_t offset=(size_t(y)*1201+x)*2;
    const int16_t expected=int16_t((uint16_t(bytes[offset])<<8)|bytes[offset+1]);
    const double latitude=38.0-double(y)/1200,longitude=(i?-122.0:-123.0)+double(x)/1200;
    float altitude;
    const bool valid=Backcountry::sampleElevation(card,latitude,longitude,altitude,"/supplied");
    CHECK(valid==(expected!=INT16_MIN));
    if(valid){CHECK(close(altitude,expected,0.05f));
      std::cout<<names[i]<<" reference terrain sample: "<<altitude<<" m\n";}
  }
}

void compass() {
  float heading;
  HostWire::reset();
  CHECK(!Backcountry::beginCompass(21,22,0,0,0,1,1,true));
  CHECK(!Backcountry::compassHeading(heading));
  HostWire::addHmc();
  CHECK(Backcountry::beginCompass(21,22,12,0,0,1,1,false));
  HostWire::setHmc(600,0,200);CHECK(!Backcountry::compassHeading(heading));
  CHECK(Backcountry::beginCompass(21,22,12,0,0,1,1,true));
  HostWire::setHmc(600,0,200);CHECK(Backcountry::compassHeading(heading));CHECK(close(heading,12));
  HostWire::setHmc(0,600,200);CHECK(Backcountry::compassHeading(heading));CHECK(close(heading,102));
  CHECK(Backcountry::compassHeading(heading));advanceMillis(1001);CHECK(!Backcountry::compassHeading(heading));
  HostWire::setHmc(-4096,600,200);CHECK(!Backcountry::compassHeading(heading));
  HostWire::setHmc(600,0,200);CHECK(Backcountry::compassHeading(heading));
  HostWire::devices.erase(0x1E);CHECK(!Backcountry::compassHeading(heading));
  HostWire::addHmc();
  CHECK(Backcountry::beginCompass(21,22,0,50,-20,1.2f,0.8f,true));
  CHECK(Backcountry::beginCompassCalibration());CHECK(!Backcountry::compassHeading(heading));
  // An unmoving noisy sensor must never pass calibration.
  for(int i=0;i<64;++i){HostWire::setHmc(600+i%5,300-i%5,0);Backcountry::sampleCompassCalibration();}
  CHECK(!Backcountry::compassCalibration().ready);CHECK(!Backcountry::finishCompassCalibration());
  Backcountry::cancelCompassCalibration();
  auto state=Backcountry::compassCalibration();CHECK(state.calibrated&&!state.active);
  CHECK(close(state.offsetX,50)&&close(state.scaleX,1.2f));
  CHECK(Backcountry::beginCompassCalibration());
  for(int i=0;i<64;++i){const double angle=i*2*PI/64;
    HostWire::setHmc(int16_t(std::lround(100+500*std::cos(angle))),
                    int16_t(std::lround(-200+1000*std::sin(angle))),50);
    CHECK(Backcountry::sampleCompassCalibration());}
  CHECK(Backcountry::compassCalibration().ready);CHECK(Backcountry::finishCompassCalibration());
  state=Backcountry::compassCalibration();CHECK(state.calibrated&&!state.active);
  CHECK(close(state.offsetX,100)&&close(state.offsetY,-200));
  CHECK(close(state.scaleX,1.5f)&&close(state.scaleY,0.75f));
  HostWire::setHmc(100,800,50);CHECK(Backcountry::compassHeading(heading));CHECK(close(heading,90));
  CHECK(Backcountry::beginCompassCalibration());
  // Covering only a quarter turn must fail even with large X/Y ranges.
  for(int i=0;i<64;++i){const double angle=i*(PI/2)/63;
    HostWire::setHmc(int16_t(std::lround(100+500*std::cos(angle))),
                    int16_t(std::lround(-200+1000*std::sin(angle))),50);
    Backcountry::sampleCompassCalibration();}
  CHECK(!Backcountry::compassCalibration().ready);Backcountry::cancelCompassCalibration();
  HostWire::reset();HostWire::addQmc();
  CHECK(Backcountry::beginCompass(21,22,0,0,0,1,1,true));
  CHECK(std::string(Backcountry::compassName())=="QMC5883L");
  HostWire::setQmc(0,-600,50);CHECK(Backcountry::compassHeading(heading));CHECK(close(heading,270));
  HostWire::setQmc(600,0,50,3);CHECK(!Backcountry::compassHeading(heading));
  HostWire::setQmc(INT16_MAX,0,50);CHECK(!Backcountry::compassHeading(heading));
  CHECK(Backcountry::beginCompass(21,22,0,0,0,1e38f,1e38f,true));
  HostWire::setQmc(600,600,50);CHECK(!Backcountry::compassHeading(heading));
  CHECK(!Backcountry::beginCompass(-1,-1,0,0,0,1,1,true));
}
} // namespace

int main(){coordinates();navigationMath();daylight();elevation();suppliedTerrain();compass();
  std::cout<<checks<<" checks, "<<failures<<" failures\n";return failures?1:0;}
