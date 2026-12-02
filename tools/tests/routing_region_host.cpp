#include "OfflineRouter.h"
#include "config.h"
#include <iostream>
#include <fstream>
#include <iterator>
#include <vector>
#include <string>

int main(int argc,char **argv){
  if(argc!=3){std::cerr<<"Expected routing folder and independent reference cases\n";return 2;}
  fs::FS card;unsigned checks=0,failures=0,cases=0;auto check=[&](bool ok){++checks;if(!ok){++failures;std::cerr<<"FAIL "<<checks<<" case "<<cases<<"\n";}};
  for(const auto *mode:{"driving","walking"}){
    std::ifstream file(std::string(argv[1])+"/"+mode+".rng",std::ios::binary);
    std::vector<uint8_t> bytes(std::istreambuf_iterator<char>(file),{});if(bytes.empty())return 2;
    card.putBytes(std::string("/routing/")+mode+".rng",bytes);
  }
  std::ifstream input(argv[2]);unsigned profile;GeoPoint start,end;double expected;
  while(input>>profile>>start.latE6>>start.lonE6>>end.latE6>>end.lonE6>>expected){
    ++cases;OfflineRouter router(card);check(router.beginAsync(start,end,profile==1));
    check(router.state()==OfflineRouter::State::Loading);
    // Cancel a real multi-megabyte pack after its first read, then restart.
    router.step();check(router.state()==OfflineRouter::State::Loading);
    router.clear();check(!router.busy()&&router.searchMemoryBytes()==0);
    check(router.beginAsync(start,end,profile==1));
    check(router.searchMemoryBytes()>0&&router.searchMemoryBytes()<=CONFIG_ROUTER_MEMORY_BYTES);
    for(unsigned n=0;n<10000&&router.busy();++n)router.step(256);
    if(expected<0){
      check(router.state()==OfflineRouter::State::Failed&&std::string(router.error()).find("No connected route")!=std::string::npos);
      check(router.searchMemoryBytes()==0&&!router.count());continue;
    }
    check(router.state()==OfflineRouter::State::Ready);
    if(router.state()!=OfflineRouter::State::Ready){std::cerr<<router.error()<<"\n";continue;}
    check(router.count()>=2&&router.count()<=16000);
    check(fabs(router.distance()-expected)<=std::max(0.5,expected*.0001));
    check(router.startOffset()<1&&router.endOffset()<1);
    check(router.vertices()[0].point.latE6==start.latE6&&router.vertices()[0].point.lonE6==start.lonE6);
    check(router.vertices()[router.count()-1].point.latE6==end.latE6&&router.vertices()[router.count()-1].point.lonE6==end.lonE6);
    const auto a=router.project(start),b=router.project(end,router.distance());
    check(a.valid&&a.off<1&&fabs(a.remaining-router.distance())<1);
    check(b.valid&&b.off<1&&b.remaining<1);
    check(router.cue(65535).turn==OfflineRouter::Turn::End);
    check(router.searchMemoryBytes()==0); // full graph/workspace released, only path retained
    router.clear();check(!router.count()&&router.state()==OfflineRouter::State::Empty);
  }
  check(cases==12);
  std::cout<<"Real-region firmware/reference routes: "<<cases<<" cases, "<<checks<<" checks, "<<failures<<" failures\n";
  return failures?1:0;
}
