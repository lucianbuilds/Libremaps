#include "SearchIndex.h"
#include "BackgroundService.h"
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
int checks=0;
void require(bool condition,const char *message){++checks;if(!condition)throw std::runtime_error(message);}
void run(){
  fs::FS card;SearchIndex search(card);SearchResult results[3];
  GeoPoint near{37800000,-122270000};
  card.put("/search/places.csv",
    "# name,type,latitude,longitude,keywords\n"
    "Far water,water,37000000,-122270000,lake\n"
    "Bad latitude,water,100000000,-122270000\n"
    "Bad longitude,water,37800000,-190000000\n"
    "Bad numeric,water,37abc,-122270000\n"
    "Nearest tap,poi,37800001,-122270000,drinking_water\n"
    "Middle water,water,37805000,-122270000,reservoir\n"
    "Road,road,37800000,-122270000\n"
    "Main street,major_road,37800000,-122270000\n");
  unsigned serviced=0;
  BackgroundService::setHook([](void *raw){++*static_cast<unsigned *>(raw);advanceMillis(3);},&serviced);
  require(search.find("WATER",results,3,&near)==3,"keyword/legacy case-insensitive search failed");
  BackgroundService::setHook(nullptr);
  require(serviced>100,"search must cooperatively service GPS while scanning rows");
  require(std::string(results[0].name)=="Nearest tap","nearest result must outrank earlier alphabetical row");
  require(std::string(results[1].name)=="Middle water","middle distance wrong");
  require(std::string(results[2].name)=="Far water","far distance wrong");
  require(results[0].distanceMeters<results[1].distanceMeters&&results[1].distanceMeters<results[2].distanceMeters,"distances not ascending");
  require(search.find("water",results,1,&near)==1&&std::string(results[0].name)=="Nearest tap","capacity-one ranking failed");
  require(search.find("road",results,3,&near)==2,"road type search failed");
  require(results[0].type==FeatureType::RoadMinor&&results[1].type==FeatureType::RoadMajor,"road type mapping incorrect");
  require(search.find(nullptr,results,3)==0,"null query not handled");
  require(search.find("",results,3)==0,"empty query not handled");
  require(search.find("water",nullptr,3)==0,"null results not handled");
  require(search.find("water",results,0)==0,"zero capacity not handled");
  card.put("/search/places.csv",std::string(300,'x')+",water,37800000,-122270000\n"
    "Legacy trail,trail,37800000,-122270000\r\n"
    "Bad fields,trail,37800000,-122270000,trail,extra\n");
  require(search.find("water",results,3,&near)==0,"oversized row tail was interpreted as a new row");
  require(search.find("trail",results,3,&near)==1&&std::string(results[0].name)=="Legacy trail","legacy row/CRLF recovery failed");
  require(results[0].type==FeatureType::Trail,"trail type incorrect");
  card.put("/search/places.csv",std::string(47,'a')+",hazard,37800000,-122270000,cliff\n");
  require(search.find("cliff",results,1,&near)==1,"hazard keyword failed");
  require(results[0].name[39]=='\0'&&strlen(results[0].name)==39,"truncated name not terminated");
  require(results[0].type==FeatureType::Hazard,"hazard type incorrect");
  GeoPoint dateline{0,179990000};
  card.put("/search/places.csv","Far,poi,0,170000000,water\nNear,poi,0,-179990000,water\n");
  require(search.find("water",results,2,&dateline)==2,"dateline search failed");
  require(std::string(results[0].name)=="Near"&&results[0].distanceMeters<2300,"longitude wrap distance wrong");
  const std::string source=card.bytes("/search/places.csv");
  for(size_t cut:{size_t(0),size_t(2),source.size()-2}){
    card.failReadAfter=cut;
    require(search.find("water",results,2,&dateline)==0&&search.readFailed(),
            "persistent SD read failure must terminate and discard partial search results");
    require(card.bytes("/search/places.csv")==source,"search failure must not alter source");
  }
  card.failReadAfter=std::numeric_limits<size_t>::max();
  require(search.find("water",results,2,&dateline)==2&&!search.readFailed(),"search recovers after read fault clears");
}
}
int main(){try{run();std::cout<<"SearchIndex: "<<checks<<" checks passed\n";return 0;}
  catch(const std::exception &error){std::cerr<<"SearchIndex: "<<error.what()<<"\n";return 1;}}
