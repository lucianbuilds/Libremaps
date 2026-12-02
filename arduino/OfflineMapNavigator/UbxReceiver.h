#pragma once
#include <Arduino.h>
#include "MapTypes.h"

// Receive-only UBX NAV-PVT (92-byte form). Fixed memory; no serial/SD/UI writes.
class UbxReceiver {
 public:
  struct Sample {
    GeoPoint point{};
    uint32_t receivedAt=0;
    float speedKmph=NAN,course=NAN,altitude=NAN,pdop=NAN;
    int satellites=-1,year=0,month=0,day=0,hour=0,minute=0,second=0;
    bool positionValid=false,utcValid=false;
  };
  bool encode(uint8_t byte); // True for any bounded, checksummed UBX packet.
  bool take(Sample &sample);
  bool active() const {return seenPvt_&&uint32_t(millis()-sample_.receivedAt)<5000UL;}
  bool inPacket() const {return state_>=2;}
  void reset();
  using PacketHook=void (*)(uint8_t,uint8_t,const uint8_t*,uint16_t,void*);
  void setPacketHook(PacketHook hook,void *context){hook_=hook;context_=context;}
 private:
  void decode();
  uint8_t state_=0,cls_=0,id_=0,a_=0,b_=0,receivedA_=0,payload_[512]{};
  PacketHook hook_=nullptr;void *context_=nullptr;
  uint16_t length_=0,offset_=0;
  uint32_t lastByte_=0,lastTow_=0;
  bool seenPvt_=false,pending_=false;
  Sample sample_{};
};
