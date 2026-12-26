#pragma once
// Finds what blocks the main loop. Scopes time each step; "perf" on the USB console prints
// the totals, and "perf on 30" also logs every step that takes 30 ms or longer.
// "tap" and "drag" replay a finger, so the delay from a touch to a finished screen can be
// measured without anybody at the board. Nothing here runs or prints until it is asked to.
#include <Arduino.h>

namespace Perf {
struct Row { const char *name; uint32_t count; uint64_t total; uint32_t longest; };
inline Row rows[40];
inline uint8_t rowCount = 0;
inline bool live = false;
inline uint32_t thresholdUs = 30000;

inline void record(const char *name, uint32_t us) {
  Row *row = nullptr;
  for (uint8_t i = 0; i < rowCount; ++i)
    if (rows[i].name == name) { row = &rows[i]; break; }
  if (!row) {
    if (rowCount == sizeof(rows) / sizeof(rows[0])) return;
    row = &rows[rowCount++];
    *row = Row{name, 0, 0, 0};
  }
  ++row->count;
  row->total += us;
  if (us > row->longest) row->longest = us;
  if (live && us >= thresholdUs) Serial.printf("[PERF] %lu %s %lu ms\n", (unsigned long)millis(), name, (unsigned long)(us / 1000));
}
struct Scope {
  explicit Scope(const char *n) : name(n), started(micros()) {}
  ~Scope() { record(name, micros() - started); }
  const char *name;
  uint32_t started;
};
inline void report() {
  Serial.printf("[PERF] cpu=%lu MHz\n", (unsigned long)getCpuFrequencyMhz());
  for (uint8_t i = 0; i < rowCount; ++i)
    Serial.printf("[PERF] %-10s n=%lu avg=%.1f ms max=%.1f ms total=%lu ms\n", rows[i].name, (unsigned long)rows[i].count,
                  rows[i].count ? rows[i].total / 1000.0 / rows[i].count : 0.0, rows[i].longest / 1000.0, (unsigned long)(rows[i].total / 1000));
  rowCount = 0;
}

// ---- replayed finger -------------------------------------------------------------------
struct Finger {
  volatile bool active = false;
  bool pressSeen = false, waiting = false;
  int16_t x0 = 0, y0 = 0, x1 = 0, y1 = 0, pageBefore = 0;
  uint32_t started = 0, duration = 0;
};
inline Finger finger;
inline void play(int x0, int y0, int x1, int y1, uint32_t ms) {
  finger.x0 = x0; finger.y0 = y0; finger.x1 = x1; finger.y1 = y1;
  finger.duration = ms;
  finger.pressSeen = false; finger.waiting = true;
  finger.started = millis();
  finger.active = true;
}
// True while the replayed finger is on the glass.
inline bool fingerAt(uint16_t &x, uint16_t &y) {
  if (!finger.active) return false;
  const uint32_t age = millis() - finger.started;
  if (age >= finger.duration) { finger.active = false; return false; }
  x = uint16_t(finger.x0 + int32_t(finger.x1 - finger.x0) * int32_t(age) / int32_t(finger.duration));
  y = uint16_t(finger.y0 + int32_t(finger.y1 - finger.y0) * int32_t(age) / int32_t(finger.duration));
  return true;
}
inline void pressHandled(int page) {
  if (!finger.waiting || finger.pressSeen) return;
  finger.pressSeen = true;
  finger.pageBefore = int16_t(page);
  Serial.printf("[SIM] press handled +%lu ms\n", (unsigned long)(millis() - finger.started));
}
inline void presented(int page) {
  if (!finger.waiting || !finger.pressSeen || (finger.active && page == finger.pageBefore)) return;
  finger.waiting = false;
  Serial.printf("[SIM] screen %d shown +%lu ms\n", page, (unsigned long)(millis() - finger.started));
}
inline void pollFinger() {
  if (finger.waiting && !finger.active && !finger.pressSeen && millis() - finger.started > finger.duration + 600) {
    finger.waiting = false;
    Serial.println("[SIM] MISSED: the touch was never seen");
  }
}
inline bool command(const char *c) {
  int a, b, d, e, ms;
  if (!strncmp(c, "perf on", 7)) {
    const int limit = atoi(c + 7);
    thresholdUs = uint32_t(limit > 0 ? limit : 30) * 1000;
    rowCount = 0; live = true;
  } else if (!strncmp(c, "perf off", 8)) live = false;
  else if (!strncmp(c, "perf", 4)) report();
  else if (sscanf(c, "tap %d %d", &a, &b) == 2) play(a, b, a, b, 80);
  else if (sscanf(c, "drag %d %d %d %d %d", &a, &b, &d, &e, &ms) == 5 && ms > 0) play(a, b, d, e, uint32_t(ms));
  else return false;
  return true;
}
}  // namespace Perf
