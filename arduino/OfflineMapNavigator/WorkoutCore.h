// Workout app logic with no display, SD or GPS-driver dependencies: workout types,
// the plan (goal + pacing), the running session (time, distance, splits, pace, rest)
// and number formatting. WorkoutUI.h draws it and feeds it GPS fixes.
#pragma once
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

namespace Workout {

constexpr float kMile = 1609.344f;
constexpr uint8_t kMaxSplits = 60;     // 60 miles / km is more than a day on foot
constexpr uint32_t kPaceWindowMs = 25000;

enum class Kind : uint8_t { Cardio, Strength, Timed };
enum class Metric : uint8_t { None, Pace, Speed, Split };  // Split = time per 500 m (rowing)
enum class GoalKind : uint8_t { None, Distance, Time };

struct Type {
  const char *name;
  const char *sub;
  bool gps;          // can record a route
  Metric metric;     // how pace is expressed
  Kind kind;
  float met;         // metabolic equivalent, for the calorie estimate
  float defaultSpm;  // default target, seconds per metre (0 = none)
};
constexpr uint8_t kTypeCount = 13;
inline const Type &typeInfo(uint8_t id) {
  static const Type t[kTypeCount] = {
      {"Run", "Outdoor or treadmill", true, Metric::Pace, Kind::Cardio, 9.8f, 540.0f / kMile},
      {"Walk", "Steady and easy", true, Metric::Pace, Kind::Cardio, 3.5f, 1000.0f / kMile},
      {"Hike", "Trails and climbs", true, Metric::Pace, Kind::Cardio, 6.0f, 1380.0f / kMile},
      {"Bike", "Opens the Bike app", true, Metric::Speed, Kind::Cardio, 7.5f, 3600.0f / (15.0f * kMile)},
      {"Weight lift", "Sets and rest timer", false, Metric::None, Kind::Strength, 5.0f, 0},
      {"Row", "Erg or on the water", true, Metric::Split, Kind::Cardio, 7.0f, 135.0f / 500.0f},
      {"Swim", "Pool or open water", false, Metric::None, Kind::Timed, 7.0f, 0},
      {"Elliptical", "Low impact cardio", false, Metric::None, Kind::Timed, 5.0f, 0},
      {"HIIT", "Intervals, use Lap", false, Metric::None, Kind::Timed, 8.0f, 0},
      {"Yoga", "Flow and balance", false, Metric::None, Kind::Timed, 2.5f, 0},
      {"Stretching", "Cool down", false, Metric::None, Kind::Timed, 2.3f, 0},
      {"Ski", "Snow days", true, Metric::Speed, Kind::Cardio, 7.0f, 3600.0f / (12.0f * kMile)},
      {"Other", "Anything else", false, Metric::None, Kind::Timed, 4.0f, 0}};
  return t[id < kTypeCount ? id : kTypeCount - 1];
}

struct Goal {
  GoalKind kind = GoalKind::None;
  float value = 0;  // metres or seconds
};

struct Plan {
  uint8_t type = 0;
  Goal goal;
  bool paceOn = false;
  float spm = 0;         // target seconds per metre
  bool gps = true;       // record a route
  bool imperial = true;  // units chosen when the workout started
  uint16_t restSec = 90; // strength rest timer
  bool autoPause = false;
  bool lowPower = false; // slow the processor down while this workout runs
  float weightKg = 70;
  bool trail = true;     // allow the trail / water view while tracking
  uint8_t muscle = 0;    // strength: 0 skipped, 1 legs, 2 abs, 3 chest, 4 back, 5 shoulders, 6 other
};

constexpr uint8_t kChoose = kTypeCount;  // the "Choose for me" entry after the real types
inline const char *muscleName(uint8_t m) {
  static const char *n[7] = {"", "Legs", "Abs", "Chest", "Back", "Shoulders", "Other"};
  return n[m < 7 ? m : 0];
}
// Workouts that need no equipment, for "Choose for me".
inline bool noEquipment(uint8_t id) { return id == 0 || id == 1 || id == 2 || id == 8 || id == 9 || id == 10; }

inline float unitMeters(bool imperial) { return imperial ? kMile : 1000.0f; }

// ---- formatting ----------------------------------------------------------------
inline void fmtTime(uint32_t sec, char *out, size_t n) {
  const uint32_t h = sec / 3600, m = sec % 3600 / 60, s = sec % 60;
  if (h) snprintf(out, n, "%lu:%02lu:%02lu", (unsigned long)h, (unsigned long)m, (unsigned long)s);
  else snprintf(out, n, "%lu:%02lu", (unsigned long)m, (unsigned long)s);
}
inline void fmtDist(float meters, bool imperial, char *out, size_t n, int decimals = 2) {
  snprintf(out, n, "%.*f", decimals, meters / unitMeters(imperial));
}
inline void fmtPace(float spm, bool imperial, char *out, size_t n) {
  if (!(spm > 0) || !isfinite(spm)) { snprintf(out, n, "--:--"); return; }
  const float s = spm * unitMeters(imperial);
  if (s > 5999) { snprintf(out, n, "--:--"); return; }
  fmtTime((uint32_t)(s + 0.5f), out, n);
}
inline void fmtSpeed(float spm, bool imperial, char *out, size_t n) {
  if (!(spm > 0) || !isfinite(spm)) { snprintf(out, n, "--"); return; }
  snprintf(out, n, "%.1f", 3600.0f / (spm * unitMeters(imperial)));
}
// Time per 500 m, the rowing pace unit.
inline void fmtSplit(float spm, char *out, size_t n) {
  if (!(spm > 0) || !isfinite(spm) || spm * 500.0f > 5999) { snprintf(out, n, "--:--"); return; }
  fmtTime((uint32_t)(spm * 500.0f + 0.5f), out, n);
}
inline void fmtLong(uint32_t sec, char *out, size_t n) {
  if (sec < 60) snprintf(out, n, "%lus", (unsigned long)sec);
  else if (sec < 3600) snprintf(out, n, "%lu min", (unsigned long)(sec / 60));
  else snprintf(out, n, "%luh %lum", (unsigned long)(sec / 3600), (unsigned long)(sec % 3600 / 60));
}

// Metres between two E6 coordinates. Exact enough below a few kilometres.
inline float stepMeters(int32_t aLat, int32_t aLon, int32_t bLat, int32_t bLon) {
  const double mid = (aLat + (double)bLat) * 0.5e-6 * 0.017453292519943295;
  const double dy = (bLat - (double)aLat) * 1e-6 * 111132.0;
  const double dx = (bLon - (double)aLon) * 1e-6 * 111320.0 * cos(mid);
  return (float)sqrt(dx * dx + dy * dy);
}

// ---- the running session ----------------------------------------------------------
struct Session {
  enum class State : uint8_t { Idle, Running, Paused, Ended };
  struct Sample { uint32_t t; float d; };

