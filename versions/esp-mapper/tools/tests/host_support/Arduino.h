#pragma once

// Host-only Arduino subset used to execute the actual firmware data modules.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

using boolean = bool;
using byte = uint8_t;
inline uint32_t hostMillis = 0;
inline uint32_t millis() { return hostMillis; }
inline void delay(uint32_t milliseconds) { hostMillis += milliseconds; }
inline void advanceMillis(uint32_t milliseconds) { hostMillis += milliseconds; }
constexpr double DEG_TO_RAD = 0.017453292519943295;
constexpr double RAD_TO_DEG = 57.29577951308232;
constexpr double PI = 3.14159265358979323846;
constexpr double TWO_PI = 2*PI;
inline double radians(double value){return value*DEG_TO_RAD;}
inline double degrees(double value){return value*RAD_TO_DEG;}
template<typename T> inline T sq(T value){return value*value;}
template <typename T> inline T constrain(T value, T low, T high) {
  return std::max(low, std::min(high, value));
}
using std::min;
using std::max;
using std::isfinite;
using std::isnan;
