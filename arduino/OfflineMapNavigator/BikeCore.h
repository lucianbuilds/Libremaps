// Bike app logic with no display, SD or GPS-driver dependencies: the trail difficulty rating,
// the terrain profile it is computed from, the live grade, and the stats drawer's timer.
// BikeTrails.h and BikeUI.h use it; tools/tests/bike_core_host.cpp tests it.
#pragma once
#include <math.h>
#include <stdint.h>
#include <stdio.h>

namespace BikeCore {

constexpr float kFoot = 0.3048f;
constexpr float kMile = 1609.344f;

// ---- difficulty --------------------------------------------------------------------------
enum class Rating : uint8_t { Unknown, Easy, Moderate, Intermediate, Technical };
inline const char *ratingName(Rating r) {
  static const char *n[] = {"", "Easy", "Moderate", "Intermediate", "Technical"};
  return n[(uint8_t)r];
}
inline const char *ratingCaps(Rating r) {
  static const char *n[] = {"", "EASY", "MODERATE", "INTERMEDIATE", "TECHNICAL"};
  return n[(uint8_t)r];
}

struct TrailShape {
  bool elevation = false;    // the three grade figures below are known
  float avgGrade = 0;        // percent, mean steepness up or down
  float maxGrade = 0;        // percent, steepest stretch of at least 150 ft
  float climbFtPerMile = 0;
  float gainMeters = 0;
  bool switchback = false;   // turns more than 110 degrees within 30 ft
  int8_t mtbScale = -1;      // OpenStreetMap mtb:scale, -1 when the map does not carry it
};
// The highest tier that any one figure reaches. Without terrain data the climbs are not known, so
// only an mtb:scale tag can rate the trail.
inline Rating rate(const TrailShape &s) {
  int tier = 0;
  auto raise = [&](int t) { if (t > tier) tier = t; };
  if (s.mtbScale >= 0) raise(s.mtbScale <= 1 ? 2 : s.mtbScale == 2 ? 3 : 4);
  if (s.elevation) {
    raise(s.avgGrade < 4 ? 1 : s.avgGrade <= 7 ? 2 : s.avgGrade <= 11 ? 3 : 4);
    raise(s.maxGrade < 8 ? 1 : s.maxGrade <= 12 ? 2 : s.maxGrade <= 18 ? 3 : 4);
    raise(s.climbFtPerMile < 100 ? 1 : s.climbFtPerMile <= 220 ? 2 : s.climbFtPerMile <= 380 ? 3 : 4);
  }
  if (tier && s.switchback) raise(3);
  return (Rating)tier;
}

// Fills the grade figures from heights sampled every `step` metres. A NAN separates stretches that do
// not touch. `scratch` holds n floats. The terrain grid is coarse (90 m on SRTM3), so a level path across
// a steep slope reads as a row of little climbs. Each height is therefore replaced by a straight-line fit
// over kFitReach on both sides, and "sustained" is measured over kSustained, which is more than the 150 ft
// asked for because 150 ft is less than one cell of the grid.
constexpr float kFitReach = 140.0f, kSustained = 120.0f;  // metres
inline void measureProfile(const float *h, uint16_t n, float step, float *scratch, TrailShape &out) {
  const int reach = (int)lroundf(kFitReach / step) < 1 ? 1 : (int)lroundf(kFitReach / step);
  const int window = (int)ceilf(kSustained / step - 0.01f) < 1 ? 1 : (int)ceilf(kSustained / step - 0.01f);
  float gain = 0, change = 0, length = 0, steepest = 0;
  for (uint16_t a = 0; a < n;) {
    if (!isfinite(h[a])) { ++a; continue; }
    uint16_t b = a;
    while (b < n && isfinite(h[b])) ++b;  // one stretch: [a, b)
    for (int i = a; i < b; ++i) {
      const int from = i - reach < a ? a : i - reach, to = i + reach >= b ? b - 1 : i + reach;
      const float midX = (from + to) * 0.5f - i;
      float mean = 0, sxy = 0, sxx = 0;
      for (int k = from; k <= to; ++k) mean += h[k];
      mean /= to - from + 1;
      for (int k = from; k <= to; ++k) { const float x = k - i - midX; sxy += x * (h[k] - mean); sxx += x * x; }
      scratch[i] = sxx > 0 ? mean - sxy / sxx * midX : h[i];
    }
    float low = scratch[a];
    for (int i = a + 1; i < b; ++i) {
      change += fabsf(scratch[i] - scratch[i - 1]);
      length += step;
      if (scratch[i] - low >= 2.0f) { gain += scratch[i] - low; low = scratch[i]; }
      else if (scratch[i] < low) low = scratch[i];
    }
    if (b - a >= 2 && scratch[b - 1] > low) gain += scratch[b - 1] - low;
    const int span = window < b - 1 - a ? window : b - 1 - a;  // a short trail is measured end to end
    for (int i = a; span > 0 && i + span < b; ++i) {
      const float g = fabsf(scratch[i + span] - scratch[i]) / (span * step) * 100;
      if (g > steepest) steepest = g;
    }
    a = b;
  }
  out.elevation = length > 0;
  if (!out.elevation) return;
  out.gainMeters = gain;
  out.avgGrade = change / length * 100;
  out.maxGrade = steepest;
  out.climbFtPerMile = (gain / kFoot) / (length / kMile);
}

// Watches a path point by point for a turn of more than 110 degrees inside 30 ft.
class TurnWatcher {
 public:
  void restart() { n_ = 0; have_ = false; }
  // Metres east and north of any fixed origin. Returns true when the turn is reached.
  bool add(float x, float y) {
    if (!have_) { have_ = true; x_ = x; y_ = y; return false; }
    const float dx = x - x_, dy = y - y_, len = sqrtf(dx * dx + dy * dy);
    if (len < 1.0f) return false;  // too short to have a direction
    x_ = x; y_ = y;
    const float heading = atan2f(dx, dy) * 57.29578f;
    bool found = false;
    // The turn happens between the end of an earlier leg and the start of this one.
    float between = 0;
    for (int i = n_ - 1; i >= 0; --i) {
      float d = fabsf(fmodf(heading - legs_[i].heading + 540.0f, 360.0f) - 180.0f);
      if (d > 110.0f) found = true;
      between += legs_[i].len;
      if (between > 30 * kFoot) break;
    }
    if (n_ == kLegs) { for (int i = 1; i < kLegs; ++i) legs_[i - 1] = legs_[i]; --n_; }
    legs_[n_++] = Leg{heading, len};
    return found;
  }