  Plan plan;
  State state = State::Idle;
  bool autoPaused = false;
  float unitM = kMile;

  uint32_t movingMs = 0, resumeAt = 0;
  float dist = 0, elev = 0;

  bool haveLast = false, haveAlt = false;
  int32_t lastLat = 0, lastLon = 0;
  uint32_t lastPointAt = 0, lastMoveAt = 0;
  uint8_t rejects = 0;
  float refAlt = 0;

  uint16_t sets = 0, laps = 0;
  uint32_t restUntil = 0;
  bool restOver = true;
  float lastLapSec = 0, lastLapDist = 0, lastLapTime = 0, lastLapMeters = 0;

  uint16_t splitSec[kMaxSplits];
  uint8_t splitCount = 0;
  float lastSplitSec = 0;

  Sample ring[24];
  uint8_t ringHead = 0, ringCount = 0;

  bool halfSaid = false, goalDone = false;

  void begin(const Plan &p) {
    *this = Session();
    plan = p;
    unitM = unitMeters(p.imperial);
    state = State::Paused;
  }
  bool active() const { return state == State::Running || state == State::Paused; }
  uint32_t elapsedMs(uint32_t now) const { return movingMs + (state == State::Running ? now - resumeAt : 0); }
  float elapsedSec(uint32_t now) const { return elapsedMs(now) / 1000.0f; }

  void resume(uint32_t now) {
    if (state == State::Running) return;
    state = State::Running; resumeAt = now; autoPaused = false; lastMoveAt = now;
    haveLast = false;  // do not count the distance covered while paused
  }
  void pause(uint32_t now, bool automatic = false) {
    if (state != State::Running) return;
    movingMs += now - resumeAt; state = State::Paused; autoPaused = automatic;
  }
  void end(uint32_t now) { pause(now); state = State::Ended; }

