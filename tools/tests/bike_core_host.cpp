// Host test for BikeCore.h: difficulty tiers, terrain profile, live climb, the stats drawer and text.
#include "BikeCore.h"
#include <cassert>
#include <cmath>
#include <cstring>
using namespace BikeCore;

static bool near(float a, float b, float tolerance) { return std::fabs(a - b) <= tolerance; }
static TrailShape shape(float avg, float steepest, float climb, bool switchback = false, int mtb = -1) {
  TrailShape s;
  s.elevation = true; s.avgGrade = avg; s.maxGrade = steepest; s.climbFtPerMile = climb; s.switchback = switchback; s.mtbScale = (int8_t)mtb;
  return s;
}

int main() {
  // One figure is enough to raise the rating.
  assert(rate(shape(3, 7, 90)) == Rating::Easy);
  assert(rate(shape(4, 7, 90)) == Rating::Moderate);
  assert(rate(shape(3, 9, 90)) == Rating::Moderate);
  assert(rate(shape(3, 7, 100)) == Rating::Moderate);
  assert(rate(shape(8, 7, 90)) == Rating::Intermediate);
  assert(rate(shape(3, 13, 90)) == Rating::Intermediate);
  assert(rate(shape(3, 7, 300)) == Rating::Intermediate);
  assert(rate(shape(3, 7, 90, true)) == Rating::Intermediate);
  assert(rate(shape(12, 7, 90)) == Rating::Technical);
  assert(rate(shape(3, 19, 90)) == Rating::Technical);
  assert(rate(shape(3, 7, 381)) == Rating::Technical);
  assert(rate(shape(3, 7, 90, false, 3)) == Rating::Technical);
  TrailShape unknown;
  unknown.switchback = true;
  assert(rate(unknown) == Rating::Unknown);  // no terrain data: no rating
  unknown.mtbScale = 0;
  assert(rate(unknown) == Rating::Intermediate);

  // A steady 6% climb of 2.3 km stays one, right to its ends.
  static float h[200], scratch[200];
  for (int i = 0; i < 101; ++i) h[i] = 100 + i * 23 * 0.06f;
  TrailShape s;
  measureProfile(h, 101, 23, scratch, s);
  assert(s.elevation && near(s.avgGrade, 6, 0.05f) && near(s.maxGrade, 6, 0.05f) && near(s.gainMeters, 138, 0.5f));
  assert(near(s.climbFtPerMile, 316.8f, 2));
  // Two stretches with a gap: the jump between them is not a climb.
  for (int i = 0; i < 50; ++i) h[i] = 100;
  h[50] = NAN;
  for (int i = 51; i < 101; ++i) h[i] = 400;
  s = TrailShape();
  measureProfile(h, 101, 23, scratch, s);
  assert(s.elevation && near(s.gainMeters, 0, 0.01f) && near(s.maxGrade, 0, 0.01f));
  // A level path whose heights wobble by 4 m every 90 m is not steep.
  for (int i = 0; i < 101; ++i) h[i] = 100 + 4 * std::sin(i * 23 * 2 * 3.14159f / 180);
  s = TrailShape();
  measureProfile(h, 101, 23, scratch, s);
  assert(s.maxGrade < 4 && s.gainMeters < 15);
  h[0] = NAN;
  s = TrailShape();
  measureProfile(h, 1, 23, scratch, s);
  assert(!s.elevation);

  // Switchback: 120 degrees within 30 ft counts, the same turn spread over 100 m does not.
  TurnWatcher t;
  assert(!t.add(0, 0) && !t.add(0, 20) && t.add(17.3f, 10));
  t.restart();
  bool found = t.add(0, 0) || t.add(0, 20);
  float x = 0, y = 20;
  for (int d = 30; d <= 120; d += 30) { x += 25 * std::sin(d * 0.01745f); y += 25 * std::cos(d * 0.01745f); found = found || t.add(x, y); }
  assert(!found);

  // Live climb: 5% for 1 km, then level with wandering heights.
  ClimbMeter c;
  assert(std::isnan(c.percent(100)));
  for (int d = 0; d <= 1000; d += 7) c.add((float)d, 50 + d * 0.05f);
  assert(near(c.percent(100), 5, 0.05f) && c.gain > 38 && c.gain < 50);
  for (int d = 1001; d <= 1600; d += 7) c.add((float)d, 100);
  const float level = c.gain;
  assert(near(level, 50, 2.1f) && near(c.percent(100), 0, 0.05f));
  for (int d = 1601; d <= 4000; d += 7) c.add((float)d, 100 + 2 * std::sin(d * 0.07f));
  assert(near(c.gain, level, 2.1f));

  // Drawer: the first opening closes after 25 s, later ones stay.
  Drawer w;
  w.tapTab(1000);
  assert(w.open() && !w.poll(25999) && w.poll(26000) && !w.open());
  w.tapTab(30000);
  assert(w.pinned() && !w.poll(990000) && w.open());
  w.tapTab(990001);
  assert(!w.open());
  w.tapTab(1000000);
  w.tapBody();
  assert(!w.poll(2000000) && w.open());
  Drawer late;  // the clock wraps while it is open
  late.tapTab(UINT32_MAX - 1000);
  assert(!late.poll(UINT32_MAX) && !late.poll(5000) && late.poll(24000));

  char b[32];
  clockText(3134, b, sizeof(b)); assert(!strcmp(b, "00:52:14"));
  durationText(3120, b, sizeof(b)); assert(!strcmp(b, "52m"));
  durationText(4080, b, sizeof(b)); assert(!strcmp(b, "1h 08m"));
  distanceText(6759, true, b, sizeof(b)); assert(!strcmp(b, "4.2 mi"));
  climbText(207.3f, true, b, sizeof(b)); assert(!strcmp(b, "+680 ft"));
  awayText(322, true, b, sizeof(b)); assert(!strcmp(b, "0.2 mi away"));
  awayText(30, true, b, sizeof(b)); assert(!strcmp(b, "100 ft away"));
  puts("bike_core: ok");
}
