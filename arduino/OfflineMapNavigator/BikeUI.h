// Bike app: screens and touch. Data is in BikeTrails.h, the ride map in BikeMap.h, logic in BikeCore.h.
//
//   Home      New Workout, Settings, recent workouts
//   New       find nearby trails, free ride, search, recent trails
//   Nearby    trails within half a mile, nearest first
//   Search    trails by name, nearest first
//   Ride      the map with the live numbers
//   Detail    a finished ride
//   Settings  low power mode, map orientation, brightness
//
// Page::Bike is one page; bike::scr says which screen. The app is always light (Google Maps colours) and uses
// the whole display, without the status bar. Buttons register a touch box while they are drawn, so touch and
// drawing match in both orientations. Included from OfflineMapNavigator.cpp after TrailsUI.h.
#pragma once
#include "BikeFonts.h"

namespace bike {
using BikeCore::Rating;

enum class Scr : uint8_t { Home, New, Nearby, Search, Ride, Detail, Settings };
enum Act : uint8_t {
  A_Back, A_New, A_Settings, A_Ride, A_Find, A_Free, A_Search, A_Recents, A_Recent, A_Result, A_Stop, A_Tab, A_Drawer, A_Compass,
  A_Zoom, A_ZoomIn, A_ZoomOut, A_Follow, A_LowPower, A_HeadingUp, A_NorthUp, A_Bright, A_Delete
};

// ---- colours --------------------------------------------------------------------------------------------
constexpr uint16_t cCanvas = rgb(0xF1, 0xF3, 0xF4), cCard = 0xFFFF, cBorder = rgb(0xDA, 0xDC, 0xE0), cNeutral = rgb(0xE8, 0xEA, 0xED);
constexpr uint16_t cGreen = rgb(0x18, 0x80, 0x38), cBlue = rgb(0x1A, 0x73, 0xE8), cBlueDark = rgb(0x17, 0x4E, 0xA6), cBlueSoft = rgb(0xD2, 0xE3, 0xFC);
constexpr uint16_t cInk = rgb(0x20, 0x21, 0x24), cSlate = rgb(0x5F, 0x63, 0x68), cRed = rgb(0xD9, 0x30, 0x25);

// ---- state ------------------------------------------------------------------------------------------------
Scr scr = Scr::Home;
bool opened = false;             // the files were read since the app was opened
int16_t scrollY = 0, scrollMax = 0;
bool recentsOpen = false;        // landscape: the Recent trails list is unfolded
bool northUp = false;            // Settings: default map orientation
char query[24] = "";
uint32_t lastDraw = 0;

Workout::Session ride;           // distance, climb and time of the ride in progress
BikeCore::ClimbMeter climb;
BikeCore::Drawer drawer;
char rideName[kNameLen] = "";    // empty: free ride
uint32_t rideTrail = 0, rideEpoch = 0;
bool rideKnownClimb = false, rideFromTerrain = false;
constexpr uint16_t kRoutePts = 3000, kTrackPts = 3000;
GeoPoint *route = nullptr;       // the trail being followed, then your own track
uint16_t routeN = 0;
trails::Thinner trackLine;
struct Fix { GeoPoint p; int16_t alt; uint32_t sec; };
Fix pending[16];
uint8_t pendingCount = 0;
uint32_t savedAtMs = 0;
GeoPoint me{};
bool haveMe = false;
float heading = NAN;

bool follow = true, rideNorthUp = false, zoomOpen = false;
uint32_t zoomUsed = 0;
uint8_t zoomIndex = 3;
GeoPoint panAt{};
float panTurn = 0;

RideRow detail{};
File detailFile;
trails::Thinner detailLine;

struct Hit { int16_t x, y, w, h; uint8_t act; int16_t arg; };
Hit hits[48];
uint8_t hitCount = 0;
int16_t clipTop = 0, clipBottom = 0;
bool pressing = false, dragging = false, sliding = false;
int16_t downX = 0, downY = 0, lastX = 0, lastY = 0;

int W() { return screenWidth(); }
int H() { return screenHeight(); }
bool wide() { return W() > H(); }
bool riding() { return ride.active(); }

// ---- text ---------------------------------------------------------------------------------------------------
enum FontId : uint8_t { Small, Pill, Name, Bold, Title, Big, Icon, kFonts };
struct Font { const uint8_t *data; uint32_t bytes; uint8_t cap; lgfx::VLWfont vlw; lgfx::PointerWrapper source; bool ready = false; };
Font fonts[kFonts];
void openFonts() {
  if (fonts[0].ready) return;
  const struct { const uint8_t *data; uint32_t bytes; uint8_t cap; } src[kFonts] = {
      {kBikeSmall, sizeof(kBikeSmall), 9}, {kBikePill, sizeof(kBikePill), 8}, {kBikeName, sizeof(kBikeName), 11}, {kBikeBold, sizeof(kBikeBold), 14},
      {kBikeTitle, sizeof(kBikeTitle), 18}, {kBikeBig, sizeof(kBikeBig), 26}, {kBikeIcon, sizeof(kBikeIcon), 24}};
  for (int i = 0; i < kFonts; ++i) {
    Font &f = fonts[i];
    f.data = src[i].data; f.bytes = src[i].bytes; f.cap = src[i].cap;
    f.source.set(f.data, f.bytes);
    f.ready = f.vlw.loadFont(&f.source);
  }
}
void closeFonts() {
  for (Font &f : fonts) if (f.ready) { f.vlw.unloadFont(); f.ready = false; }
}
void useFont(FontId f) {
  tft.setTextSize(1);
  if (fonts[f].ready) tft.setFont(&fonts[f].vlw); else tft.setFont(&lgfx::fonts::Font2);
}
int textW(const char *s, FontId f) { useFont(f); return tft.lgfx::LGFX_Sprite::textWidth(s); }
// `base` is the line the letters stand on. align: 0 left, 1 centred on x, 2 right edge at x.
void text(const char *s, int x, int base, uint16_t color, FontId f, uint8_t align = 0) {
  useFont(f);
  tft.setTextDatum(align == 0 ? lgfx::textdatum_t::baseline_left : align == 1 ? lgfx::textdatum_t::baseline_center : lgfx::textdatum_t::baseline_right);
  tft.setTextColor(color);
  tft.lgfx::LGFXBase::drawString(s, x, base + tft.contentOffset());
}
// Centred on the height `cy`.
void textMid(const char *s, int x, int cy, uint16_t color, FontId f, uint8_t align = 0) { text(s, x, cy + (fonts[f].cap + 1) / 2, color, f, align); }
// Shortens with "..." to fit `width`. Returns the width drawn.
int textFit(const char *s, int x, int base, int width, uint16_t color, FontId f, uint8_t align = 0) {
  char out[80];
  snprintf(out, sizeof(out) - 4, "%s", s);
  if (textW(out, f) > width) {
    size_t n = strlen(out);
    while (n) {
      do --n; while (n && ((uint8_t)out[n] & 0xC0) == 0x80);  // do not cut inside a letter
      while (n && out[n - 1] == ' ') --n;
      strcpy(out + n, "\u2026");
      if (textW(out, f) <= width) break;
    }
  }
  text(out, x, base, color, f, align);
  return textW(out, f);
}
void icon(const char *glyph, int cx, int cy, uint16_t color) {
  if (!fonts[Icon].ready) return;
  const int yo = tft.contentOffset();
  useFont(Icon);
  tft.setTextDatum(lgfx::textdatum_t::middle_center);
  tft.setTextColor(color);
  tft.lgfx::LGFXBase::drawString(glyph, cx, cy + yo);
}

// ---- shapes ----------------------------------------------------------------------------------------------------
void addHit(int x, int y, int w, int h, Act a, int arg = 0) {
  const int top = max(y, (int)clipTop), bottom = min(y + h, (int)clipBottom);
  if (hitCount < 48 && bottom > top) hits[hitCount++] = Hit{(int16_t)x, (int16_t)top, (int16_t)w, (int16_t)(bottom - top), (uint8_t)a, (int16_t)arg};
}
void clipTo(int top, int bottom) {
  clipTop = top; clipBottom = bottom;
  tft.setClipRect(0, top + tft.contentOffset(), W(), bottom - top);
}
void clipAll() { clipTo(0, H()); }
void card(int x, int y, int w, int h, int r = 11) {
  meshui::roundFill(x, y + 1, w, h, r, cBorder);  // the soft lower edge
  meshui::roundFill(x, y, w, h, r, cBorder);
  meshui::roundFill(x + 1, y + 1, w - 2, h - 2, r - 1, cCard);
}
void roundButton(int cx, int cy, int r, uint16_t fill) {
  meshui::dot(cx, cy + 1, r, cBorder);
  meshui::dot(cx, cy, r, cBorder);
  meshui::dot(cx, cy, r - 1, fill);
}
void button(int x, int y, int w, int h, const char *glyph, const char *label, uint16_t fill, uint16_t ink, Act a, int arg = 0) {
  meshui::roundFill(x, y, w, h, 10, fill);
  if (glyph) icon(glyph, x + 28, y + h / 2, ink);
  textMid(label, glyph ? x + 50 : x + w / 2, y + h / 2, ink, Name, glyph ? 0 : 1);
  addHit(x, y, w, h, a, arg);
}
int ratingPill(int right, int cy, Rating r) {  // returns its width
  if (r == Rating::Unknown) return 0;
  static const uint16_t fill[] = {0, rgb(0xE8, 0xEA, 0xED), rgb(0xE6, 0xF4, 0xEA), rgb(0xE8, 0xF0, 0xFE), rgb(0xFE, 0xF7, 0xE0)};
  static const uint16_t ink[] = {0, rgb(0x3C, 0x40, 0x43), rgb(0x18, 0x80, 0x38), rgb(0x1A, 0x73, 0xE8), rgb(0xB0, 0x60, 0x00)};
  const char *s = BikeCore::ratingCaps(r);
  const int w = textW(s, Pill) + 16;
  meshui::roundFill(right - w, cy - 11, w, 22, 11, fill[(uint8_t)r]);
  textMid(s, right - w / 2, cy, ink[(uint8_t)r], Pill, 1);
  return w;
}
void header(const char *title, int right = 0) {
  roundButton(36, 36, 20, cCard);
  icon(kIconBack, 36, 36, cInk);
  addHit(8, 8, 56, 56, A_Back);
  const int room = W() - 68 - 16 - right;
  const FontId f = textW(title, Title) <= room ? Title : Bold;
  textFit(title, 68, 36 + fonts[f].cap / 2, room, cInk, f);
}
void scrollBar(int top, int bottom, int content) {
  if (scrollMax <= 0) return;
  const int h = bottom - top, thumb = max(24, h * h / content);
  tft.fillRoundRect(W() - 6, top + (h - thumb) * scrollY / scrollMax, 3, thumb, 1, cBorder);
}

// ---- power and settings --------------------------------------------------------------------------------------------
void loadSettings() { northUp = preferences.getBool("bikeNorth", false); }
// Low power mode asks the GPS receiver for one position a second, when it accepts commands.
void applyGpsRate() {
  static bool slowed = false;
  const bool slow = lowPowerMode && riding();
  if (slow == slowed || !gpsCommands || gpsRequestedHz <= 1 || gpsConfigurator.busy()) return;
  if (gpsConfigurator.start(GpsConfigurator::Operation::Rate, slow ? 1 : gpsRequestedHz, millis(), gpsTxPin >= 0, gpsBaud)) slowed = slow;
}

// ---- the ride ----------------------------------------------------------------------------------------------------------
void go(Scr s) {
  scr = s; scrollY = 0; pressing = dragging = false; screenDirty = true;
}
uint32_t nowEpoch() {
  const uint32_t gpsTime = gpsNavigation.utcEpoch();
  return gpsTime ? gpsTime : NetCheck::clockValid ? (uint32_t)time(nullptr) : 0;
}
GeoPoint position() { return hasAcceptedGpsPoint ? lastGpsPoint : view.center; }
bool liveFix() { return gpsHasFix && !gpsPositionRejected; }
// Saving runs in the background (CardWriter.h), so a save does not stop the screen.
void takeTrack() {
  cardwriter::job.appendPath = kActiveFile;
  for (uint8_t i = 0; i < pendingCount; ++i) cardwriter::addPoint(pending[i].p.latE6, pending[i].p.lonE6, pending[i].alt, pending[i].sec);
  pendingCount = 0;
}
void flushTrack() {
  if (cardwriter::busy()) return;  // the points stay in `pending` for the next call
  if (!pendingCount) return;
  if (!ensureStore()) { pendingCount = 0; return; }
  takeTrack();
  cardwriter::start();
}
void saveRide() {
  if (cardwriter::busy()) return;  // poll() tries again
  savedAtMs = millis();
  if (!ensureStore()) { pendingCount = 0; return; }
  const int cap = sizeof(cardwriter::job.write);
  const int n = snprintf(cardwriter::job.write, cap, "1,%lu,%.1f,%.1f,%u,%lu,%lu,%s\n", (unsigned long)ride.elapsedMs(millis()), ride.dist, ride.elev, rideKnownClimb, (unsigned long)rideEpoch, (unsigned long)rideTrail, rideName);
  cardwriter::job.writePath = kStateFile;
  cardwriter::job.writeLen = n > 0 && n < cap ? n : 0;
  takeTrack();
  cardwriter::start();
}
void clearRideFile() {
  cardwriter::wait();
  if (!ensureStore()) return;
  File f = SD.open(kStateFile, FILE_WRITE);
  if (f) { f.print("0\n"); f.close(); }
}
bool beginRide() {
  if (!route) route = (GeoPoint *)ps_malloc((kRoutePts + kTrackPts) * sizeof(GeoPoint));
  if (!route) { showNotice("Not enough memory for a ride"); return false; }
  Workout::Plan plan;
  plan.type = 3;
  plan.imperial = imperialUnits;
  ride.begin(plan);
  ride.resume(millis());
  climb = BikeCore::ClimbMeter();
  drawer = BikeCore::Drawer();
  trackLine.begin(route + kRoutePts, kTrackPts, 5);
  pendingCount = 0;
  rideKnownClimb = false;
  follow = true; zoomOpen = false; rideNorthUp = northUp; zoomIndex = 3; heading = NAN;
  haveMe = hasAcceptedGpsPoint;
  me = position();
  findState = Find::Idle;
  if (!tileCount || trails::meters(me.latE6, me.lonE6, tilesAt.latE6, tilesAt.lonE6) > 15000) restartTiles(me);
  openMap();
  go(Scr::Ride);
  return true;
}
// Fits a line of any length into the route buffer.
void setRoute(const GeoPoint *pts, uint16_t n) {
  const uint16_t skip = n > kRoutePts ? (n + kRoutePts - 1) / kRoutePts : 1;
  routeN = 0;
  for (uint16_t i = 0; i < n && routeN < kRoutePts; ++i)
    if (i % skip == 0 || isBreak(pts[i]) || i + 1 == n) route[routeN++] = pts[i];
}
void startRide(const char *name, const GeoPoint *pts, uint16_t n, uint32_t trailId) {
  if (riding() || !beginRide()) return;
  snprintf(rideName, sizeof(rideName), "%s", name);
  setRoute(pts, n);
  rideTrail = trailId;
  rideEpoch = nowEpoch();
  cardwriter::wait();
  if (ensureStore()) { File f = SD.open(kActiveFile, FILE_WRITE); if (f) f.close(); }  // empty it
  saveRide();
  if (!sdReady) showNotice("No SD card: this ride cannot be saved");
}
void freeRide() { startRide("", nullptr, 0, 0); }
void rideResult(uint8_t i) {
  if (i >= resultCount) return;
  const uint8_t cand = results[i];
  const uint16_t n = joinPieces(cand);
  const Cand c = D->cands[cand];
  if (n < 2) return;
  const uint32_t id = rememberTrail(c.name, c.meters, c.shape.elevation ? c.shape.gainMeters : -1, c.rating, D->line, n);
  startRide(c.name, D->line, n, id);
}
void rideRecent(uint8_t i) {
  if (i >= recentCount) return;
  const Recent r = D->recents[i];
  const uint16_t n = loadLine(r.id, D->line, kLinePts);
  if (n < 2) { showNotice("Could not read this trail"); return; }
  rememberTrail(r.name, r.meters, r.gain, r.rating, D->line, n);
  startRide(r.name, D->line, n, r.id);
}
void endRide() {
  if (!riding()) return;
  ride.end(millis());
  cardwriter::wait();
  flushTrack();
  cardwriter::wait();  // the route file is renamed below
  RideRow r{};
  r.epoch = rideEpoch ? rideEpoch : nowEpoch();
  r.id = r.epoch;
  for (uint8_t i = 0; i < rideCount; ++i) if (D->rides[i].id >= r.id) r.id = D->rides[i].id + 1;
  r.sec = ride.movingMs / 1000; r.meters = ride.dist; r.gain = rideKnownClimb ? ride.elev : -1;
  snprintf(r.name, sizeof(r.name), "%s", rideName[0] ? rideName : "Free Ride");
  const char *said = "Ride saved";
  if (ride.dist < 20) said = "No distance covered, so nothing was saved";
  else if (!ensureStore()) said = "No SD card: the ride was not saved";
  else {
    char path[40];
    ridePath(r.id, path, sizeof(path));
    if (!SD.rename(kActiveFile, path)) {
      Serial.println("[BIKE] could not store the route");
      said = "Ride saved, but its route could not be stored";
    }
    if (!appendRide(r)) said = "Could not save the ride to the card";
  }
  clearRideFile();
  ride = Workout::Session();
  closeMap();
  showNotice(said);
  go(Scr::Home);
}
void askEnd() {
  static const AlertButton buttons[] = {{"Keep riding", nullptr}, {"End workout", endRide}};
  showAlert("End workout?", "Your ride will be saved in Recent workouts.", buttons, 2);
}

// Reads a stored route a little at a time. Returns false when it is finished.
bool stepLine(File &f, trails::Thinner &out, uint32_t budgetMs) {
  if (!f) return false;
  static char part[64];
  static uint8_t len = 0;
  static uint8_t buf[512];
  if (!f.position()) len = 0;
  const uint32_t t0 = millis();
  do {
    const size_t n = f.read(buf, sizeof(buf));
    if (!n || n > sizeof(buf)) { f.close(); out.finish(); return false; }
    for (size_t i = 0; i < n; ++i) {
      if (buf[i] != '\n') { if (len + 1 < (int)sizeof(part)) part[len++] = (char)buf[i]; continue; }
      part[len] = 0; len = 0;
      long a, b;
      if (sscanf(part, "%ld,%ld", &a, &b) == 2) out.add((int32_t)a, (int32_t)b);
    }
  } while (millis() - t0 < budgetMs);
  return true;
}
// A ride that a restart interrupted goes on where it was.
bool resumeRide() {
  if (riding() || !ensureStore()) return riding();
  char line[128];
  cardwriter::wait();
  File f = SD.open(kStateFile, FILE_READ);
  if (!f) return false;
  { trails::LineReader rd(f); if (!rd.next(line, sizeof(line))) line[0] = 0; }
  f.close();
  unsigned long ms, epoch, trail;
  float dist, elev;
  unsigned known;
  int used = 0;
  if (sscanf(line, "1,%lu,%f,%f,%u,%lu,%lu,%n", &ms, &dist, &elev, &known, &epoch, &trail, &used) < 6 || !used) return false;
  if (!beginRide()) return false;
  snprintf(rideName, sizeof(rideName), "%s", line + used);
  ride.movingMs = ms; ride.dist = dist; ride.elev = climb.gain = elev;
  rideKnownClimb = known; rideEpoch = epoch; rideTrail = trail;
  routeN = 0;
  if (trail) setRoute(D->line, loadLine(trail, D->line, kLinePts));
  f = SD.open(kActiveFile, FILE_READ);
  while (stepLine(f, trackLine, 1000)) {}
  savedAtMs = millis();
  showNotice("Your ride continues");
  return true;
}

// Opening only switches the page. The files are read by the first render(), because the Workout app's touch
// handler, which calls this, leaves too little stack to read them from there.
bool startOnTrail = false;
void open() {
  page = Page::Bike;
  startOnTrail = false;
  if (riding()) openMap();
  else opened = false;
  go(riding() ? Scr::Ride : Scr::Home);
}
// From the Trails app: the trail is in trails::followLine.
void openOnTrail() {
  open();
  startOnTrail = !riding();
}
void start() {
  missingTerrainCount = 0;  // the card may have changed
  tileCount = 0;
  loadStore();
  if (!D) { showNotice("Not enough memory for Bike"); openHome(); return; }
  loadSettings();
  opened = true;
  const trails::Line &l = trails::followLine;
  if (resumeRide() || !startOnTrail || l.n < 2) return;
  startRide(l.name, l.pts, l.n, rememberTrail(l.name, l.meters, -1, Rating::Unknown, l.pts, l.n));
}

// Called for every accepted GPS point.
void onFix(uint32_t now, const GeoPoint &p) {
  if (!riding()) return;
  static uint32_t lastAt = 0;
  if (lowPowerMode && now - lastAt < 1800) return;
  // Standing still, GPS positions wander; without this the distance would grow at every stop.
  const float kmh = freshGpsSpeedKmph();
  if (haveMe && isfinite(kmh) && kmh < 1.5f && trails::meters(me.latE6, me.lonE6, p.latE6, p.lonE6) < 8) return;
  lastAt = now;
  float alt = terrain(p);
  const bool fromTerrain = isfinite(alt);
  if (!fromTerrain) alt = gpsNavigation.altitudeMeters();
  if (fromTerrain != rideFromTerrain) { climb.restart(); rideFromTerrain = fromTerrain; }  // the two do not agree
  if (isfinite(alt)) rideKnownClimb = true;
  const bool moved = ride.addPoint(now, p.latE6, p.lonE6, NAN);  // the climb is counted below
  if (haveMe && trackLine.n) {
    // Direction of travel. The receiver's own course is only good above walking speed.
    const float course = freshGpsCourseDegrees(), speed = freshGpsSpeedKmph();
    float to = NAN;
    if (isfinite(course) && speed >= 3) to = course;
    else if (trails::meters(me.latE6, me.lonE6, p.latE6, p.lonE6) >= 4) to = NavigationData::bearingDegrees(me, p);
    if (isfinite(to)) heading = isfinite(heading) ? fmodf(heading + (fmodf(to - heading + 540, 360) - 180) * 0.6f + 360, 360) : to;
  }
  if (moved || !trackLine.n) {
    climb.add(ride.dist, alt);
    ride.elev = climb.gain;
    trackLine.add(p.latE6, p.lonE6);
    if (pendingCount == 16) {  // a very slow save: keep every second point, so the route has no gap
      for (uint8_t i = 0; i < 8; ++i) pending[i] = pending[2 * i + 1];
      pendingCount = 8;
    }
    pending[pendingCount++] = Fix{p, (int16_t)(isfinite(alt) ? alt : 0), ride.elapsedMs(now) / 1000};
    if (pendingCount >= 8) flushTrack();  // early, so there is room while a save runs
  }
  me = p; haveMe = true;
}

// ---- screens: lists --------------------------------------------------------------------------------------------------------
void dateText(uint32_t epoch, char *out, size_t n) {
  if (epoch < 1000000000UL) { snprintf(out, n, "No date"); return; }
  const time_t t = (time_t)epoch + (time_t)utcOffsetMinutes * 60;
  struct tm tm;
  gmtime_r(&t, &tm);
  static const char *m[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
  snprintf(out, n, "%s %d", m[tm.tm_mon], tm.tm_mday);
}
constexpr const char *kDot = " \u2022 ";
constexpr int kGap = 12, kRowH = 56;
void rowCard(int x, int y, int w, int h, const char *name, const char *meta, Act a, int arg) {
  if (y > clipBottom || y + h < clipTop) return;
  card(x, y, w, h);
  icon(kIconRoute, x + 24, y + h / 2, cBlue);
  textFit(name, x + 46, y + h / 2 - 4, w - 46 - 30, cInk, Name);
  textFit(meta, x + 46, y + h / 2 + 15, w - 46 - 30, cSlate, Small);
  icon(kIconRight, x + w - 18, y + h / 2, cSlate);
  addHit(x, y, w, h, a, arg);
}
void emptyCard(int x, int y, int w, const char *title, const char *more) {
  card(x, y, w, kRowH);
  textFit(title, x + 16, y + 24, w - 32, cInk, Name);
  textFit(more, x + 16, y + 43, w - 32, cSlate, Small);
}
void drawRides(int x, int top, int w) {
  if (!rideCount) { emptyCard(x, top, w, "No rides yet", sdReady ? "Finished rides show here" : "Insert an SD card to keep rides"); return; }
  clipTo(top - 2, H());
  const int content = rideCount * (kRowH + kGap) + 8;
  scrollMax = max(0, content - (H() - top));
  scrollY = constrain(scrollY, (int16_t)0, scrollMax);
  for (uint8_t i = 0; i < rideCount; ++i) {
    const RideRow &r = D->rides[i];
    char date[12], dist[16], dur[16], meta[56];
    dateText(r.epoch, date, sizeof(date));
    BikeCore::distanceText(r.meters, imperialUnits, dist, sizeof(dist));
    BikeCore::durationText(r.sec, dur, sizeof(dur));
    snprintf(meta, sizeof(meta), "%s%s%s%s%s", date, kDot, dist, kDot, dur);
    rowCard(x, top + i * (kRowH + kGap) - scrollY, w, kRowH, r.name, meta, A_Ride, i);
  }
  scrollBar(top, H() - 4, content);
  clipAll();
}
void drawHome() {
  const bool land = wide();
  const int left = 16, w = land ? 180 : W() - 32;
  text("Bike", left, 38, cInk, Title);
  button(left, 60, w, 54, kIconBike, "New Workout", cGreen, cCard, A_New);
  tft.fillRect(left + 39, 97, 9, 2, cCard); tft.fillRect(left + 42, 94, 2, 9, cCard);  // the + at the bike's corner
  meshui::roundFill(left, 126, w, 54, 10, cBorder);
  button(left + 1, 127, w - 2, 52, kIconGear, "Settings", cNeutral, cInk, A_Settings);
  const int x = land ? left + w + 20 : left, y = land ? 38 : 212;
  text("RECENT WORKOUTS", x, y, cSlate, Small);
  drawRides(x, y + 12, W() - 16 - x);
}

void recentMeta(const Recent &r, char *out, size_t n) {
  char dist[16], climb[16] = "";
  BikeCore::distanceText(r.meters, imperialUnits, dist, sizeof(dist));
  if (r.gain >= 0) BikeCore::climbText(r.gain, imperialUnits, climb, sizeof(climb));
  snprintf(out, n, "%s%s%s%s%s", dist, climb[0] ? kDot : "", climb, r.rating != Rating::Unknown ? kDot : "", BikeCore::ratingName(r.rating));
}
void drawNew() {
  const bool land = wide();
  const int w = W() - 32, top = 68;
  const bool list = !land || recentsOpen;
  const int rows = !list ? 0 : max((int)recentCount, 1);
  const int listTop = land ? 200 + 4 : 230;
  const int content = land ? listTop + rows * (kRowH + kGap) : listTop + rows * (kRowH + kGap);
  scrollMax = max(0, content - (H() - top));
  scrollY = constrain(scrollY, (int16_t)0, scrollMax);
  clipTo(top, H());
  int y = top + 4 - scrollY;
  if (land) {
    const int half = (w - kGap) / 2;
    button(16, y, half, 54, kIconSearch, "Find nearby trails", cGreen, cCard, A_Find);
    button(16 + half + kGap, y, half, 54, kIconBike, "Free Ride", cBlue, cCard, A_Free);
    y += 54 + kGap;
  } else {
    button(16, y, w, 54, kIconSearch, "Find nearby trails", cGreen, cCard, A_Find);
    y += 54 + kGap;
    button(16, y, w, 54, kIconBike, "Free Ride", cBlue, cCard, A_Free);
    y += 54 + kGap;
  }
  card(16, y, w, 54);
  icon(kIconSearch, 44, y + 27, cSlate);
  textMid("Search trails", 66, y + 27, cSlate, Name);
  addHit(16, y, w, 54, A_Search);
  y += 54;
  if (land) {
    y += kGap;
    card(16, y, w, 54);
    icon(kIconRoute, 44, y + 27, cBlue);
    textMid("Recent trails", 66, y + 27, cInk, Name);
    icon(recentsOpen ? kIconUp : kIconDown, W() - 16 - 24, y + 27, cInk);
    addHit(16, y, w, 54, A_Recents);
    y += 54 + kGap;
  } else {
    text("RECENT TRAILS", 16, y + 26, cSlate, Small);
    y += 38;
  }
  if (list) {
    if (!recentCount) emptyCard(16, y, w, "No recent trails", "Trails you ride show here");
    for (uint8_t i = 0; i < recentCount; ++i) {
      char meta[64];
      recentMeta(D->recents[i], meta, sizeof(meta));
      rowCard(16, y, w, kRowH, D->recents[i].name, meta, A_Recent, i);
      y += kRowH + kGap;
    }
  }
  scrollBar(top + 2, H() - 6, content);
  clipAll();
  header("New Workout");
}
void drawResults(int top) {
  const bool land = wide();
  const int w = W() - 32, rowH = land ? 62 : 84;
  clipTo(top - 2, H());
  const int content = resultCount * (rowH + kGap) + 8;
  scrollMax = max(0, content - (H() - top));
  scrollY = constrain(scrollY, (int16_t)0, scrollMax);
  for (uint8_t i = 0; i < resultCount; ++i) {
    const Cand &c = D->cands[results[i]];
    const int y = top + i * (rowH + kGap) - scrollY;
    if (y > H() || y + rowH < top) continue;
    card(16, y, w, rowH);
    char away[28], dist[16], climb[24], meta[80];
    if (c.away < 30) snprintf(away, sizeof(away), "You are here");
    else BikeCore::awayText(c.away, imperialUnits, away, sizeof(away));
    if (!c.measured) snprintf(meta, sizeof(meta), "%s%sMeasuring\u2026", away, kDot);
    else {
      BikeCore::distanceText(c.meters, imperialUnits, dist, sizeof(dist));
      if (c.shape.elevation) BikeCore::climbText(c.shape.gainMeters, imperialUnits, climb, sizeof(climb));
      else snprintf(climb, sizeof(climb), "No elevation data");
      const bool below = !land && !c.shape.elevation;  // portrait has a free line where the rating would be
      snprintf(meta, sizeof(meta), "%s%s%s%s%s", away, kDot, dist, below ? "" : kDot, below ? "" : climb);
      if (below) text(climb, 62, y + 65, cSlate, Small);
    }
    icon(kIconRoute, 40, y + rowH / 2, cBlue);
    icon(kIconRight, W() - 16 - 18, y + rowH / 2, cSlate);
    const int right = W() - 16 - 34;
    if (land) {
      const int pill = ratingPill(right, y + rowH / 2, c.rating);
      textFit(c.name, 62, y + 27, right - pill - 70, cInk, Name);
      textFit(meta, 62, y + 47, right - pill - 70, cSlate, Small);
    } else {
      textFit(c.name, 62, y + 24, right - 58, cInk, Name);
      textFit(meta, 62, y + 43, right - 58, cSlate, Small);
      ratingPill(62 + textW(BikeCore::ratingCaps(c.rating), Pill) + 16, y + 64, c.rating);
    }
    if (c.measured) addHit(16, y, w, rowH, A_Result, i);
  }
  scrollBar(top, H() - 4, content);
  clipAll();
}
void drawNearby() {
  char badge[24];
  snprintf(badge, sizeof(badge), "%s RADIUS", imperialUnits ? "0.5 MI" : "0.8 KM");
  const int w = textW(badge, Pill) + 34;
  header("Nearby Trails", w + 8);
  meshui::roundFill(W() - 16 - w, 24, w, 24, 12, cBlueSoft);
  icon(kIconPin, W() - 16 - w + 14, 36, cBlue);
  textMid(badge, W() - 16 - 10, 36, cBlue, Pill, 2);
  int top = 72;
  if (!hasAcceptedGpsPoint) {
    textFit("No GPS fix. Trails near your last position:", 16, 80, W() - 32, cSlate, Small);
    top = 92;
  }
  if (resultCount) { drawResults(top); return; }
  if (finding()) emptyCard(16, top, W() - 32, "Looking for trails\u2026", "Reading the map on the card");
  else if (!sdReady) emptyCard(16, top, W() - 32, "No SD card", "Trails come from the map on the card");
  else if (!tileCount) emptyCard(16, top, W() - 32, "No map for this area", "Download it in Maps first");
  else emptyCard(16, top, W() - 32, "No named trails nearby", "Try Search trails or Free Ride");
}
void drawSearch() {
  header("Search");
  char s[64], count[20];
  snprintf(count, sizeof(count), "%u", resultCount);
  if (finding()) snprintf(s, sizeof(s), "Searching for \"%s\"\u2026", findQuery);
  else snprintf(s, sizeof(s), "%s search result%s for \"%s\"", count, resultCount == 1 ? "" : "s", findQuery);
  const char *order = "Nearby first";
  text(order, W() - 16, 80, cSlate, Small, 2);
  textFit(s, 16, 80, W() - 32 - textW(order, Small) - 12, cSlate, Small);
  if (resultCount) { drawResults(94); return; }
  if (finding()) return;
  emptyCard(16, 94, W() - 32, tileCount ? "No trail has that name" : "No map for this area", tileCount ? "Looked 25 miles around you" : "Download it in Maps first");
}

// ---- screens: settings ---------------------------------------------------------------------------------------------------------
int sliderX0 = 0, sliderX1 = 0;
void drawSettings() {
  header("Settings");
  const bool land = wide();
  const int w = W() - 32, tall = land ? 62 : 96, right = W() - 16 - 16;
  int y = 72;
  card(16, y, w, 62);
  textMid("Low Power Mode", 32, y + 31, cInk, Name);
  meshui::roundFill(right - 52, y + 15, 52, 32, 16, lowPowerMode ? cGreen : cNeutral);
  meshui::dot(lowPowerMode ? right - 16 : right - 36, y + 31, 13, cCard);
  addHit(16, y, w, 62, A_LowPower);
  y += 62 + kGap;
  card(16, y, w, tall);
  textMid("Default Map Orientation", 32, land ? y + 31 : y + 24, cInk, Name);
  const int segW = land ? 104 : (w - 32) / 2, segX = right - 2 * segW, segY = land ? y + 9 : y + 42;
  meshui::roundFill(segX, segY, 2 * segW, 44, 22, cNeutral);
  meshui::roundFill(segX + (northUp ? segW : 0) + 2, segY + 2, segW - 4, 40, 20, cBlue);
  textMid("Heading Up", segX + segW / 2, segY + 22, northUp ? cSlate : cCard, Name, 1);
  textMid("North Up", segX + segW + segW / 2, segY + 22, northUp ? cCard : cSlate, Name, 1);
  addHit(segX, segY - 6, segW, 56, A_HeadingUp);
  addHit(segX + segW, segY - 6, segW, 56, A_NorthUp);
  y += tall + kGap;
  card(16, y, w, tall);
  icon(kIconSun, 44, land ? y + 31 : y + 24, cInk);
  textMid("Screen Brightness", 64, land ? y + 31 : y + 24, cInk, Name);
  const int sy = land ? y + 31 : y + 66;
  sliderX0 = land ? right - 194 : 44; sliderX1 = right - 14;
  const int at = sliderX0 + (sliderX1 - sliderX0) * (screenBrightness - 10) / 90;
  meshui::roundFill(sliderX0, sy - 3, sliderX1 - sliderX0, 6, 3, cNeutral);
  meshui::roundFill(sliderX0, sy - 3, max(6, at - sliderX0), 6, 3, cBlue);
  roundButton(at, sy, 13, cCard);
  addHit(sliderX0 - 22, sy - 26, sliderX1 - sliderX0 + 44, 52, A_Bright);
}

// ---- screens: a finished ride --------------------------------------------------------------------------------------------------------
void stat(int x, int y, const char *label, const char *value) {
  text(value, x, y + 16, cInk, Bold);
  text(label, x, y + 32, cSlate, Small);
}
void drawDetail() {
  header(detail.name);
  const bool land = wide();
  char v[24];
  const int x = 16, mapX = land ? 204 : 16, mapY = 72, mapW = W() - 16 - mapX, mapH = land ? H() - 72 - 20 : 184;
  card(mapX, mapY, mapW, mapH);
  const GeoPoint *p = detailLine.pts;
  const uint16_t n = detailLine.n;
  if (detailFile) textMid("Loading\u2026", mapX + mapW / 2, mapY + mapH / 2, cSlate, Small, 1);
  else if (n < 2) textMid("No route stored", mapX + mapW / 2, mapY + mapH / 2, cSlate, Small, 1);
  else {
    GeoPoint lo = p[0], hi = p[0];
    for (uint16_t i = 1; i < n; ++i) {
      lo.latE6 = min(lo.latE6, p[i].latE6); hi.latE6 = max(hi.latE6, p[i].latE6);
      lo.lonE6 = min(lo.lonE6, p[i].lonE6); hi.lonE6 = max(hi.lonE6, p[i].lonE6);
    }
    const GeoPoint mid{lo.latE6 + (hi.latE6 - lo.latE6) / 2, lo.lonE6 + (hi.lonE6 - lo.lonE6) / 2};
    const float ew = trails::meters(mid.latE6, lo.lonE6, mid.latE6, hi.lonE6), ns = trails::meters(lo.latE6, mid.lonE6, hi.latE6, mid.lonE6);
    setView(mid, mapX + mapW / 2.0f, mapY + mapH / 2.0f, max(0.3f, max(ew / (mapW - 40), ns / (mapH - 40))), 0, W(), H());
    drawGround(p, n, 2.5f, cBlue);
    float ax, ay;
    toScreen(p[n - 1], ax, ay);
    meshui::dot(px(ax), px(ay), 6, cCard); meshui::dot(px(ax), px(ay), 4, cRed);
    toScreen(p[0], ax, ay);
    meshui::dot(px(ax), px(ay), 6, cCard); meshui::dot(px(ax), px(ay), 4, cGreen);
  }
  const int y0 = land ? 72 : mapY + mapH + 18, col = land ? 94 : 150, row = 44;
  BikeCore::distanceText(detail.meters, imperialUnits, v, sizeof(v)); stat(x, y0, "Distance", v);
  BikeCore::clockText(detail.sec, v, sizeof(v)); stat(x + col, y0, "Time", v);
  const float speed = detail.sec ? detail.meters / detail.sec * (imperialUnits ? 2.236936f : 3.6f) : 0;
  snprintf(v, sizeof(v), "%.1f %s", speed, imperialUnits ? "mph" : "kph"); stat(x, y0 + row, "Average", v);
  if (detail.gain >= 0) BikeCore::climbText(detail.gain, imperialUnits, v, sizeof(v)); else snprintf(v, sizeof(v), "--");
  stat(x + col, y0 + row, "Elev gain", v);
  dateText(detail.epoch, v, sizeof(v)); stat(x, y0 + 2 * row, "Date", v);
  const int by = H() - 20 - 48;
  button(16, by, land ? 172 : W() - 32, 48, kIconTrash, "Delete ride", cNeutral, cRed, A_Delete);
}
void deleteDetail() {
  if (detailFile) detailFile.close();
  showNotice(deleteRide(detail.id) ? "Ride deleted" : "Could not delete the ride");
  go(Scr::Home);
}

// ---- screens: the ride -------------------------------------------------------------------------------------------------------------------
constexpr int kBarH = 68;
int barTop() { return H() - (drawer.open() ? (wide() ? 144 : 216) : kBarH); }
float mapTurn() { return !follow ? panTurn : rideNorthUp || !isfinite(heading) ? 0 : heading; }
void placeView() {
  const int h = barTop();
  const bool ahead = follow ? !rideNorthUp : panTurn != 0;  // more map in front of you than behind
  setView(follow ? me : panAt, W() / 2.0f, h * (ahead ? 0.62f : 0.5f), kZooms[zoomIndex], mapTurn(), W(), h);
}
void drawLabels() {
  const Picture &p = pictures[shown];
  if (!mapMemory || !p.valid) return;
  struct Box { int x, y, w; } used[8];
  uint8_t n = 0;
  for (uint8_t i = 0; i < p.labelCount && n < 8; ++i) {
    float fx, fy;
    toScreen(p.labels[i].at, fx, fy);
    if (fx < 8 || fx > vw.w - 8 || fy < 78 || fy > vw.h - 44) continue;
    const int w = textW(p.labels[i].text, Small), x = (int)fx - w / 2, y = (int)fy;
    if (x < 8 || x + w > vw.w - 72) continue;
    bool clash = fabsf(fx - vw.ax) < w / 2 + 24 && fabsf(fy - vw.ay) < 30;
    for (uint8_t k = 0; k < n && !clash; ++k) clash = abs(y - used[k].y) < 22 && x < used[k].x + used[k].w + 10 && x + w + 10 > used[k].x;
    if (clash) continue;
    used[n++] = Box{x, y, w};
    for (const auto &o : {std::pair<int, int>{-1, 0}, {1, 0}, {0, -1}, {0, 1}}) text(p.labels[i].text, x + o.first, y + o.second, cCard, Small);
    text(p.labels[i].text, x, y, cSlate, Small);
  }
}
void drawMe() {
  float x, y;
  toScreen(me, x, y);
  if (x < -20 || y < -20 || x > vw.w + 20 || y > vw.h + 20) return;
  const int cx = px(x), cy = px(y);
  const uint16_t c = liveFix() ? cBlue : cSlate;
  meshui::dot(cx, cy, 18, liveFix() ? cBlueSoft : cNeutral);
  meshui::dot(cx, cy, 14, cCard);
  meshui::dot(cx, cy, 12, c);
  if (!isfinite(heading)) { meshui::dot(cx, cy, 4, cCard); return; }
  const float a = (heading - mapTurn()) * 0.017453293f, s = sinf(a), k = cosf(a);
  auto at = [&](float fx, float fy, int &ox, int &oy) { ox = cx + (int)lroundf(fx * k - fy * s); oy = cy + (int)lroundf(fx * s + fy * k); };
  int tx, ty, lx, ly, rx, ry, bx, by;
  at(0, -8, tx, ty); at(-6, 6, lx, ly); at(6, 6, rx, ry); at(0, 3, bx, by);
  tft.fillTriangle(tx, ty, lx, ly, bx, by, cCard);
  tft.fillTriangle(tx, ty, rx, ry, bx, by, cCard);
}
void drawScaleBar(int bottom) {
  static const float feet[] = {50, 100, 200, 500, 1000, 2640, 5280, 10560}, metric[] = {20, 50, 100, 200, 500, 1000, 2000, 5000};
  float m = 0;
  for (int i = 0; i < 8; ++i) { const float c = imperialUnits ? feet[i] * BikeCore::kFoot : metric[i]; if (!i || c / vw.mpp <= 90) m = c; }
  const int w = (int)(m / vw.mpp), x = 16, y = bottom - 22;
  char s[16];
  if (imperialUnits) { const float ft = m / BikeCore::kFoot; if (ft < 2000) snprintf(s, sizeof(s), "%.0f ft", ft); else snprintf(s, sizeof(s), "%g mi", ft / 5280); }
  else if (m < 1000) snprintf(s, sizeof(s), "%.0f m", m); else snprintf(s, sizeof(s), "%g km", m / 1000);
  tft.fillRect(x, y, w, 2, cInk);
  tft.fillRect(x, y - 5, 2, 6, cInk);
  tft.fillRect(x + w - 2, y - 5, 2, 6, cInk);
  text(s, x + 5, y - 5, cInk, Small);
  text("\u00A9 OpenStreetMap", x, bottom - 6, cSlate, Pill);
}
void drawBanner() {
  char name[kNameLen];
  snprintf(name, sizeof(name), "%s", rideName[0] ? rideName : "Free Ride");
  for (char *c = name; *c; ++c) *c = (char)toupper((unsigned char)*c);
  const int room = min(W() - 32, 340) - 32;
  const FontId f = textW(name, Bold) <= room ? Bold : Name;
  const int w = min(room, textW(name, f)) + 32;
  meshui::roundFill(16, 16, w, 44, 10, cGreen);
  textFit(name, 32, 38 + fonts[f].cap / 2, room, cCard, f);
  const char *more = !liveFix() ? (haveMe ? "GPS lost. Waiting for a fix" : "Waiting for GPS") : !mapMemory ? "No memory for the map" : tilesReady && !tileCount ? "No map on the card for this area" : nullptr;
  if (!more) return;
  const int mw = textW(more, Small) + 24;
  meshui::roundFill(16, 68, mw, 26, 13, cCard);
  textMid(more, 28, 81, cInk, Small);
}
void drawMapControls(int bottom) {
  const int x = W() - 16 - 44;
  int y = bottom - 12 - 44;
  roundButton(x + 22, y + 22, 22, cCard);
  icon(kIconTarget, x + 22, y + 22, follow ? cBlue : cSlate);
  addHit(x - 4, y - 5, 52, 54, A_Follow);
  if (zoomOpen) {
    y -= 12 + 88;
    meshui::roundFill(x, y + 1, 44, 88, 22, cBorder);
    meshui::roundFill(x, y, 44, 88, 22, cBorder);
    meshui::roundFill(x + 1, y + 1, 42, 86, 21, cCard);
    tft.drawFastHLine(x + 8, y + 44, 28, cBorder);
    icon(kIconPlus, x + 22, y + 23, zoomIndex ? cInk : cBorder);
    icon(kIconMinus, x + 22, y + 65, zoomIndex + 1 < kZoomCount ? cInk : cBorder);
    addHit(x - 6, y - 6, 56, 50, A_ZoomIn);
    addHit(x - 6, y + 44, 56, 50, A_ZoomOut);
  } else {
    y -= 12 + 44;
    roundButton(x + 22, y + 22, 22, cCard);
    tft.fillRect(x + 9, y + 21, 11, 2, cInk); tft.fillRect(x + 13, y + 17, 2, 10, cInk);  // + and - side by side
    tft.fillRect(x + 25, y + 21, 10, 2, cInk);
    addHit(x - 4, y - 5, 52, 54, A_Zoom);
  }
}
void drawCompassButton(int cx, int cy) {
  roundButton(cx, cy, 22, rideNorthUp ? cNeutral : cCard);
  if (rideNorthUp) {
    tft.fillTriangle(cx, cy - 13, cx - 5, cy - 3, cx + 5, cy - 3, cSlate);
    textMid("N", cx, cy + 6, cInk, Pill, 1);
    return;
  }
  const float a = -mapTurn() * 0.017453293f, s = sinf(a), k = cosf(a);  // toward north on screen
  const int nx = cx + lroundf(12 * s), ny = cy - lroundf(12 * k), sx = cx - lroundf(12 * s), sy = cy + lroundf(12 * k);
  const int ax = lroundf(5 * k), ay = lroundf(5 * s);
  tft.fillTriangle(nx, ny, cx - ax, cy - ay, cx + ax, cy + ay, cRed);
  tft.fillTriangle(sx, sy, cx - ax, cy - ay, cx + ax, cy + ay, cSlate);
}
void drawBar() {
  const int top = barTop(), w = W(), cy = top + kBarH / 2, mid = w / 2;
  addHit(0, top, w, H() - top, A_Drawer);
  meshui::roundFill(mid - 30, top - 20, 60, 30, 8, cCard);  // the tab
  tft.fillRect(0, top, w, H() - top, cCard);
  icon(drawer.open() ? kIconDown : kIconUp, mid, top - 8, cInk);
  addHit(mid - 40, top - 30, 80, 46, A_Tab);
  meshui::dot(38, cy, 22, cNeutral);
  icon(kIconClose, 38, cy, cInk);
  addHit(8, cy - 30, 62, 60, A_Stop);
  drawCompassButton(w - 38, cy);
  addHit(w - 70, cy - 30, 62, 60, A_Compass);
  char speed[16], dist[16];
  const float kmh = liveFix() ? freshGpsSpeedKmph() : NAN;
  if (isfinite(kmh)) snprintf(speed, sizeof(speed), "%.1f", imperialUnits ? kmh * 0.621371f : kmh); else snprintf(speed, sizeof(speed), "--");
  snprintf(dist, sizeof(dist), "%.1f", ride.dist / (imperialUnits ? BikeCore::kMile : 1000.0f));
  const char *speedUnit = imperialUnits ? "MPH" : "KPH", *distUnit = imperialUnits ? "MI" : "KM";
  tft.drawFastVLine(mid, cy - 14, 28, cBorder);
  if (wide()) {
    // Speed ends at the divider and distance starts there, so the numbers keep their place as they grow.
    const int base = cy + fonts[Big].cap / 2;
    text(speedUnit, mid - 12, base, cSlate, Small, 2);
    text(speed, mid - 12 - textW(speedUnit, Small) - 4, base, cInk, Big, 2);
    text(dist, mid + 12, base, cInk, Big);
    text(distUnit, mid + 12 + textW(dist, Big) + 4, base, cSlate, Small);
  } else {  // no room for the units beside the numbers
    text(speed, mid - 44, cy + 5, cInk, Title, 1);
    text(speedUnit, mid - 44, cy + 20, cSlate, Small, 1);
    text(dist, mid + 44, cy + 5, cInk, Title, 1);
    text(distUnit, mid + 44, cy + 20, cSlate, Small, 1);
  }
  if (!drawer.open()) return;
  tft.drawFastHLine(16, top + kBarH, w - 32, cBorder);
  const int rowMid = top + kBarH + (H() - top - kBarH - 8) / 2;
  const char *label[3] = {"TIME", "ELEV GAIN", "GRADE"};
  for (int i = 0; i < 3; ++i) {
    char s[20];
    if (i == 0) BikeCore::clockText(ride.elapsedMs(millis()) / 1000, s, sizeof(s));
    else if (i == 1) {
      if (rideKnownClimb) snprintf(s, sizeof(s), "+%ld %s", lroundf(imperialUnits ? ride.elev / BikeCore::kFoot : ride.elev), imperialUnits ? "FT" : "M");
      else snprintf(s, sizeof(s), "--");
    } else {
      const float g = climb.percent(rideFromTerrain ? 100 : 150);
      if (isfinite(g)) snprintf(s, sizeof(s), "%.1f%%", g); else snprintf(s, sizeof(s), "--");
    }
    const int x = w * (2 * i + 1) / 6;
    text(s, x, rowMid + 1, cInk, Bold, 1);
    text(label[i], x, rowMid + 19, cSlate, Pill, 1);
  }
}
void drawRide() {
  placeView();
  const int bottom = barTop();
  tft.setClipRect(0, tft.contentOffset(), W(), bottom);
  drawPicture();
  if (route) {
    if (routeN) { drawGround(route, routeN, 4.5f, cBlueDark); drawGround(route, routeN, 3, cBlue); }
    if (routeN) drawGround(trackLine.pts, trackLine.n, 1.5f, cBlueSoft);  // what you have ridden of it
    else { drawGround(trackLine.pts, trackLine.n, 4.5f, cBlueDark); drawGround(trackLine.pts, trackLine.n, 3, cBlue); }
    if (trackLine.n && haveMe) {  // from the last stored point to you
      const GeoPoint tip[2] = {trackLine.pts[trackLine.n - 1], me};
      drawGround(tip, 2, routeN ? 1.5f : 3, routeN ? cBlueSoft : cBlue);
    }
  }
  drawLabels();
  if (haveMe) drawMe();
  drawScaleBar(bottom);
  clipAll();
  drawBanner();
  drawMapControls(bottom);
  drawBar();
}

void render() {
  openFonts();
  if (!opened && !riding()) start();
  if (page != Page::Bike) return;
  hitCount = 0;
  scrollMax = 0;
  clipAll();
  if (scr != Scr::Ride) tft.fillScreen(cCanvas);
  switch (scr) {
    case Scr::Home: drawHome(); break;
    case Scr::New: drawNew(); break;
    case Scr::Nearby: drawNearby(); break;
    case Scr::Search: drawSearch(); break;
    case Scr::Ride: drawRide(); break;
    case Scr::Detail: drawDetail(); break;
    case Scr::Settings: drawSettings(); break;
  }
  lastDraw = millis();
  // Leave the text settings the way the other screens expect them.
  tft.setContentOffset(tft.contentOffset());
  tft.setFont(&lgfx::fonts::Font0);
  tft.setTextDatum(TL_DATUM);
}

// ---- the loop -------------------------------------------------------------------------------------------------------------------------------------
constexpr uint32_t kSliceMs = 20;  // longest piece of work between two looks at the touch screen
void poll(uint32_t now) {
  const bool here = page == Page::Bike;
  if (riding() && now - savedAtMs >= 15000) saveRide();
  applyGpsRate();
  if (!here) {
    if (page != Page::Editor) {
      closeMap();  // give the memory back; a ride goes on without the map
      if (opened && !riding()) {
        opened = false;
        findState = Find::Idle;
        if (tileFile) tileFile.close();
        if (detailFile) detailFile.close();
        closeFonts();
        free(D); D = nullptr;
        free(route); route = nullptr;
        tileCount = resultCount = rideCount = recentCount = 0;
      }
    }
    return;
  }
  if (scr == Scr::Ride && riding()) {
    if (drawer.poll(now)) screenDirty = true;
    if (zoomOpen && now - zoomUsed > 8000) { zoomOpen = false; screenDirty = true; }
    if (!tilesReady) stepTiles(kSliceMs);
    else if (mapMemory) {
      placeView();
      checkPicture(kZooms[zoomIndex]);
      if (stepPicture(kSliceMs)) screenDirty = true;
    }
    if (now - lastDraw >= (lowPowerMode ? 3000UL : 1000UL) && !pressing) screenDirty = true;
  } else if (scr == Scr::Nearby || scr == Scr::Search) {
    if (stepFind(kSliceMs)) screenDirty = true;
  } else if (scr == Scr::Detail && detailFile && !stepLine(detailFile, detailLine, kSliceMs)) screenDirty = true;
}

// ---- touch ----------------------------------------------------------------------------------------------------------------------------------------------
void openNearby() { startFind(position(), nullptr); go(Scr::Nearby); }
void applySearch(const char *s) {  // from the keyboard
  while (*s == ' ') ++s;
  snprintf(query, sizeof(query), "%s", s);
  for (size_t n = strlen(query); n && query[n - 1] == ' ';) query[--n] = 0;
  page = Page::Bike;
  if (!query[0]) { go(Scr::New); return; }
  startFind(position(), query);
  go(Scr::Search);
}
void openDetail(uint8_t i) {
  if (i >= rideCount) return;
  detail = D->rides[i];
  char path[40];
  ridePath(detail.id, path, sizeof(path));
  if (detailFile) detailFile.close();
  detailLine.begin(D->line, kLinePts, 5);
  detailFile = SD.open(path, FILE_READ);
  go(Scr::Detail);
}
void setBrightness(int x) {
  const int v = constrain(10 + (x - sliderX0) * 90 / max(1, sliderX1 - sliderX0), 10, 100);
  if (v == screenBrightness) return;
  screenBrightness = (uint8_t)v;
  setBacklight();
  screenDirty = true;
}
void act(uint8_t a, int arg) {
  screenDirty = true;
  switch ((Act)a) {
    case A_Back:
      if (scr == Scr::Nearby || scr == Scr::Search) { findState = Find::Idle; go(Scr::New); }
      else go(Scr::Home);
      break;
    case A_New: recentsOpen = false; go(Scr::New); break;
    case A_Settings: go(Scr::Settings); break;
    case A_Ride: openDetail((uint8_t)arg); break;
    case A_Find: openNearby(); break;
    case A_Free: freeRide(); break;
    case A_Search: beginEditor(EditTarget::BikeSearch, Page::Bike, ""); break;
    case A_Recents: recentsOpen = !recentsOpen; scrollY = recentsOpen ? 132 : 0; break;  // brings the list into sight
    case A_Recent: rideRecent((uint8_t)arg); break;
    case A_Result: rideResult((uint8_t)arg); break;
    case A_Stop: askEnd(); break;
    case A_Tab: drawer.tapTab(millis()); break;
    case A_Drawer: drawer.tapBody(); break;
    case A_Compass:
      rideNorthUp = !rideNorthUp;
      if (!follow) panTurn = rideNorthUp || !isfinite(heading) ? 0 : heading;
      break;
    case A_Zoom: zoomOpen = true; zoomUsed = millis(); break;
    case A_ZoomIn: if (zoomIndex) --zoomIndex; zoomUsed = millis(); break;
    case A_ZoomOut: if (zoomIndex + 1 < kZoomCount) ++zoomIndex; zoomUsed = millis(); break;
    case A_Follow:
      if (follow) { panAt = me; panTurn = mapTurn(); follow = false; }
      else follow = true;
      break;
    case A_LowPower: lowPowerMode = !lowPowerMode; setBacklight(); saveSettings(); break;
    case A_HeadingUp:
    case A_NorthUp: northUp = a == A_NorthUp; preferences.putBool("bikeNorth", northUp); break;
    case A_Bright: break;  // handled while dragging
    case A_Delete: {
      static const AlertButton buttons[] = {{"Keep it", nullptr}, {"Delete", deleteDetail}};
      showAlert("Delete this ride?", "It will be removed from the card.", buttons, 2);
      break;
    }
  }
}
const Hit *hitAt(int x, int y) {
  for (int i = hitCount - 1; i >= 0; --i) {
    const Hit &h = hits[i];
    if (x >= h.x && x < h.x + h.w && y >= h.y && y < h.y + h.h) return &h;
  }
  return nullptr;
}
void press(int x, int y) {
  pressing = true; dragging = sliding = false;
  downX = lastX = (int16_t)x; downY = lastY = (int16_t)y;
  const Hit *h = hitAt(x, y);
  if (h && h->act == A_Bright) { sliding = true; setBrightness(x); }
}
void track(bool down, int x, int y) {
  if (page != Page::Bike) { pressing = false; return; }
  if (!pressing) return;
  if (down) {
    if (sliding) { setBrightness(x); return; }
    if (!dragging && abs(x - downX) + abs(y - downY) > 10) {
      if (scr == Scr::Ride) {
        if (hitAt(downX, downY)) return;  // a control, not the map
        placeView();
        if (follow) { panAt = me; panTurn = mapTurn(); follow = false; }
      } else if (scrollMax <= 0) return;
      dragging = true;
    }
    if (!dragging) return;
    if (scr == Scr::Ride) {
      placeView();
      panAt = fromScreen(vw.ax - (x - lastX), vw.ay - (y - lastY));
    } else scrollY = constrain((int)scrollY - (y - lastY), 0, (int)scrollMax);
    lastX = (int16_t)x; lastY = (int16_t)y;
    if (millis() - lastDraw >= (lowPowerMode ? 120UL : 50UL)) screenDirty = true;
    return;
  }
  pressing = false;
  screenDirty = true;
  if (sliding) { sliding = false; preferences.putUChar("bright", screenBrightness); return; }
  if (dragging) { dragging = false; return; }
  if (abs(lastX - downX) + abs(lastY - downY) > 10) return;
  if (const Hit *h = hitAt(downX, downY)) { const Hit hit = *h; act(hit.act, hit.arg); }
}
}  // namespace bike
