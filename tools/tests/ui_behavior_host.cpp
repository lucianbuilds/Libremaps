#include "TouchGuard.h"
#include "UiOptions.h"
#include "GpsMotionFilter.h"
#include "config.h"
#include <iostream>
#include <string>

int main(){
  int checks=0,failures=0;
  auto check=[&](bool pass){++checks;if(!pass){++failures;std::cerr<<"FAIL "<<checks<<"\n";}};
  check(CONFIG_MESH_EXTERNAL_NODE_ENABLED==1); // approved compact second-MCU / UART client design
  check(CONFIG_GPS_SOURCE_GATEWAY==0&&UiOptions::count(UiOptions::Kind::GpsSource)==2);
  char source[90];UiOptions::label(UiOptions::Kind::GpsSource,0,source,sizeof(source));check(std::string(source)=="Direct GPS UART");
  UiOptions::label(UiOptions::Kind::GpsSource,1,source,sizeof(source));check(std::string(source)=="XIAO gateway GPS");
  TouchGuard guard;uint32_t now=1000;
  check(!guard.update(true,true,now).pressed);
  check(guard.update(true,true,now+25).pressed);
  for(uint32_t i=30;i<200;i+=5)check(!guard.update(true,true,now+i).pressed);
  check(guard.update(false,true,now+200).down);
  check(!guard.update(true,true,now+220).pressed); // 20 ms release glitch
  guard.lock(now+230); // menu opened; same finger is still down
  for(uint32_t i=235;i<1000;i+=5){const auto state=guard.update(true,true,now+i);check(!state.down&&!state.pressed);}
  guard.update(false,true,now+1000);check(!guard.update(false,true,now+1090).pressed);
  guard.update(true,true,now+1100);check(guard.update(true,true,now+1125).pressed);
  guard.update(false,true,now+1150);check(guard.update(false,true,now+1240).released);
  guard.update(true,true,now+1250);check(!guard.update(true,true,now+1275).pressed); // too soon
  guard.update(false,true,now+1300);guard.update(false,true,now+1390);
  guard.update(true,true,now+1400);check(guard.update(true,true,now+1425).pressed);
  check(!guard.update(true,false,now+1430).down); // bus error cannot synthesize a tap
  guard.update(true,true,now+1500);check(!guard.update(true,true,now+1600).pressed);
  guard.update(false,true,now+1700);guard.update(false,true,now+1790);
  guard.update(true,true,now+1800);check(guard.update(true,true,now+1825).pressed);
  TouchGuard wrap;wrap.update(true,true,UINT32_MAX-10);check(wrap.update(true,true,20).pressed);
  wrap.update(false,true,30);check(wrap.update(false,true,120).released);
  for(auto kind:{UiOptions::Kind::Orientation,UiOptions::Kind::Theme,UiOptions::Kind::Units,UiOptions::Kind::LocalTime,UiOptions::Kind::Volume,UiOptions::Kind::MeshBaud}){
    for(uint8_t index=0;index<UiOptions::count(kind);++index){char label[90];UiOptions::label(kind,index,label,sizeof(label));check(strlen(label)>0&&strlen(label)<sizeof(label));}
  }
  char zone[90];UiOptions::offsetLabel(-420,zone,sizeof(zone));check(std::string(zone)=="UTC-7 Pacific daylight");
  UiOptions::offsetLabel(345,zone,sizeof(zone));check(std::string(zone)=="UTC+5:45 Nepal");
  GpsMotionFilter motion;GeoPoint home{37800000,-122270000};
  auto point=motion.sample(home,0,1000);check(point.latE6==home.latE6&&!motion.held());
  for(int i=0;i<100;++i){GeoPoint jitter{home.latE6+(i%2?50:-50),home.lonE6};
    point=motion.sample(jitter,1.0f,2000+i*1000);check(point.latE6==home.latE6&&motion.held());}
  GeoPoint walked{home.latE6+200,home.lonE6};
  check(motion.sample(walked,1,103000).latE6==home.latE6);
  check(motion.sample(walked,1,103100).latE6==home.latE6); // duplicates too close in time
  check(motion.sample(walked,1,104000).latE6==home.latE6);
  check(motion.sample(walked,1,105000).latE6==walked.latE6&&!motion.held());
  GeoPoint moving{walked.latE6+30,home.lonE6};
  check(motion.sample(moving,4,106000).latE6==moving.latE6&&!motion.held());
  moving.latE6+=10;check(motion.sample(moving,NAN,107000).latE6==moving.latE6&&!motion.held());
  moving.latE6+=10;check(motion.sample(moving,0,150000).latE6==moving.latE6&&!motion.held());
  moving.latE6+=10;check(motion.sample(moving,0,151000,true).latE6==moving.latE6);
  std::cout<<"UI touch / choices / drift: "<<checks<<" checks, "<<failures<<" failures\n";
  return failures?1:0;
}
