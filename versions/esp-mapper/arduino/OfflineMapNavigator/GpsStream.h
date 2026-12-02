#pragma once
#include <TinyGPSPlus.h>
#include "UbxReceiver.h"

// One receive path for discovery and normal operation. Binary payload bytes
// must not be interpreted as NMEA sentences, even if they contain '$...*'.
class GpsStream {
 public:
  enum class Protocol:uint8_t {Unknown,Nmea,Ubx};
  GpsStream(TinyGPSPlus &nmea,UbxReceiver &ubx):nmea_(nmea),ubx_(ubx){}
  Protocol encode(uint8_t byte){
    const bool binaryByte=ubx_.inPacket();
    if(ubx_.encode(byte))return Protocol::Ubx;
    if(!binaryByte&&!ubx_.inPacket()&&nmea_.encode((char)byte))
      return ubx_.active()?Protocol::Ubx:Protocol::Nmea;
    return Protocol::Unknown;
  }
 private:
  TinyGPSPlus &nmea_;
  UbxReceiver &ubx_;
};
