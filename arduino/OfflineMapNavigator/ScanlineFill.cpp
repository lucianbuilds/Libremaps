#include "ScanlineFill.h"

#include <algorithm>
#include <cmath>
#include <cstring>

bool ScanlineFill::begin(uint16_t width, uint16_t height, int16_t left,
                         int16_t top, int16_t right, int16_t bottom) {
  active_ = false;
  // Only the rows the last polygon marked need clearing. Wiping the whole buffer for every
  // small park or pond took most of a map frame.
  if (usedBottom_ > usedTop_)
    memset(crossings_ + (uint32_t)usedTop_ * stride_, 0, (uint32_t)(usedBottom_ - usedTop_) * stride_);
  usedTop_ = usedBottom_ = 0;
  stride_ = (width + 7U) / 8U;
  if (!width || !height || width > 480 || height > 480 ||
      (uint32_t)stride_ * height > kBufferBytes) return false;
  left_ = std::max<int16_t>(0, left);
  top_ = std::max<int16_t>(0, top);
  right_ = std::min<int16_t>(width, right);
  bottom_ = std::min<int16_t>(height, bottom);
  if (left_ >= right_ || top_ >= bottom_) return false;
  active_ = true;
  return true;
}

void ScanlineFill::addEdge(float x1, float y1, float x2, float y2) {
  if (!active_ || !std::isfinite(x1) || !std::isfinite(y1) ||
      !std::isfinite(x2) || !std::isfinite(y2) || y1 == y2) return;
  if (y1 > y2) { std::swap(x1, x2); std::swap(y1, y2); }
  // Most edges are off the screen: above, below, or right of it they mark nothing.
  if (y2 <= top_ || y1 >= bottom_ || (x1 > right_ + 1 && x2 > right_ + 1)) return;
  const bool allLeft = x1 < left_ - 1 && x2 < left_ - 1;
  // Pixel centers are sampled with a half-open vertical interval. A vertex
  // shared by two edges therefore contributes exactly once, not twice.
  const double first = std::max<double>(top_, std::ceil((double)y1 - 0.5));
  const double last = std::min<double>(bottom_, std::ceil((double)y2 - 0.5));
  if (first >= last) return;
  if (usedBottom_ <= usedTop_) { usedTop_ = (int16_t)first; usedBottom_ = (int16_t)last; }
  else {
    usedTop_ = std::min<int16_t>(usedTop_, (int16_t)first);
    usedBottom_ = std::max<int16_t>(usedBottom_, (int16_t)last);
  }
  for (int16_t y = (int16_t)first; y < (int16_t)last; ++y) {
    if (allLeft) {
      crossings_[(uint32_t)y * stride_ + left_ / 8] ^= 1U << (left_ & 7);
      continue;
    }
    const double x = x1 + ((double)y + 0.5 - y1) * ((double)x2 - x1) / ((double)y2 - y1);
    // Edges left of this tile set its initial parity. Right-hand edges need
    // no event because output ends at the tile's exclusive right boundary.
    const double column = std::ceil(x - 0.5);
    if (column >= right_) continue;
    const int16_t clipped = column < left_ ? left_ : (int16_t)column;
    crossings_[(uint32_t)y * stride_ + clipped / 8] ^= 1U << (clipped & 7);
  }
}

void ScanlineFill::finish(SpanVisitor visitor, void *context) const {
  if (!active_ || !visitor) return;
  for (int16_t y = usedTop_; y < usedBottom_; ++y) {  // other rows have no crossings
    bool inside = false;
    int16_t start = left_;
    for (int16_t x = left_; x < right_; ++x) {
      // Most bytes have no edge crossings. Jump eight pixels at once instead
      // of scanning the empty interior/exterior of every filled map polygon.
      if(!(x&7)&&x+8<=right_&&!crossings_[(uint32_t)y*stride_+x/8]){x+=7;continue;}
      const bool crossing = crossings_[(uint32_t)y * stride_ + x / 8] & (1U << (x & 7));
      if (!crossing) continue;
      if (inside && x > start) visitor(start, y, x - start, context);
      inside = !inside;
      if (inside) start = x;
    }
    if (inside && right_ > start) visitor(start, y, right_ - start, context);
  }
}
