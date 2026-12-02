#include "OfflineMapsGateway.h"
#include <cstring>
#include <iostream>
namespace {
constexpr int meshtastic_Config_PositionConfig_GpsMode_ENABLED=1;
struct Datum {
    bool valid=true;uint32_t ageMs=0,raw=0;double amount=0;
    bool isValid()const{return valid;}uint32_t age()const{return ageMs;}
    uint32_t value()const{return raw;}double kmph()const{return amount;}double meters()const{return amount;}
};
struct Fixture {
    uint32_t now=10000;bool hasValidLocation=true,locked=true,connected=true;
    struct {struct {bool fixed_position=false;int gps_mode=1;}position;}config;
    struct {uint32_t timestamp=1700000000;int32_t latitude_i=378000000,longitude_i=-1222700000;
        uint32_t fix_quality=1,fix_type=3,PDOP=115;}p;
    struct {Datum location,date,time,speed,course,altitude,hdop,satellites;}reader;
    bool hasLock()const{return locked;}bool isConnected()const{return connected;}uint32_t millis()const{return now;}
    Fixture(){reader.location.ageMs=350;reader.speed.amount=0.123;reader.course.raw=12345;
        reader.altitude.amount=-12.34;reader.hdop.raw=80;reader.satellites.raw=9;}
    void publish(){
#include "OfflineMapsGatewayGps.inc"
    }
};
uint32_t read32(const uint8_t *p){return uint32_t(p[0])|uint32_t(p[1])<<8|uint32_t(p[2])<<16|uint32_t(p[3])<<24;}
}
int testGpsProducer(int &checks){
    using namespace OfflineMapsGpsWire;
    int failures=0;auto check=[&](bool ok){++checks;if(!ok){++failures;std::cerr<<"GPS producer FAIL "<<checks<<"\n";}};
    uint8_t out[Size];Fixture f;
    auto snapshot=[&](){f.publish();check(OfflineMapsGateway::payload(out,sizeof(out),f.now));};
    snapshot();check(out[5]==255&&read32(out+12)==9650&&read32(out+52)==350);
    check(read32(out+32)==123&&read32(out+36)==12345000&&int32_t(read32(out+28))==-1234);
    f.now+=1000;f.reader.location.ageMs+=1000;snapshot();
    check(read32(out+12)==9650&&read32(out+52)==1350&&(out[5]&Fix)); // publication cannot rejuvenate old coordinates
    check(OfflineMapsGateway::payload(out,sizeof(out),13000)&&!(out[5]&Fix));
    f=Fixture();f.reader.location.ageMs=2000;snapshot();check(!(out[5]&Fix));
    f=Fixture();f.reader.location.valid=false;snapshot();check(!(out[5]&Fix));
    f=Fixture();f.config.position.fixed_position=true;snapshot();check(!(out[5]&Fix));
    f=Fixture();f.config.position.gps_mode=0;snapshot();check(!(out[5]&Fix));
    f=Fixture();f.locked=false;snapshot();check(!(out[5]&Fix));
    f=Fixture();f.connected=false;snapshot();check(!(out[5]&Fix));
    f=Fixture();f.hasValidLocation=false;snapshot();check(!(out[5]&Fix));
    f=Fixture();f.reader.date.ageMs=2000;snapshot();check(!(out[5]&(Fix|Utc)));
    f=Fixture();f.reader.time.valid=false;snapshot();check(!(out[5]&(Fix|Utc)));
    f=Fixture();f.reader.speed.ageMs=2000;f.reader.course.raw=36000;f.reader.altitude.amount=12001;
    f.reader.hdop.raw=0;f.p.PDOP=65536;f.reader.satellites.raw=256;snapshot();
    check(out[5]==(Fix|Utc)&&out[46]==1&&out[47]==3);
    f=Fixture();f.p.timestamp=0;snapshot();check(!(out[5]&Fix));
    return failures;
}
