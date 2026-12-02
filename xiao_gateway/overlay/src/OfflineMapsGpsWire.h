#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>

// Private, LOCAL UART payload inside FromRadio.packet / PRIVATE_APP (256).
// This is not an over-air protocol. No code here calls the mesh transmit path.
namespace OfflineMapsGpsWire {
constexpr size_t Size=64;
constexpr uint8_t Fix=1,Utc=2,Speed=4,Course=8,Altitude=16,Hdop=32,Pdop=64,Satellites=128;
constexpr uint32_t MaxAgeMs=2500;
struct Sample {
    uint32_t capturedAt=0,epoch=0;
    int32_t latitudeE7=0,longitudeE7=0,altitudeCm=0;
    uint32_t speedMilliKmph=0,courseE5=0;
    uint16_t hdopE2=0,pdopE2=0,satellites=0;
    uint8_t flags=0,quality=0,fixType=0;
};
inline void u16(uint8_t *p,uint16_t v){p[0]=uint8_t(v);p[1]=uint8_t(v>>8);}
inline void u32(uint8_t *p,uint32_t v){for(unsigned i=0;i<4;++i)p[i]=uint8_t(v>>(8*i));}
inline uint32_t crc32(const uint8_t *p,size_t n){
    uint32_t crc=0xffffffffu;
    for(size_t i=0;i<n;++i){crc^=p[i];for(unsigned b=0;b<8;++b)crc=(crc>>1)^(0xedb88320u&uint32_t(-int32_t(crc&1)));}
    return ~crc;
}
inline bool encode(const Sample &s,uint32_t now,uint32_t sequence,uint32_t bootId,uint8_t *out,size_t capacity){
    if(!out||capacity<Size||!sequence||!bootId)return false;
    memset(out,0,Size);memcpy(out,"OMG1",4);out[4]=1;out[5]=s.flags;u16(out+6,Size);
    const uint32_t age=now-s.capturedAt;
    // A new transmission is not a new GPS fix. Age always refers to the
    // producer's captured sample, never this periodic UART emission.
    if(age>MaxAgeMs||s.epoch<946684800u||s.epoch>4102444799u||!(s.flags&Utc)||
       s.latitudeE7<-900000000||s.latitudeE7>900000000||s.longitudeE7<-1800000000||s.longitudeE7>1800000000)
        out[5]&=uint8_t(~Fix);
    if(!(out[5]&Fix))out[5]&=Utc; // no stale speed/course/altitude/quality advertised as live
    u32(out+8,sequence);u32(out+12,s.capturedAt);u32(out+16,s.epoch);
    u32(out+20,uint32_t(s.latitudeE7));u32(out+24,uint32_t(s.longitudeE7));u32(out+28,uint32_t(s.altitudeCm));
    u32(out+32,s.speedMilliKmph);u32(out+36,s.courseE5);u16(out+40,s.hdopE2);u16(out+42,s.pdopE2);
    u16(out+44,s.satellites);out[46]=(out[5]&Fix)?s.quality:0;out[47]=(out[5]&Fix)?s.fixType:0;
    u32(out+48,bootId);u32(out+52,age); // 56..59 reserved, must remain zero
    u32(out+60,crc32(out,60));return true;
}
}
