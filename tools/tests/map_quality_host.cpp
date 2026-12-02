#include "MapQuality.h"
#include "MapFileReader.h"
#include <iostream>
#include <vector>

int main(){
  int checks=0,failures=0;
  auto check=[&](bool pass){++checks;if(!pass){++failures;std::cerr<<"FAIL check "<<checks<<"\n";}};
  check(MapQuality::fromSlider(-100,24,296)==0);
  check(MapQuality::fromSlider(24,24,296)==0);
  check(MapQuality::fromSlider(160,24,296)==50);
  check(MapQuality::fromSlider(296,24,296)==100);
  check(MapQuality::fromSlider(900,24,296)==100);
  for(int quality=0;quality<256;++quality){
    const auto q=MapQuality::normalized(quality);check(q<=100&&q%25==0);
    check(MapQuality::labelLimit(q)<=64);
    for(auto type:{FeatureType::Trail,FeatureType::Hazard,FeatureType::RoadMajor,
                   FeatureType::RoadMinor,FeatureType::Water,FeatureType::Summit})
      check(MapQuality::includes(type,"",q));
  }
  check(!MapQuality::includes(FeatureType::Building,"",50));
  check(MapQuality::includes(FeatureType::Building,"",100));
  check(!MapQuality::includes(FeatureType::Contour,"100 m",0));
  check(MapQuality::includes(FeatureType::Contour,"100 m",50));
  check(!MapQuality::includes(FeatureType::Contour,"120 m",50));
  check(!MapQuality::includes(FeatureType::Contour,"unknown",50));
  check(MapQuality::includes(FeatureType::Contour,"120 m",100));
  fs::FS card;std::vector<uint8_t> bytes(12345);
  for(size_t i=0;i<bytes.size();++i)bytes[i]=uint8_t(i*7);
  card.putBytes("/pack",bytes);MapFileReader reader(card.open("/pack"));
  for(size_t i=0;i<bytes.size();++i)check(reader.read()==bytes[i]);
  check(!reader.available()&&reader.read()==-1&&reader.position()==bytes.size());
  for(size_t start:{size_t(0),size_t(4070),size_t(4096),size_t(8000),size_t(12200)}){
    check(reader.seek(uint32_t(start)));uint8_t out[100]{};
    check(reader.read(out,100)==100);
    for(size_t i=0;i<100;++i)check(out[i]==bytes[start+i]);
    check(reader.seek(uint32_t(start+10)));check(reader.read()==bytes[start+10]);
  }
  check(!reader.seek(13000));check(reader.seek(12345));check(reader.read()==-1);
  card.failReadAfter=3;MapFileReader bad(card.open("/pack"));uint8_t out[10]{};
  check(bad.read(out,10)==3);check(!bad);check(!bad.available());
  std::cout<<"Map quality / buffered reads: "<<checks<<" checks, "<<failures<<" failures\n";
  return failures?1:0;
}
