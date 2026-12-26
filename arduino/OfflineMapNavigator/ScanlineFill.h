#pragma once

#include <stdint.h>

// Streaming even/odd polygon rasterizer. The 1-bit crossing buffer is 19.2 KB,
// not a full RGB screen buffer. Shared-endpoint chunks and holes use the same
// parity rule, independent of ring winding. Tile clipping prevents neighboring
// copies of a large area from painting over each other's roads.
class ScanlineFill {
 public:
  typedef void (*SpanVisitor)(int16_t x, int16_t y, int16_t length, void *context);
  bool begin(uint16_t width, uint16_t height, int16_t left, int16_t top,
             int16_t right, int16_t bottom);
  void addEdge(float x1, float y1, float x2, float y2);
  void finish(SpanVisitor visitor, void *context) const;

 private:
  static constexpr uint32_t kBufferBytes = 19200;
  uint8_t crossings_[kBufferBytes]{};
  uint16_t stride_ = 0;
  int16_t left_ = 0, top_ = 0, right_ = 0, bottom_ = 0;
  int16_t usedTop_ = 0, usedBottom_ = 0;  // rows holding crossings; all others are zero
  bool active_ = false;
};
