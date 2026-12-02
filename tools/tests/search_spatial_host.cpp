#include "SearchIndex.h"
#include <cassert>
#include <cstring>
#include <string>
#include <iostream>
#include <fstream>
template<class T>void append(std::string&s,const T&v){s.append((const char*)&v,sizeof(v));}
uint32_t crc(const std::string&s){uint32_t c=0xffffffff;for(uint8_t b:s){c^=b;for(int n=0;n<8;++n)c=(c>>1)^(0xedb88320u&uint32_t(-int(c&1)));}return c^0xffffffff;}
void fixture(fs::FS &card){
  const std::string bodies[]={"Temescal Far,water,37010000,-122250000\n","Temescal Near,water,37810000,-122250000\n","Lake Temescal Lookout,summit,37811000,-122250000\n","Lake Temescal Shop,poi,37810001,-122250000\n"};
  std::string data,directory;uint32_t offset=0;
  for(unsigned i=0;i<4;++i){int16_t lat=i?3781:3701,lon=-12225;uint8_t type=i<2?5:i==2?10:13;append(directory,lat);append(directory,lon);directory+=(char)type;directory.append(3,0);append(directory,offset);uint32_t bytes=bodies[i].size(),checksum=crc(bodies[i]),records=1;append(directory,bytes);append(directory,checksum);append(directory,records);data+=bodies[i];offset+=bytes;}
  std::string header="FMSEAR02";uint32_t bytes=data.size(),checksum=crc(data),cells=4,records=4;append(header,bytes);append(header,checksum);append(header,bytes);append(header,cells);append(header,records);
  card.put("/search/places.csv",data);card.put("/search/spatial.csv",data);card.put("/search/spatial.idx",header+directory);
}
void finish(SearchIndex&s){for(unsigned i=0;i<10000&&s.searching();++i)s.step(17,0);assert(!s.searching());}
int main(int argc,char **argv){
  fs::FS card;fixture(card);SearchIndex search(card);SearchResult results[8];GeoPoint near{37810000,-122250000};
  assert(search.begin("Lake Temescal",results,8,&near)&&search.spatial());assert(std::string(search.category())=="Water");
  search.step(4096,0);assert(search.count()==0);search.step(44,0);assert(search.count()==1&&std::string(results[0].name)=="Temescal Near");
  finish(search);assert(!search.readFailed()&&search.count()==4&&search.progress()==100);
  assert(std::string(results[0].name)=="Temescal Near"&&std::string(results[1].name)=="Temescal Far");
  assert(results[2].type==FeatureType::Poi&&results[3].type==FeatureType::Summit);
  const char *queries[]={"Park Redwood","Trail Ridge","Mount Diablo","Road Broadway","Railway Central","Building Library","Cliff Rock","Parking Center","Contour 20","Boundary County"};
  for(auto q:queries){assert(search.begin(q,results,8,&near));assert(std::string(search.category())!="All categories");finish(search);assert(!search.readFailed());}
  assert(search.begin("Lakewood",results,8,&near)&&std::string(search.category())=="All categories");finish(search);
  auto source=card.bytes("/search/places.csv");auto modified=source;modified[0]='X';card.put("/search/places.csv",modified);
  assert(search.begin("Lake Temescal",results,8,&near));finish(search);assert(search.readFailed()&&search.count()==0);card.put("/search/places.csv",source);
  auto data=card.bytes("/search/spatial.csv");modified=data;modified[2]='Z';card.put("/search/spatial.csv",modified);
  assert(search.begin("Lake Temescal",results,8,&near));finish(search);assert(search.readFailed()&&!search.count());card.put("/search/spatial.csv",data);
  assert(search.begin("lake Temescal",results,8,&near));search.step(30,0);search.cancel();assert(!search.searching());
  card.failReadAfter=0;assert(!search.begin("Lake",results,8,&near)&&search.readFailed());
  if(argc>1){
    fs::FS actual;for(const char *name:{"places.csv","spatial.csv","spatial.idx"}){
      std::ifstream input(std::string(argv[1])+"/search/"+name,std::ios::binary);assert(input);std::string bytes((std::istreambuf_iterator<char>(input)),{});actual.put((std::string("/search/")+name).c_str(),bytes);
    }
    SearchIndex real(actual);SearchResult nearest[64];GeoPoint oakland{37804600,-122271200};
    assert(real.find("Lake Temescal",nearest,64,&oakland)>0&&!real.readFailed());
    assert(std::string(nearest[0].name)=="Lake Temescal");
    bool lake=false;for(unsigned i=0;i<real.count();++i)if(std::string(nearest[i].name)=="Lake Temescal"&&nearest[i].type==FeatureType::Water)lake=true;assert(lake);
    std::cout<<"Real supplied Oakland categorized search passed\n";
  }
  std::cout<<"Categorized nearest-first spatial search checks passed\n";
}
