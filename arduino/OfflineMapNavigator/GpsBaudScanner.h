#pragma once
#include <Arduino.h>

// Nonblocking discovery policy. The caller applies returned rates to the UART
// in the main loop, never from an SD/display receive-service callback.
class GpsBaudScanner {
 public:
  uint32_t start(uint32_t now,uint32_t configured,bool enabled,uint32_t windowMs);
  uint32_t poll(uint32_t now,bool checksummedProtocolReceived);
  bool locked() const {return locked_;}
  uint32_t baud() const {return rates_[index_];}
 private:
  uint32_t rates_[7]{9600},beganAt_=0,window_=1200;
  uint8_t count_=1,index_=0;
  bool enabled_=false,locked_=false;
};
