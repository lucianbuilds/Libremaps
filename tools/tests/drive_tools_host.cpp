#include "DriveTools.h"
#include "CameraAlerts.h"
#include <cassert>
#include <cstring>
#include <string>
#include <iostream>
#include <fstream>
template<class T>void append(std::string &s,const T&v){s.append((const char*)&v,sizeof(v));}
std::string limits(const Drive::SpeedSegment *segments,unsigned count){std::string s="FMSPD001";uint32_t n=count;append(s,n);for(unsigned i=0;i<count;++i)append(s,segments[i]);return s;}
int main(int argc,char **argv){
  using namespace Drive;
  assert(approaching(200,0,0,50,true));assert(!approaching(200,180,0,50,true));
  assert(!approaching(200,90,0,50,true));assert(approaching(30,180,0,50,true));assert(approaching(200,180,NAN,50,true));
  DashboardConfig config;config.favorites=0;config.layout=99;config.widgets[0]=99;config.sanitize();assert(config.favorites==1&&config.widgets[0]==0&&config.layout==0);
  config.favorites=(1<<3)|(1<<5);assert(config.cycle(3,1)==5&&config.cycle(3,-1)==5);config.favorite(3);config.favorite(5);assert(config.favorites);
  Profiles profiles;profiles.mode=Profiles::Mode::Auto;assert(profiles.poll(0,20,12)&&profiles.active==Profiles::Kind::City);
  profiles.poll(1,80,12);profiles.poll(8002,80,12);assert(profiles.active==Profiles::Kind::Highway&&profiles.alertMeters()==450);
  profiles.poll(9000,NAN,12);profiles.poll(20000,NAN,12);assert(profiles.active==Profiles::Kind::Highway);
  profiles.poll(21000,80,21);assert(profiles.active==Profiles::Kind::Night);profiles.poll(22000,NAN,-1);assert(profiles.active==Profiles::Kind::Night);
  const GeoPoint a{37810000,-122250000},b{37820000,-122250000},p{37815000,-122250000};
  assert(project(p,a,b).off<1&&project(p,a,b).fraction>.49&&project(p,a,b).fraction<.51);
  fs::FS card;Journal journal;assert(journal.begin(card,0,0));journal.observe(0,a,36,0);journal.observe(1000,p,36,0);journal.cameraEvent();journal.observe(2000,p,0,NAN);journal.observe(13000,p,0,NAN);
  assert(journal.finish(card,14000)&&journal.count==1&&journal.records[0].cameras==1&&journal.records[0].stops==1&&fabs(journal.records[0].meters-10)<.1);
  const std::string originalSummary=card.bytes("/drive/journal.bin");
  Journal powerLoss;card.put("/drive/journal.bin",originalSummary+"partial");assert(powerLoss.load(card)&&powerLoss.failed&&powerLoss.count==1);
  assert(powerLoss.begin(card,15000,0));powerLoss.observe(15000,a,10,0);assert(powerLoss.finish(card,16000)&&powerLoss.count==2&&!powerLoss.failed);
  card.put("/drive/journal.bin",originalSummary);assert(card.rename("/drive/journal.bin","/drive/journal.bin.bak"));assert(powerLoss.load(card)&&powerLoss.count==1&&card.exists("/drive/journal.bin"));
  assert(powerLoss.begin(card,20000,0));powerLoss.observe(20000,a,10,0);card.failNextWrite=0;assert(!powerLoss.finish(card,21000)&&card.bytes("/drive/journal.bin")==originalSummary);
  Replay replay;assert(replay.begin(card,journal.records[0].id,100));assert(replay.poll(100)&&replay.sample.point.latE6==a.latE6);
  assert(!replay.poll(500));assert(replay.poll(1100)&&replay.sample.ms==1000);replay.pause(1100);assert(!replay.poll(9000));replay.pause(9100);assert(replay.poll(10100)&&replay.sample.ms==2000);
  replay.startDemo(a,0);assert(replay.poll(1000)&&replay.demo&&isfinite(replay.sample.speed));replay.stop();assert(!replay.active);
  Geofences fences;assert(fences.add(card,a,"Home reminder"));assert(fences.evaluate(a)==-1&&fences.evaluate(a)==0&&fences.evaluate(a)==-1);
  fences.gap();assert(fences.evaluate(a)==-1);fences.evaluate(b);assert(fences.evaluate(a)==-1&&fences.evaluate(a)==0);
  card.failNextWrite=2;assert(!fences.add(card,b,"Failed")&&fences.count==1);Geofences loaded;assert(loaded.load(card)&&loaded.count==1);
  assert(loaded.remove(card,0)&&loaded.count==0);
  SpeedSegment roads[2];roads[0].a=a;roads[0].b=b;roads[0].limit=50;strcpy(roads[0].name,"Known road");
  card.put("/drive/speed-limits.bin",limits(roads,1));SpeedLimits assistant;assistant.poll(card,0,p,0,30);assert(assistant.limit(p,0)==50&&std::string(assistant.road)=="Known road");
  assert(!isfinite(assistant.limit({37815000,-122240000},0)));assert(!isfinite(assistant.limit(p,90)));
  roads[1]=roads[0];roads[1].limit=30;card.put("/drive/speed-limits.bin",limits(roads,2));assistant.poll(card,2000,p,0,30);assert(assistant.ambiguous&&!isfinite(assistant.limit(p,0)));
  roads[0].flags=1;card.put("/drive/speed-limits.bin",limits(roads,1));assistant.poll(card,4000,p,180,30);assert(!isfinite(assistant.limit(p,180)));
  SpeedWarning warning;assert(!warning.poll(0,60,50));assert(warning.poll(3000,60,50));assert(!warning.poll(6000,60,50));warning.poll(7000,50,50);assert(!warning.poll(8000,60,50)&&warning.poll(11000,60,50));
  OfflineRouter::Vertex vertices[3]{{a,0,0},{p,556,0},{b,1112,0}};Timeline timeline;timeline.begin(vertices,3,100);timeline.camera(p,0,false,"Ahead");assert(timeline.step()&&timeline.count==1&&timeline.entries[0].meters>550);
  timeline.camera(a,1,false,"Behind");timeline.step();assert(timeline.count==1);
  fs::FS broken;broken.put("/drive/journal.bin","broken");Journal invalid;assert(!invalid.load(broken)&&invalid.failed);
  broken.put("/drive/speed-limits.bin","broken");SpeedLimits badLimit;badLimit.poll(broken,0,p,0,30);assert(badLimit.failed&&!isfinite(badLimit.limit(p,0)));
  broken.mkdir("/drive");broken.put("/drive/geofences.bin","bad");Geofences badFence;assert(!badFence.load(broken));
  fs::FS writes;Journal badWrite;assert(badWrite.begin(writes,1,0));writes.failNextWrite=0;badWrite.observe(10,a,20,0);assert(badWrite.failed&&!badWrite.recording);
  if(argc>1){
    std::ifstream file(std::string(argv[1])+"/drive/camera-health.bin",std::ios::binary);assert(file);std::string index((std::istreambuf_iterator<char>(file)),{});fs::FS actual;actual.put("/drive/camera-health.bin",index);
    uint32_t files=0;memcpy(&files,index.data()+16,4);std::string firstPath;
    for(unsigned i=0;i<files;++i){std::string path=index.c_str()+40+i*88;if(!i)firstPath=path;std::ifstream tile(std::string(argv[1])+path,std::ios::binary);assert(tile);std::string bytes((std::istreambuf_iterator<char>(tile)),{});actual.put(path.c_str(),bytes);}
    DataHealth health;assert(health.begin(actual));for(unsigned i=0;i<20000&&health.state==DataHealth::State::Checking;++i)health.poll(actual);
    assert(health.state==DataHealth::State::Good&&health.checked==files&&health.records==3389);
    auto damaged=actual.bytes(firstPath);damaged[damaged.size()-1]^=1;actual.put(firstPath.c_str(),damaged);assert(health.begin(actual));for(unsigned i=0;i<20000&&health.state==DataHealth::State::Checking;++i)health.poll(actual);assert(health.state==DataHealth::State::Bad);
    std::cout<<"Real camera pack CRC verification and corruption detection passed\n";
  }
  std::cout<<"Driving tools checks passed\n";
}
