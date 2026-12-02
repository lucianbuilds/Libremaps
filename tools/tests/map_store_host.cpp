#include "MapStore.h"
#include "MapQuality.h"
#include "BackgroundService.h"
#include "config.h"
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

namespace {
int checks=0,failures=0;
void check(bool condition,const char *expression,int line){++checks;if(!condition){++failures;std::cerr<<"FAIL "<<line<<": "<<expression<<"\n";}}
#define CHECK(expression) check(bool(expression),#expression,__LINE__)
struct Bounds {int32_t minLat=-100000,minLon=-100000,maxLat=100000,maxLon=100000;};
struct Record {
  uint8_t type=uint8_t(FeatureType::Trail),zoom=1,kind=uint8_t(GeometryKind::Line),flags=FeatureStart|FeatureEnd;
  std::string name="trail";
  std::vector<GeoPoint> points{{-1000,-1000},{1000,1000}};
};
void append16(std::vector<uint8_t>&b,uint16_t n){b.push_back(uint8_t(n));b.push_back(uint8_t(n>>8));}
void append32(std::vector<uint8_t>&b,uint32_t n){for(int i=0;i<4;++i)b.push_back(uint8_t(n>>(i*8)));}
std::vector<uint8_t> pack(const std::vector<Record>&records,Bounds bounds={},bool legacy=false){
  std::vector<uint8_t>b{'M','P','K',uint8_t(legacy?'1':'2')};append16(b,legacy?1:2);
  append32(b,bounds.minLat);append32(b,bounds.minLon);append32(b,bounds.maxLat);append32(b,bounds.maxLon);
  append32(b,uint32_t(records.size()));
  for(const auto&r:records){b.push_back(r.type);b.push_back(r.zoom);b.push_back(uint8_t(r.points.size()));b.push_back(uint8_t(r.name.size()));
    if(!legacy){b.push_back(r.kind);b.push_back(r.flags);}b.insert(b.end(),r.name.begin(),r.name.end());
    for(const auto&p:r.points){append32(b,p.latE6);append32(b,p.lonE6);}}
  return b;
}
std::string row(const char*name,Bounds b={}){return std::string(name)+","+std::to_string(b.minLat)+","+std::to_string(b.minLon)+","+std::to_string(b.maxLat)+","+std::to_string(b.maxLon)+"\n";}
struct Seen {GeometryKind kind;uint8_t flags;std::string name;uint16_t count;Bounds bounds;};
struct Capture {std::vector<Seen> seen;uint32_t calls=0,polygons=0,contours=0;bool keep=true;};
bool visit(FeatureType type,uint8_t,const char*name,const GeoPoint*,uint16_t count,const FeatureGeometry&g,void*context){
  auto&c=*static_cast<Capture*>(context);++c.calls;if(g.kind==GeometryKind::Polygon)++c.polygons;
  if(type==FeatureType::Contour)++c.contours;
  if(c.keep)c.seen.push_back({g.kind,g.flags,name,count,{g.minLatE6,g.minLonE6,g.maxLatE6,g.maxLonE6}});
  return true;
}
bool visitStop(FeatureType,uint8_t,const char*,const GeoPoint*,uint16_t,const FeatureGeometry&,void*){return false;}
bool execute(const std::vector<uint8_t>&bytes,Capture&capture,LayerSettings layers={},uint8_t zoom=6,Bounds bounds={},uint8_t quality=100){
  fs::FS card;card.put("/maps/index.csv",row("test.mpk",bounds));card.putBytes("/maps/test.mpk",bytes);
  MapStore maps(card);CHECK(maps.begin());
  unsigned serviced=0;
  BackgroundService::setHook([](void *raw){++*static_cast<unsigned *>(raw);advanceMillis(3);},&serviced);
  const bool result=maps.visitVisible({{0,0},1},layers,visit,&capture,320,480,zoom,quality);
  BackgroundService::setHook(nullptr);
  CHECK(serviced>0);
  return result;
}
void malformed(const std::vector<Record>&records,LayerSettings layers={},uint8_t zoom=6){Capture c;CHECK(!execute(pack(records),c,layers,zoom));}

void framedGeometry(){
  Record a;a.flags=FeatureStart;a.points={{-1000,-1000},{0,0}};
  Record b=a;b.flags=FeatureEnd;b.points={{0,0},{1000,1000}};
  Capture c;CHECK(execute(pack({a,b}),c));CHECK(c.calls==2);
  CHECK(c.seen[0].flags==FeatureStart&&c.seen[1].flags==FeatureEnd);
  Record p;p.type=uint8_t(FeatureType::Water);p.kind=uint8_t(GeometryKind::Polygon);p.name="Lake";
  p.flags=FeatureStart|RingStart;p.points={{-50000,-50000},{-50000,50000},{50000,50000}};
  Record q=p;q.flags=RingEnd;q.points={{50000,50000},{50000,-50000},{-50000,-50000}};
  Record hole=p;hole.flags=FeatureEnd|RingStart|RingEnd|RingHole;
  hole.points={{-500,-500},{500,-500},{500,500},{-500,500},{-500,-500}};
  // All outer vertices/edges are outside the tiny viewport, yet it must fill.
  // The polygon also extends outside the advertised tile bounds.
  Bounds tileBounds{-10000,-10000,10000,10000};Capture polygon;
  CHECK(execute(pack({p,q,hole},tileBounds),polygon,{},6,tileBounds));CHECK(polygon.calls==3&&polygon.polygons==3);
  CHECK(polygon.seen[0].bounds.minLat==-10000&&polygon.seen[0].bounds.maxLon==10000);
  Capture hidden;LayerSettings off;off.water=false;CHECK(execute(pack({p,q,hole}),hidden,off));CHECK(hidden.calls==0);
  Record point;point.type=uint8_t(FeatureType::Poi);point.kind=uint8_t(GeometryKind::Point);point.points={{0,0}};
  LayerSettings places;places.buildings=true;
  Capture single;CHECK(execute(pack({point}),single,places));CHECK(single.calls==1&&single.seen[0].kind==GeometryKind::Point);
  Capture noPlaces;CHECK(execute(pack({point}),noPlaces));CHECK(noPlaces.calls==0);
  Capture fastPlaces;CHECK(execute(pack({point}),fastPlaces,places,6,{},0));CHECK(fastPlaces.calls==0);
  // Legacy closed geometry stays a line, because MPK1 cannot distinguish rings.
  Capture old;CHECK(execute(pack({hole},Bounds{},true),old));CHECK(old.calls==1&&old.seen[0].kind==GeometryKind::Line);
  CHECK(old.seen[0].flags==(FeatureStart|FeatureEnd));
  Capture oldPoint;CHECK(execute(pack({point},Bounds{},true),oldPoint,places));CHECK(oldPoint.seen[0].kind==GeometryKind::Point);
}

void corruption(){
  Record a;a.flags=FeatureStart;a.points={{-1000,-1000},{0,0}};
  Record b=a;b.flags=FeatureEnd;b.points={{0,0},{1000,1000}};
  Record bad=b;bad.flags=FeatureStart|FeatureEnd;malformed({a,bad});
  malformed({b});malformed({a});
  bad=b;bad.name="different";malformed({a,bad});
  bad=b;bad.zoom=2;malformed({a,bad});
  bad=b;bad.type=uint8_t(FeatureType::RoadMajor);malformed({a,bad});
  bad=b;bad.kind=uint8_t(GeometryKind::Polygon);malformed({a,bad});
  bad=b;bad.points[0]={1,1};malformed({a,bad});
  LayerSettings hidden;hidden.trails=false;malformed({a,bad},hidden);malformed({a,bad},{},0);
  bad=b;bad.flags|=RingStart;malformed({a,bad});
  bad=b;bad.flags=0x80;malformed({a,bad});
  bad=Record{};bad.zoom=7;malformed({bad});
  bad=Record{};bad.type=15;malformed({bad});
  bad=Record{};bad.kind=3;malformed({bad});
  bad=Record{};bad.points.resize(97,{0,0});malformed({bad},hidden);
  bad=Record{};bad.name=std::string(48,'a');malformed({bad},hidden);
  bad=Record{};bad.name=std::string("a\0b",3);malformed({bad});
  bad=Record{};bad.points[0]={91000000,0};malformed({bad});
  Record poly;poly.type=uint8_t(FeatureType::Water);poly.kind=uint8_t(GeometryKind::Polygon);
  poly.flags=FeatureStart|FeatureEnd|RingStart|RingEnd;poly.points={{-1000,-1000},{-1000,1000},{1000,1000},{-1000,-1000}};
  bad=poly;bad.flags|=RingHole;malformed({bad});
  bad=poly;bad.flags&=uint8_t(~RingEnd);malformed({bad});
  bad=poly;bad.points.back()={1000,-1000};malformed({bad});
  bad=poly;bad.points={{0,0},{1000,1000},{0,0}};malformed({bad});
  Record begin=poly;begin.flags=FeatureStart|RingStart;begin.points.pop_back();
  Record end=poly;end.flags=FeatureEnd|RingEnd|RingHole;end.points={{1000,1000},{-1000,-1000}};
  LayerSettings noWater;noWater.water=false;malformed({begin,end},noWater);malformed({begin,end},{},0);
  // A second exterior belongs to another feature group, never this one's hole list.
  begin=poly;begin.flags=FeatureStart|RingStart|RingEnd;
  end=poly;end.flags=FeatureEnd|RingStart|RingEnd;malformed({begin,end});
  const auto complete=pack({a,b});
  for(size_t cut=0;cut<complete.size();++cut){Capture c;CHECK(!execute(std::vector<uint8_t>(complete.begin(),complete.begin()+cut),c));}
  auto extra=complete;extra.push_back(0);Capture trailing;CHECK(!execute(extra,trailing));
  auto wrongVersion=complete;wrongVersion[4]=1;Capture version;CHECK(!execute(wrongVersion,version));
  auto wrongHeader=complete;wrongHeader[14]^=1;
  fs::FS card;card.put("/maps/index.csv",row("test.mpk"));card.putBytes("/maps/test.mpk",wrongHeader);
  MapStore maps(card);CHECK(maps.begin());CHECK(!maps.selectFor({0,0}));CHECK(!maps.hasCurrent());
  Capture mismatch;CHECK(!maps.visitVisible({{0,0},1},{},visit,&mismatch,480,320,6));
}

void seamAndSelection(){
  Bounds left{-10000,-10000,10000,0},right{-10000,0,10000,10000};
  Record a;a.points={{0,-1000},{0,0}};Record b;b.points={{0,0},{0,1000}};
  fs::FS card;card.put("/maps/index.csv",row("west.mpk",left)+row("east.mpk",right));
  card.putBytes("/maps/west.mpk",pack({a},left));card.putBytes("/maps/east.mpk",pack({b},right));
  MapStore maps(card);CHECK(maps.begin());CHECK(maps.selectFor({0,-1}));CHECK(std::string(maps.currentName())=="west.mpk");
  Capture c;CHECK(maps.visitVisible({{0,0},1},{},visit,&c,480,320,6));CHECK(c.calls==2);
  CHECK(maps.selectFor({0,1}));CHECK(std::string(maps.currentName())=="east.mpk");
  CHECK(!maps.selectFor({500000,500000}));CHECK(!maps.hasCurrent());
  CHECK(maps.visitVisible({{0,0},1},{},visitStop,nullptr,480,320,6));
}

void generatedFixtures(){
  std::ifstream input("sdcard/maps/index.csv",std::ios::binary);
  if(!input){std::cout<<"Generated fixture check skipped: no sdcard/maps/index.csv\n";return;}
  const std::string index((std::istreambuf_iterator<char>(input)),{});
  fs::FS card;card.put("/maps/index.csv",index);
  std::string line;std::istringstream rows(index);uint32_t files=0;
  while(std::getline(rows,line)){
    if(line.empty()||line[0]=='#')continue;
    const auto comma=line.find(',');if(comma==std::string::npos)continue;
    const std::string name=line.substr(0,comma);
    std::ifstream file("sdcard/maps/"+name,std::ios::binary);CHECK(bool(file));
    const std::string bytes((std::istreambuf_iterator<char>(file)),{});
    card.put("/maps/"+name,bytes);++files;
  }
  MapStore maps(card);CHECK(maps.begin());
  LayerSettings all;all.contours=all.railways=all.buildings=true;
  Capture c;c.keep=false;
  const bool valid=maps.visitVisible({{CONFIG_DEFAULT_LAT_E6,CONFIG_DEFAULT_LON_E6},400},all,visit,&c,480,320,6);
  CHECK(valid);
  if(!valid){
    std::istringstream diagnose(index);
    while(std::getline(diagnose,line)){
      if(line.empty()||line[0]=='#')continue;
      std::istringstream columns(line);std::string name,value;std::getline(columns,name,',');
      int32_t bound[4];bool complete=true;
      for(int i=0;i<4;++i){if(!std::getline(columns,value,',')){complete=false;break;}bound[i]=int32_t(std::stol(value));}
      if(!complete)continue;
      card.put("/maps/index.csv",line+"\n");Capture one;one.keep=false;
      if(!maps.visitVisible({{(bound[0]+bound[2])/2,(bound[1]+bound[3])/2},400},all,visit,&one,480,320,6))
        std::cerr<<"Invalid generated tile: "<<name<<" after "<<one.calls<<" callbacks\n";
    }
  }
  CHECK(c.calls>1000&&c.polygons>100);
  if(c.contours){
    LayerSettings hidden=all;hidden.contours=false;Capture without;without.keep=false;
    CHECK(maps.visitVisible({{CONFIG_DEFAULT_LAT_E6,CONFIG_DEFAULT_LON_E6},400},hidden,visit,&without,480,320,6));
    CHECK(!without.contours&&c.calls-without.calls==c.contours);
  }
  std::cout<<"Generated fixture reader: "<<files<<" files, "<<c.calls<<" visible records, "<<c.polygons<<" polygon chunks\n";
}
} // namespace
void readFaults(){
  fs::FS card;Record record;record.flags=FeatureStart|FeatureEnd;record.points={{0,0},{100,100}};
  const auto data=pack({record});
  const std::string first=row("one.mpk"),index=first+row("two.mpk");
  card.put("/maps/index.csv",index);card.putBytes("/maps/one.mpk",data);card.putBytes("/maps/two.mpk",data);
  MapStore maps(card);CHECK(maps.begin());
  for(size_t cut:{size_t(0),size_t(2),first.size()+3,first.size()+data.size()+3}){
    card.failReadAfter=cut;Capture capture;
    CHECK(!maps.visitVisible({{0,0},1},{},visit,&capture,480,320,6));
    CHECK(card.bytes("/maps/index.csv")==index);
  }
  card.failReadAfter=std::numeric_limits<size_t>::max();Capture capture;
  CHECK(maps.visitVisible({{0,0},1},{},visit,&capture,480,320,6)&&capture.calls==2);
}
void qualityFiltering(){
  fs::FS card;Record trail,hazard,building,contour,indexContour;
  hazard.type=uint8_t(FeatureType::Hazard);building.type=uint8_t(FeatureType::Building);
  contour.type=indexContour.type=uint8_t(FeatureType::Contour);
  contour.name="120 m";indexContour.name="100 m";
  card.put("/maps/index.csv",row("test.mpk"));
  card.putBytes("/maps/test.mpk",pack({trail,hazard,building,contour,indexContour}));
  MapStore maps(card);LayerSettings layers;layers.buildings=true;layers.contours=true;
  for(uint8_t quality:{0,25,50,75,100}){
    Capture capture;CHECK(maps.visitVisible({{0,0},1},layers,visit,&capture,320,480,6,quality));
    CHECK(capture.calls==(quality==0?2:quality<=50?3:5));
    CHECK(capture.contours==(quality==0?0:quality<=50?1:2));
  }
  CHECK(layers.buildings&&layers.contours);
  Record major,water;major.type=uint8_t(FeatureType::RoadMajor);water.type=uint8_t(FeatureType::Water);
  card.putBytes("/maps/test.mpk",pack({trail,hazard,building,contour,indexContour,major,water}));
  Capture overview;CHECK(maps.visitVisible({{0,0},50},layers,visit,&overview,320,480,6,100,true));
  CHECK(overview.calls==2&&overview.contours==0);
}
void cacheIntegration(){
  fs::FS card;Record record;Bounds neighbor{100000,-100000,300000,100000};
  const std::string index=row("one.mpk")+row("two.mpk",neighbor);
  card.put("/maps/index.csv",index);card.putBytes("/maps/one.mpk",pack({record}));
  card.putBytes("/maps/two.mpk",pack({record},neighbor));
  MapStore maps(card);maps.enableCache(10000);CHECK(maps.begin());CHECK(maps.selectFor({0,0}));
  const size_t before=maps.cachedBytes();maps.prefetchNearby();CHECK(maps.cachedBytes()>before);
  card.failReadAfter=0;Capture seen;CHECK(maps.visitVisible({{0,0},1},{},visit,&seen,320,480,6));
  CHECK(seen.calls==1&&maps.cacheHits()>0); // warm map/index need no SD reads
  const auto generation=maps.cacheGeneration();maps.clearCache();
  CHECK(!maps.cachedBytes()&&maps.cacheGeneration()!=generation);
  Capture failed;CHECK(!maps.visitVisible({{0,0},1},{},visit,&failed,320,480,6));
  CHECK(card.bytes("/maps/index.csv")==index);
}
int main(){cacheIntegration();qualityFiltering();framedGeometry();corruption();seamAndSelection();generatedFixtures();readFaults();
  std::cout<<checks<<" checks, "<<failures<<" failures\n";return failures?1:0;}
