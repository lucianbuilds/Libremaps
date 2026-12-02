#pragma once
#include <Arduino.h>
#include <Wire.h>

class CapacitiveTouch {
 public:
  enum class Result : uint8_t { Released, Pressed, Invalid };
  explicit CapacitiveTouch(TwoWire &wire) : wire_(wire) {}
  bool begin(int sda, int scl);
  Result read(uint16_t &x, uint16_t &y, uint8_t rotation,
              bool swapAxes=false, bool invertX=false, bool invertY=false);
  bool healthy() const { return healthy_; }
  static Result decode(const uint8_t *frame, size_t size, uint16_t &x,
                       uint16_t &y, uint8_t rotation, bool swapAxes=false,
                       bool invertX=false, bool invertY=false);
 private:
  bool registers(uint8_t start, uint8_t *bytes, size_t size);
  TwoWire &wire_;
  bool ready_=false, healthy_=false;
  uint32_t lastProbe_=0;
};
