#include "OfflineMapsGateway.h"
#include <iostream>
#include <cstring>
#include <thread>
int testGpsProducer(int &checks);
namespace {
uint32_t read32(const uint8_t *p){return uint32_t(p[0])|uint32_t(p[1])<<8|uint32_t(p[2])<<16|uint32_t(p[3])<<24;}
uint16_t read16(const uint8_t *p){return uint16_t(p[0])|uint16_t(p[1])<<8;}
}
int main(){int checks=0,failures=0;auto check=[&](bool b){++checks;if(!b){++failures;std::cerr<<"FAIL "<<checks<<"\n";}};
    using namespace OfflineMapsGpsWire;
    Sample s;s.flags=255;s.capturedAt=1000;s.epoch=1700000000;s.latitudeE7=378000000;s.longitudeE7=-1222700000;
    s.altitudeCm=12345;s.speedMilliKmph=1234;s.courseE5=12345000;s.hdopE2=80;s.pdopE2=115;s.satellites=12;s.quality=1;s.fixType=3;
    uint8_t bytes[80];memset(bytes,0xcc,sizeof(bytes));
    check(!encode(s,1000,0,9,bytes,64));check(!encode(s,1000,7,0,bytes,64));
    check(!encode(s,1000,7,9,bytes,63)&&bytes[0]==0xcc);check(!encode(s,1000,7,9,nullptr,64));
    check(encode(s,1001,7,9,bytes,64));check(!memcmp(bytes,"OMG1",4)&&bytes[4]==1&&bytes[5]==255&&read16(bytes+6)==64);
    check(read32(bytes+8)==7&&read32(bytes+12)==1000&&read32(bytes+16)==1700000000);
    check(int32_t(read32(bytes+20))==s.latitudeE7&&int32_t(read32(bytes+24))==s.longitudeE7);
    check(int32_t(read32(bytes+28))==12345&&read32(bytes+32)==1234&&read32(bytes+36)==12345000);
    check(read16(bytes+40)==80&&read16(bytes+42)==115&&read16(bytes+44)==12&&bytes[46]==1&&bytes[47]==3);
    check(read32(bytes+48)==9&&read32(bytes+52)==1&&read32(bytes+56)==0);
    check(bytes[64]==0xcc&&bytes[79]==0xcc);
    check(crc32((const uint8_t*)"123456789",9)==0xcbf43926u);
    check(read32(bytes+60)==crc32(bytes,60));
    check(encode(s,3500,8,9,bytes,64)&&(bytes[5]&Fix));
    check(encode(s,3501,9,9,bytes,64)&&!(bytes[5]&Fix)&&bytes[5]==Utc&&bytes[46]==0);
    check(read32(bytes+12)==1000&&read32(bytes+52)==2501); // retransmission cannot refresh capture age
    s.capturedAt=UINT32_MAX-1000;check(encode(s,500,10,9,bytes,64)&&(bytes[5]&Fix)&&read32(bytes+52)==1501);
    s.capturedAt=1000;s.latitudeE7=900000001;check(encode(s,1001,11,9,bytes,64)&&!(bytes[5]&Fix));
    s.latitudeE7=378000000;s.longitudeE7=-1800000001;check(encode(s,1001,12,9,bytes,64)&&!(bytes[5]&Fix));
    s.longitudeE7=-1222700000;s.epoch=0;check(encode(s,1001,13,9,bytes,64)&&!(bytes[5]&Fix));
    s.epoch=1700000000;s.flags=Fix;check(encode(s,1001,14,9,bytes,64)&&!(bytes[5]&Fix));
    s.flags=255;
    check(OfflineMapsGateway::due(1000));check(OfflineMapsGateway::payload(bytes,64,1000)&&!(bytes[5]&Fix));
    check(read32(bytes+48)==0x1234abcd);
    OfflineMapsGateway::publish(s);check(OfflineMapsGateway::payload(bytes,64,1000)&&(bytes[5]&Fix));
    const uint32_t seq=read32(bytes+8);OfflineMapsGateway::emitted(1000);
    check(!OfflineMapsGateway::due(1999)&&OfflineMapsGateway::due(2000));
    check(OfflineMapsGateway::payload(bytes,64,4000)&&!(bytes[5]&Fix)&&read32(bytes+8)>seq);
    OfflineMapsGateway::disconnected();check(OfflineMapsGateway::due(1001));
    OfflineMapsGateway::emitted(UINT32_MAX-500);check(!OfflineMapsGateway::due(498)&&OfflineMapsGateway::due(499));
    // Producer/consumer snapshots must not mix coordinates from different fixes.
    std::thread producer([&](){for(int i=0;i<10000;++i){Sample value=s;value.latitudeE7=i;value.longitudeE7=-i;OfflineMapsGateway::publish(value);}});
    for(int i=0;i<10000;++i){OfflineMapsGateway::payload(bytes,64,1001);const int32_t lat=int32_t(read32(bytes+20)),lon=int32_t(read32(bytes+24));
        check((lat==s.latitudeE7&&lon==s.longitudeE7)||lat==-lon);}
    producer.join();
    failures+=testGpsProducer(checks);
    std::cout<<"XIAO local GPS wire / scheduling: "<<checks<<" checks, "<<failures<<" failures\n";return failures?1:0;
}