 private:
  static constexpr int kLegs = 10;
  struct Leg { float heading, len; };
  Leg legs_[kLegs]{};
  int n_ = 0;
  bool have_ = false;
  float x_ = 0, y_ = 0;
};

// ---- live climb and grade ------------------------------------------------------------------
// Height readings wander: the terrain grid is coarse and GPS heights drift by metres. Both numbers
// come from a straight-line fit over the last stretch of the ride, so a level path does not gather climb.
class ClimbMeter {
 public:
  static constexpr float kSpan = 2 * kFitReach;  // the climb uses the same smoothing as the trail list
  void restart() { head_ = count_ = 0; haveLow_ = false; }  // the height source changed; the climb is kept
  void add(float dist, float alt) {
    if (!isfinite(alt) || (count_ && dist - at(count_ - 1).dist < 5.0f)) return;
    s_[(head_ + count_) % kSize] = Sample{dist, alt};
    if (count_ < kSize) ++count_;
    else head_ = (head_ + 1) % kSize;
    float height, slope;
    if (!fit(kSpan, height, slope)) return;
    if (!haveLow_ || height < low_) { low_ = height; haveLow_ = true; }
    else if (height - low_ >= 2.0f) { gain += height - low_; low_ = height; }
  }
  // Percent over the last `span` metres, NAN until the ride has covered them.
  float percent(float span) const {
    float height, slope;
    return count_ && at(count_ - 1).dist - at(0).dist >= span && fit(span, height, slope) ? slope * 100 : NAN;
  }
  float gain = 0;  // metres climbed

