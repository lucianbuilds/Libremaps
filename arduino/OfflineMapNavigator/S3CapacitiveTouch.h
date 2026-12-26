#pragma once
#include "CapacitiveTouch.h"
// ES3C35P integrated touch: address 0x55, 16-bit register pointers.
class S3CapacitiveTouch {
 public:
  using Result=CapacitiveTouch::Result;
  explicit S3CapacitiveTouch(TwoWire &wire):wire_(wire){}
  bool begin(int sda,int scl);
  Result read(uint16_t &x,uint16_t &y,uint8_t rotation,bool swap=false,bool invertX=false,bool invertY=false);
  bool healthy() const {return healthy_;}
  static Result decode(const uint8_t *points,size_t size,uint8_t count,uint16_t &x,uint16_t &y,
                       uint8_t rotation,bool swap=false,bool invertX=false,bool invertY=false);
 private:
  bool registers(uint16_t reg,uint8_t *bytes,size_t size);
  bool probe();
  TwoWire &wire_;
  uint32_t lastProbe_=0;
  uint8_t points_=1;
  bool failedRead(uint16_t &x,uint16_t &y,Result &result);
  Result last_=Result::Released;
  uint16_t lastX_=0,lastY_=0;
  uint8_t failures_=0;
  bool ready_=false,healthy_=false;
};
