#include "OfflineRouter.h"
#include "NavigationSession.h"
#include "VoicePlayer.h"
#include "RoutingMemory.h"
#include <iostream>
#include <string>
#include <vector>
#include <cstring>
#include <fstream>
#include <iterator>

namespace {
void put(std::vector<uint8_t> &v,uint32_t n){for(int i=0;i<4;++i)v.push_back(n>>(8*i));}
void scalar(std::vector<uint8_t> &v,float f){uint32_t n;memcpy(&n,&f,4);put(v,n);}
void checksum(std::vector<uint8_t> &v){uint32_t hash=2166136261UL;for(size_t i=32;i<v.size();++i){hash^=v[i];hash*=16777619UL;}for(int i=0;i<4;++i)v[28+i]=hash>>(8*i);}
std::vector<uint8_t> pack(bool restrictTurn=false,bool disconnected=false){
  std::vector<uint8_t> v={'R','N','G','1'};put(v,1);put(v,5);put(v,10);put(v,restrictTurn?1:0);put(v,6);put(v,1);put(v,0);
  const int32_t lat[]={37000000,37000000,37001000,37001000,37000000},lon[]={-122000000,-121999000,-121999000,-122000000,-121998000};
  const uint32_t first[]={0,2,5,7,9},count[]={2,3,2,2,1};
  for(int i=0;i<5;++i){put(v,lat[i]);put(v,lon[i]);put(v,first[i]);put(v,count[i]);}
  const uint32_t targets[]={1,3,0,2,4,1,3,0,2,1};const float length[]={90,120,90,110,90,110,90,120,90,90};
  for(int i=0;i<10;++i){put(v,disconnected?0:targets[i]);scalar(v,length[i]);put(v,1);put(v,0);}
  if(restrictTurn){put(v,0);put(v,3);}const char names[]="\0Road";v.insert(v.end(),names,names+sizeof(names));checksum(v);return v;
}
// Arrive from a one-way road. The junction has only TWO outgoing edges, both
// with the incoming road's name: a turn to the goal plus a straight branch.
// A bend with only the reverse edge is not a decision junction.
std::vector<uint8_t> junctionPack(bool fork,bool right=false,bool renamed=false,bool restricted=false){
  const char names[]="\0Road\0Next";
  std::vector<uint8_t> v={'R','N','G','1'};put(v,1);put(v,4);put(v,3);put(v,restricted?1:0);put(v,sizeof(names));put(v,1);put(v,0);
  const int32_t lat[]={37000000,37000000,right?36999000:37001000,37000000};
  const int32_t lon[]={-122000000,-121999000,-121999000,-121998000};
  const uint32_t first[]={0,1,3,3},count[]={1,2,0,0};
  for(int i=0;i<4;++i){put(v,lat[i]);put(v,lon[i]);put(v,first[i]);put(v,count[i]);}
  const uint32_t targets[]={1,2,fork?3u:0u};
  for(int i=0;i<3;++i){put(v,targets[i]);scalar(v,i==1?110.0f:90.0f);put(v,i==1&&renamed?6:1);put(v,0);}
  if(restricted){put(v,0);put(v,2);}v.insert(v.end(),names,names+sizeof(names));checksum(v);return v;
}
std::vector<uint8_t> wav(uint32_t bytes=320){std::vector<uint8_t> v={'R','I','F','F'};put(v,bytes+36);
  for(char c:std::string("WAVEfmt "))v.push_back(c);put(v,16);v.insert(v.end(),{1,0,1,0});put(v,16000);put(v,32000);v.insert(v.end(),{2,0,16,0});
  for(char c:std::string("data"))v.push_back(c);put(v,bytes);v.resize(v.size()+bytes);return v;}
}
int main(int argc,char **argv){int checks=0,failures=0;auto check=[&](bool pass){++checks;if(!pass){++failures;std::cerr<<"FAIL "<<checks<<"\n";}};
  check(RoutingMemory::canAllocate(0,CONFIG_ROUTER_MEMORY_BYTES,uint64_t(CONFIG_ROUTER_MEMORY_BYTES)+CONFIG_ROUTER_UI_RESERVE_BYTES));
  check(!RoutingMemory::canAllocate(0,CONFIG_ROUTER_MEMORY_BYTES,uint64_t(CONFIG_ROUTER_MEMORY_BYTES)+CONFIG_ROUTER_UI_RESERVE_BYTES-1));
  check(!RoutingMemory::canAllocate(CONFIG_ROUTER_MEMORY_BYTES,1,UINT64_MAX));
  check(!RoutingMemory::canAllocate(UINT64_MAX,1,UINT64_MAX));
  fs::FS card;OfflineRouter router(card);const GeoPoint a{37000000,-122000000},c{37001000,-121999000};
  card.putBytes("/routing/driving.rng",pack());
  for(int cancelAfter=0;cancelAfter<=5;++cancelAfter){
    check(router.beginAsync(a,c,true));check(router.state()==OfflineRouter::State::Loading&&router.busy());
    for(int i=0;i<cancelAfter;++i)router.step();
    check(router.busy());router.clear();
    check(!router.busy()&&router.searchMemoryBytes()==0&&!router.count());
    router.step();check(router.state()==OfflineRouter::State::Empty);
  }
  check(router.beginAsync(a,c,true));
  check(router.loadingPercent()==0);
  uint8_t progress=0;
  for(int i=0;i<10&&router.state()==OfflineRouter::State::Loading;++i){
    router.step();check(router.loadingPercent()>=progress&&router.loadingPercent()<=100);progress=router.loadingPercent();
  }
  check(router.loadingPercent()==100);
  check(router.state()==OfflineRouter::State::Searching);router.step(100);
  check(router.state()==OfflineRouter::State::Ready&&fabs(router.distance()-200)<.1);
  auto asyncBad=pack();asyncBad.back()^=1;card.putBytes("/routing/driving.rng",asyncBad);
  check(router.beginAsync(a,c,true));router.step();
  check(router.state()==OfflineRouter::State::Failed&&!router.busy()&&router.searchMemoryBytes()==0);
  card.putBytes("/routing/driving.rng",pack());check(router.beginAsync(a,c,true));
  card.failReadAfter=36;router.step();router.step();
  check(router.state()==OfflineRouter::State::Failed&&router.searchMemoryBytes()==0);
  card.failReadAfter=std::numeric_limits<size_t>::max();
  router.clear();card.remove("/routing/driving.rng");
  check(router.state()==OfflineRouter::State::Empty);check(!router.begin(a,c,true));check(std::string(router.error()).find("driving.rng")!=std::string::npos);
  card.putBytes("/routing/driving.rng",pack());check(router.begin(a,c,true));check(router.state()==OfflineRouter::State::Searching);
  for(int i=0;i<100&&router.state()==OfflineRouter::State::Searching;++i)router.step(1);
  check(router.state()==OfflineRouter::State::Ready&&router.count()==3&&fabs(router.distance()-200)<.1);
  check(router.vertices()[1].point.lonE6==-121999000);check(!strcmp(router.cueName(0),"Road"));
  auto projection=router.project(a);check(projection.valid&&projection.off<1&&projection.remaining>199);
  projection=router.project(c,180,0);check(projection.valid&&projection.remaining<1);
  check(router.startOffset()<1&&router.endOffset()<1);router.clear();check(!router.count()&&router.state()==OfflineRouter::State::Empty);
  card.putBytes("/routing/driving.rng",pack(true));check(router.begin(a,c,true));router.step(100);
  check(router.state()==OfflineRouter::State::Ready&&fabs(router.distance()-210)<.1);check(router.vertices()[1].point.lonE6==-122000000);
  card.putBytes("/routing/driving.rng",pack(false,true));check(router.begin(a,c,true));router.step(100);check(router.state()==OfflineRouter::State::Failed);
  auto damaged=pack();damaged.back()^=1;card.putBytes("/routing/driving.rng",damaged);check(!router.begin(a,c,true));check(std::string(router.error()).find("checksum")!=std::string::npos);
  damaged=pack();damaged[32+8]=99;checksum(damaged);card.putBytes("/routing/driving.rng",damaged);check(!router.begin(a,c,true));
  damaged=pack();damaged[24]=2;card.putBytes("/routing/driving.rng",damaged);check(!router.begin(a,c,true));
  card.putBytes("/routing/driving.rng",pack());card.failReadAfter=36;check(!router.begin(a,c,true));check(router.state()==OfflineRouter::State::Failed);
  card.failReadAfter=std::numeric_limits<size_t>::max();check(!router.begin({0,0},c,true));
  for(bool right:{false,true}){
    const GeoPoint goal{right?36999000:37001000,-121999000};
    card.putBytes("/routing/driving.rng",junctionPack(true,right));check(router.begin(a,goal,true));router.step(100);
    check(router.state()==OfflineRouter::State::Ready);
    if(router.state()==OfflineRouter::State::Ready){
      check(router.cue(0).turn==(right?OfflineRouter::Turn::Right:OfflineRouter::Turn::Left));
      check(router.cue(0).vertex==1&&fabs(router.project(a).toTurn-90)<.1f);
      check(router.cue(1).turn==OfflineRouter::Turn::End);
    }
  }
  // Do not turn every same-name curve into an instruction simply because the
  // reverse direction is available. A real name change still merits a cue.
  for(bool renamed:{false,true}){
    card.putBytes("/routing/driving.rng",junctionPack(false,false,renamed));check(router.begin(a,c,true));router.step(100);
    check(router.state()==OfflineRouter::State::Ready);
    if(router.state()==OfflineRouter::State::Ready)check(router.cue(0).turn==(renamed?OfflineRouter::Turn::Left:OfflineRouter::Turn::End));
  }
  // A signed/mandatory turn is still useful guidance even when the other
  // physical exit is forbidden. Do not guide onto the forbidden exit.
  card.putBytes("/routing/driving.rng",junctionPack(true,false,false,true));check(router.begin(a,c,true));router.step(100);
  check(router.state()==OfflineRouter::State::Ready);
  if(router.state()==OfflineRouter::State::Ready)check(router.cue(0).turn==OfflineRouter::Turn::Left&&router.vertices()[2].point.latE6==c.latE6);
  router.clear();check(router.cue(0).turn==OfflineRouter::Turn::Continue&&router.cue(65535).vertex==0);
  NavigationSession gate;check(!gate.active()&&!gate.prompt(0,10,0,true,false)&&!gate.offRoutePrompt(true,true));
  gate.start(NavigationSession::Mode::Driving);check(gate.active()&&gate.road());
  check(!gate.prompt(0,400,15,true,false));check(!gate.prompt(0,30,15,false,false));check(!gate.prompt(0,30,15,true,true));
  check(gate.prompt(0,150,15,true,false)&&!gate.immediate());check(!gate.prompt(0,140,15,true,false));
  check(gate.prompt(0,40,15,true,false)&&gate.immediate());check(!gate.prompt(0,41,15,true,false));check(!gate.prompt(0,20,15,true,false));
  check(gate.prompt(1,20,15,true,false));check(gate.offRoutePrompt(true,true));check(!gate.offRoutePrompt(true,true));
  check(!gate.offRoutePrompt(true,false));check(gate.offRoutePrompt(true,true));gate.stop();
  check(!gate.prompt(2,0,0,true,false)&&!gate.offRoutePrompt(true,true));
  gate.start(NavigationSession::Mode::Walking);check(!gate.prompt(0,80,1,true,false));check(gate.prompt(0,25,1,true,false));check(gate.prompt(0,8,1,true,false));
  gate.start(NavigationSession::Mode::Gpx);check(gate.active()&&!gate.road());
  VoicePlayer::Wave wave;card.putBytes("/audio/test.wav",wav());File input=card.open("/audio/test.wav");check(VoicePlayer::inspect(input,wave)&&wave.offset==44&&wave.bytes==320);
  auto badWav=wav();badWav[24]=0;card.putBytes("/bad.wav",badWav);input=card.open("/bad.wav");check(!VoicePlayer::inspect(input,wave));
  badWav=wav();badWav[22]=2;card.putBytes("/bad.wav",badWav);input=card.open("/bad.wav");check(!VoicePlayer::inspect(input,wave));
  card.putBytes("/big.wav",wav(192002));input=card.open("/big.wav");check(!VoicePlayer::inspect(input,wave));
  VoicePlayer voice;TwoWire wire(0);check(!voice.play(card,wire,"/missing.wav",false,true,60)&&!voice.error()[0]);
  check(!voice.play(card,wire,"/missing.wav",true,false,60)&&!voice.error()[0]);
  check(!voice.play(card,wire,"/missing.wav",true,true,60)&&voice.error()[0]);voice.stop();check(!voice.busy());
  if(argc>1){
    auto read=[&](const std::string &path){std::ifstream f(path,std::ios::binary);return std::vector<uint8_t>(std::istreambuf_iterator<char>(f),{});};
    const auto driving=read(std::string(argv[1])+"/routing/driving.rng"),walking=read(std::string(argv[1])+"/routing/walking.rng");
    check(!driving.empty()&&!walking.empty());card.putBytes("/routing/driving.rng",driving);card.putBytes("/routing/walking.rng",walking);
    check(router.begin(a,c,true));router.step(100);check(router.state()==OfflineRouter::State::Ready&&router.count()==3);
    check(router.vertices()&&router.vertices()[1].point.latE6==37001200); // actual converter's restricted detour
    check(router.begin(a,c,false));router.step(100);check(router.state()==OfflineRouter::State::Ready&&router.count()==3);
    check(router.vertices()&&router.vertices()[1].point.latE6==37000000); // walking ignores car-only restriction
    const char *clips[]={"turn_left","turn_right","prepare_left","prepare_right","u_turn","roundabout","exit_roundabout","maneuver_ahead","continue","off_route","route_ends"};
    for(const auto *name:clips){const auto bytes=read(std::string("sdcard/audio/")+name+".wav");
      check(!bytes.empty());card.putBytes("/voice.wav",bytes);input=card.open("/voice.wav");check(VoicePlayer::inspect(input,wave));}
  }
  std::cout<<"Offline routing / explicit navigation / WAV: "<<checks<<" checks, "<<failures<<" failures\n";return failures?1:0;
}