 private:
  static constexpr int kSize = 60;
  struct Sample { float dist, alt; };
  const Sample &at(int i) const { return s_[(head_ + i) % kSize]; }
  // Height in the middle of the last `span` metres, and the slope there.
  bool fit(float span, float &height, float &slope) const {
    const float end = at(count_ - 1).dist;
    float md = 0, ma = 0, sxy = 0, sxx = 0;
    int first = count_;
    while (first > 0 && end - at(first - 1).dist <= span) { --first; md += at(first).dist; ma += at(first).alt; }
    const int n = count_ - first;
    if (n < 2) return false;
    md /= n; ma /= n;
    for (int i = first; i < count_; ++i) { const float x = at(i).dist - md; sxy += x * (at(i).alt - ma); sxx += x * x; }
    slope = sxx > 0 ? sxy / sxx : 0;
    height = ma;
    return true;
  }
  Sample s_[kSize]{};
  int head_ = 0, count_ = 0;
  float low_ = 0;
  bool haveLow_ = false;
};

// ---- the stats drawer ----------------------------------------------------------------------
// First opening: closes by itself after 25 seconds. Opened again after that, it stays open until its
// chevron is tapped. Tapping the open drawer itself keeps it open too.
class Drawer {
 public:
  static constexpr uint32_t kAutoCloseMs = 25000;
  bool open() const { return open_; }
  bool pinned() const { return open_ && pinned_; }
  void tapTab(uint32_t now) {
    if (open_) { open_ = pinned_ = timedOut_ = false; return; }
    open_ = true; pinned_ = timedOut_; closeAt_ = now + kAutoCloseMs;
  }
  void tapBody() { if (open_) pinned_ = true; }
  bool poll(uint32_t now) {  // true when it has just closed
    if (!open_ || pinned_ || (int32_t)(now - closeAt_) < 0) return false;
    open_ = false; timedOut_ = true;
    return true;
  }

 private:
  bool open_ = false, pinned_ = false, timedOut_ = false;
  uint32_t closeAt_ = 0;
};

// ---- text ------------------------------------------------------------------------------------
inline void clockText(uint32_t sec, char *out, size_t n) {  // 00:52:14
  snprintf(out, n, "%02lu:%02lu:%02lu", (unsigned long)(sec / 3600), (unsigned long)(sec % 3600 / 60), (unsigned long)(sec % 60));
}
inline void durationText(uint32_t sec, char *out, size_t n) {  // 52m, 1h 08m
  if (sec < 60) snprintf(out, n, "%lus", (unsigned long)sec);
  else if (sec < 3600) snprintf(out, n, "%lum", (unsigned long)(sec / 60));
  else snprintf(out, n, "%luh %02lum", (unsigned long)(sec / 3600), (unsigned long)(sec % 3600 / 60));
}
inline void distanceText(float meters, bool imperial, char *out, size_t n) {  // 4.2 mi
  snprintf(out, n, "%.1f %s", meters / (imperial ? kMile : 1000.0f), imperial ? "mi" : "km");
}
inline void awayText(float meters, bool imperial, char *out, size_t n) {  // 0.2 mi away, 150 ft away
  char d[20];
  if (meters < (imperial ? kMile : 1000.0f) * 0.1f) snprintf(d, sizeof(d), "%ld %s", lroundf((imperial ? meters / kFoot : meters) / 10) * 10, imperial ? "ft" : "m");
  else distanceText(meters, imperial, d, sizeof(d));
  snprintf(out, n, "%s away", d);
}
inline void climbText(float meters, bool imperial, char *out, size_t n) {  // +680 ft
  snprintf(out, n, "+%ld %s", lroundf(imperial ? meters / kFoot : meters), imperial ? "ft" : "m");
}

}  // namespace BikeCore
