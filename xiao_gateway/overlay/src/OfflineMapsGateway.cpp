#include "OfflineMapsGateway.h"
#if defined(OFFLINEMAPS_XIAO_GATEWAY)
#if !defined(SEEED_XIAO_S3)
#error "This gateway profile is only for the XIAO ESP32S3 + Wio-SX1262 kit"
#endif
#include <esp_system.h>
#include "concurrency/Lock.h"
#include "concurrency/LockGuard.h"

namespace OfflineMapsGateway {
namespace {
concurrency::Lock snapshotLock;
OfflineMapsGpsWire::Sample latest;
bool haveSample=false,sent=false;
uint32_t lastSent=0,sequence=0,bootId=0;
}
void publish(const OfflineMapsGpsWire::Sample &sample){
    concurrency::LockGuard guard(&snapshotLock);latest=sample;haveSample=true;
}
bool payload(uint8_t *out,size_t capacity,uint32_t now){
    OfflineMapsGpsWire::Sample sample;
    {concurrency::LockGuard guard(&snapshotLock);if(haveSample)sample=latest;}
    if(!bootId){do{bootId=esp_random();}while(!bootId);}
    if(!++sequence)++sequence;
    return OfflineMapsGpsWire::encode(sample,now,sequence,bootId,out,capacity);
}
bool due(uint32_t now){return !sent||uint32_t(now-lastSent)>=1000;}
void emitted(uint32_t now){lastSent=now;sent=true;}
void disconnected(){sent=false;}
}
#endif