  // Feed an accepted GPS point. Returns true if it added distance.
  bool addPoint(uint32_t now, int32_t latE6, int32_t lonE6, float altMeters) {
    if (state != State::Running) return false;
    bool added = false;
    if (haveLast) {
      const float step = stepMeters(lastLat, lastLon, latE6, lonE6);
      const float dt = (now - lastPointAt) / 1000.0f;
      if (step >= 1.5f && dt > 0) {
        if (step / dt > 45.0f) {  // a jump, not movement: ignore, re-anchor if it persists
          if (++rejects >= 3) { rejects = 0; lastLat = latE6; lastLon = lonE6; lastPointAt = now; }
          return false;
        }
        rejects = 0; dist += step; added = true; lastMoveAt = now;
        ring[ringHead] = Sample{elapsedMs(now), dist};
        ringHead = (ringHead + 1) % 24; if (ringCount < 24) ++ringCount;
      } else if (step < 1.5f) { return false; }
    }
    lastLat = latE6; lastLon = lonE6; lastPointAt = now; haveLast = true;
    if (isfinite(altMeters)) {
      if (!haveAlt) { refAlt = altMeters; haveAlt = true; }
      else if (altMeters - refAlt >= 3.0f) { elev += altMeters - refAlt; refAlt = altMeters; }
      else if (refAlt - altMeters >= 3.0f) refAlt = altMeters;
    }
    return added;
  }

  // Seconds per metre over the last ~25 s, 0 when there is not enough movement yet.
  float currentSpm(uint32_t now) const {
    if (state != State::Running || ringCount == 0) return 0;
    const uint32_t t = elapsedMs(now);
    const Sample *base = nullptr;
    for (uint8_t i = 0; i < ringCount; ++i) {
      const Sample &s = ring[(ringHead + 24 - ringCount + i) % 24];
      if (t - s.t <= kPaceWindowMs) { base = &s; break; }
    }
    if (!base) return 0;
    const float dt = (t - base->t) / 1000.0f, dd = dist - base->d;
    return dt >= 8.0f && dd > 5.0f ? dt / dd : 0;
  }
  float avgSpm(uint32_t now) const { return dist > 20.0f ? elapsedSec(now) / dist : 0; }
  // Positive means ahead of the target pace, in seconds.
  float aheadSec(uint32_t now) const { return plan.paceOn && plan.spm > 0 ? dist * plan.spm - elapsedSec(now) : 0; }
  // 0..1 toward the goal, or -1 when there is none.
  float progress(uint32_t now) const {
    float p = -1;
    if (plan.goal.kind == GoalKind::Distance && plan.goal.value > 0) p = dist / plan.goal.value;
    else if (plan.goal.kind == GoalKind::Time && plan.goal.value > 0) p = elapsedSec(now) / plan.goal.value;
    return p < 0 ? p : (p > 1 ? 1 : p);
  }
  uint16_t calories(uint32_t now) const {
    return (uint16_t)(typeInfo(plan.type).met * plan.weightKg * elapsedSec(now) / 3600.0f + 0.5f);
  }

  // Records any distance splits completed since the last call; returns how many.
  uint8_t updateSplits(uint32_t now) {
    uint8_t added = 0;
    if (!plan.gps) return 0;
    while (splitCount < kMaxSplits && dist >= (splitCount + 1) * unitM) {
      const float t = elapsedSec(now);
      splitSec[splitCount++] = (uint16_t)min(65535.0f, t - lastSplitSec + 0.5f);
      lastSplitSec = t; ++added;
    }
    return added;
  }
  void addLap(uint32_t now) {
    const float t = elapsedSec(now);
    lastLapTime = t - lastLapSec; lastLapMeters = dist - lastLapDist;
    lastLapSec = t; lastLapDist = dist; ++laps;
  }
  void addSet(uint32_t now) { ++sets; restUntil = now + plan.restSec * 1000UL; restOver = false; }
  // Seconds of rest left, 0 when none is running.
  uint32_t restLeft(uint32_t now) const {
    return restUntil && (int32_t)(restUntil - now) > 0 ? (restUntil - now + 999) / 1000 : 0;
  }
};

}  // namespace Workout
