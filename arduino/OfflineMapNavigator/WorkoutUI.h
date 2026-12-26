// Workout app: choose a workout, set a goal and pace, track it (GPS optional), pause,
// end, see stats, save. Included by OfflineMapNavigator.cpp after MathUI.h.
// Logic lives in WorkoutCore.h. This file draws it, handles touch and keeps files on the SD card:
//   /workouts/history.csv   one line per saved workout (splits included)
//   /workouts/r<id>.csv     the route of a saved workout: lat_e6,lon_e6,alt_m,seconds
//   /workouts/active.csv    route of the workout in progress
//   /workouts/state.txt     the workout in progress, so it survives a restart
//   /workouts/settings.txt  weight, rest timer, auto-pause, GPS default
// Page::Workout is one page; wo::scr says which screen. Buttons register a hit box while drawing,
// so touch and drawing cannot drift apart in portrait or landscape.

#include <time.h>

namespace wo {
namespace WK = Workout;

enum class Scr : uint8_t { Menu, Type, Choose, Muscle, Goal, Pace, Ready, Live, Summary, Settings };
enum class Ov : uint8_t { None, Paused };
enum Act : uint8_t {
  A_Back, A_Settings, A_Start, A_Resume, A_Discard, A_Repeat, A_More, A_Row, A_Continue, A_Skip, A_GoalKind, A_Adj, A_Chip,
  A_PaceOn, A_Gps, A_Auto, A_Rest, A_Go, A_Lap, A_Pause, A_End, A_Save, A_Effort, A_Delete, A_Weight, A_GpsDef, A_Clear,
  A_Shuffle, A_Muscle, A_Dur, A_Trail, A_LowPower
};

struct Record {
  uint32_t id = 0, epoch = 0, movingSec = 0;
  uint8_t type = 0, goalKind = 0, effort = 0, splitCount = 0, muscle = 0;
  bool gps = false, imperial = true;
  float dist = 0, elev = 0, goalValue = 0, targetSpm = 0;
  uint16_t kcal = 0, sets = 0, laps = 0;
  uint16_t splits[WK::kMaxSplits];
};
struct Cfg {
  uint8_t weightKg = 70;
  uint16_t restSec = 90;
  bool autoPause = false, gpsDefault = true;
};

constexpr uint8_t kHist = 60;       // most previous workouts kept in RAM
constexpr uint8_t kHistPage = 5;    // loaded at a time
constexpr uint16_t kIdx = 400;      // line offsets remembered for history.csv (newest 400)
constexpr uint8_t kRoutePts = 200;
constexpr uint8_t kRouteBuf = 24;
constexpr uint8_t kTrailPts = 100;
struct RoutePt { int32_t lat, lon; int16_t alt; uint32_t sec; };

Scr scr = Scr::Type;
Ov ov = Ov::None;
WK::Plan plan;
WK::Session ses;
Cfg cfg;
Record cur;                 // the workout shown on the summary screen
bool curSaved = false;
// Previous workouts. hist[0] is the newest. The file is scanned once for line offsets; records are then
// parsed a few at a time as the user asks for more, so navigating never re-reads the SD card.
Record hist[kHist];
uint8_t histCount = 0;      // records parsed into hist
uint16_t histTotal = 0;     // records in the file (the newest kIdx)
uint32_t histOff[kIdx];     // byte offset of each line, oldest first
bool histReady = false;
bool loaded = false;
int16_t scrollY = 0, scrollMax = 0;
constexpr uint8_t kNoType = 255;
uint8_t typeSel = kNoType;      // the workout chosen in the list, kNoType = none yet
int16_t typeScroll = 0;          // list position, kept while the setup screens are open
uint32_t hideId = 0;             // the workout just saved: listed only when the app is opened again
bool typeRestrict = false;       // opened from a trail: only hike, bike, ski and row are offered
const uint8_t kTrailTypes[4] = {2, 3, 11, 5};
uint8_t chPick = 0, chDur = 1;   // "Choose for me": the pick and its length index
bool viaChoose = false;
uint8_t pane = 0;                // live screen: 0 stats, 1 trail / water view
uint32_t paneDrawn = 0;
int32_t trailLat = 0, trailLon = 0;
bool trailHave = false;
float trailHeading = 0;
int32_t trailPts[kTrailPts][2];
uint8_t trailCount = 0, trailHead = 0;

RoutePt routeBuf[kRouteBuf];
uint8_t routeBufCount = 0;
int32_t routeLat[kRoutePts], routeLon[kRoutePts];
uint16_t routeCount = 0;

struct Hit { int16_t x, y, w, h; uint8_t act; int16_t arg; };
Hit hits[80];
uint8_t hitCount = 0;
uint32_t lastDraw = 0, lastSave = 0;
bool pressing = false, dragging = false, swiping = false, swipeFallback = false;
int16_t x0 = 0, y0 = 0, lastY = 0;

const char *kDir = "/workouts";
const char *kHistory = "/workouts/history.csv";
const char *kActive = "/workouts/active.csv";
const char *kState = "/workouts/state.txt";
const char *kSettings = "/workouts/settings.txt";

uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) { return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3); }
uint16_t typeColor(uint8_t t) {
  static const uint8_t c[WK::kTypeCount + 1][3] = {{255, 149, 0}, {52, 199, 89}, {142, 107, 63}, {0, 122, 255}, {88, 86, 214}, {48, 176, 199}, {50, 173, 230},
                                                  {175, 82, 222}, {255, 59, 48}, {255, 45, 85}, {230, 180, 0}, {80, 190, 240}, {142, 142, 147}, {94, 92, 230}};
  if (t > WK::kTypeCount) t = WK::kTypeCount;
  return rgb(c[t][0], c[t][1], c[t][2]);
}
const char *typeName(uint8_t t) { return t == kNoType ? "" : t == WK::kChoose ? "Choose for me" : WK::typeInfo(t).name; }

// Pace text for a workout type: "5:30 /mi", "14.2 mph" or "2:15 /500m".
void rateText(WK::Metric m, float spm, bool imp, char *out, size_t n) {
  char v[16];
  if (m == WK::Metric::Speed) { WK::fmtSpeed(spm, imp, v, sizeof(v)); snprintf(out, n, "%s %s", v, imp ? "mph" : "km/h"); }
  else if (m == WK::Metric::Split) { WK::fmtSplit(spm, v, sizeof(v)); snprintf(out, n, "%s /500m", v); }
  else { WK::fmtPace(spm, imp, v, sizeof(v)); snprintf(out, n, "%s /%s", v, imp ? "mi" : "km"); }
}
const char *rateLabel(WK::Metric m, bool avg) {
  if (m == WK::Metric::Speed) return avg ? "Avg speed" : "Speed";
  if (m == WK::Metric::Split) return avg ? "Avg split" : "Split";
  return avg ? "Avg pace" : "Pace";
}
bool trailType(uint8_t t) { return t == 0 || t == 2 || t == 3 || t == 5 || t == 11; }  // run, hike, bike, row, ski

// ---- workout icons -------------------------------------------------------------------
// Drawn with lines and circles on a 20 x 20 grid centred on (cx, cy), scaled to s pixels.
struct Pen {
  int cx, cy, s;
  uint16_t c;
  int X(float v) const { return cx + (int)lroundf(v * s / 20.0f); }
  int Y(float v) const { return cy + (int)lroundf(v * s / 20.0f); }
  void line(float x1, float y1, float x2, float y2) const {
    tft.drawLine(X(x1), Y(y1), X(x2), Y(y2), c);
    tft.drawLine(X(x1) + 1, Y(y1), X(x2) + 1, Y(y2), c);
    if (s >= 40) tft.drawLine(X(x1), Y(y1) + 1, X(x2), Y(y2) + 1, c);
  }
  void dot(float x, float y, float r) const { tft.fillCircle(X(x), Y(y), max(1, (int)lroundf(r * s / 20.0f)), c); }
  void ring(float x, float y, float r) const {
    const int rr = max(2, (int)lroundf(r * s / 20.0f));
    tft.drawCircle(X(x), Y(y), rr, c);
    tft.drawCircle(X(x), Y(y), rr - 1, c);
  }
  void box(float x, float y, float w, float h) const { tft.fillRect(X(x), Y(y), max(2, (int)lroundf(w * s / 20.0f)), max(2, (int)lroundf(h * s / 20.0f)), c); }
  void tri(float x1, float y1, float x2, float y2, float x3, float y3) const { tft.fillTriangle(X(x1), Y(y1), X(x2), Y(y2), X(x3), Y(y3), c); }
};
void drawTypeIcon(uint8_t id, int cx, int cy, int s, uint16_t ink) {
  const Pen p{cx, cy, s, ink};
  switch (id) {
    case 0:  // run
      p.dot(3, -7, 2.2f); p.line(2, -4, -1, 2); p.line(1, -3, 6, -1); p.line(1, -3, -4, -2);
      p.line(-1, 2, 4, 4); p.line(4, 4, 3, 9); p.line(-1, 2, -6, 5); p.line(-6, 5, -8, 9); break;
    case 1:  // walk
      p.dot(0, -7, 2.2f); p.line(0, -4, 0, 2); p.line(0, -3, -3, 1); p.line(0, -3, 3, 1); p.line(0, 2, -3, 9); p.line(0, 2, 3, 9); break;
    case 2:  // hike
      p.line(-9, 8, -2, -4); p.line(-2, -4, 2, 2); p.line(2, 2, 5, -1); p.line(5, -1, 9, 8); p.line(-9, 8, 9, 8); p.line(-2, -4, -2, -9); p.tri(-2, -9, 3, -7, -2, -5); break;
    case 3:  // bike
      p.ring(-6, 4, 4); p.ring(6, 4, 4); p.line(-6, 4, -1, -3); p.line(-1, -3, 6, 4); p.line(-1, -3, 3, -3); p.line(-6, 4, 2, 4); p.line(3, -3, 5, -6); break;
    case 4:  // weight lift
      p.line(-6, 0, 6, 0); p.box(-9, -5, 3, 10); p.box(6, -5, 3, 10); p.box(-6, -3, 2, 6); p.box(4, -3, 2, 6); break;
    case 5:  // row
      p.line(-9, 3, 9, 3); p.line(-9, 3, -6, 7); p.line(-6, 7, 6, 7); p.line(6, 7, 9, 3); p.dot(0, -5, 2); p.line(0, -3, 0, 3); p.line(-6, -7, 5, 1); break;
    case 6:  // swim
      p.dot(5, -4, 2); p.line(5, -2, -3, 0); p.line(-3, 0, -6, -4);
      for (int r = 0; r < 2; ++r) { const float y = 5 + r * 4; p.line(-9, y, -6, y - 2); p.line(-6, y - 2, -3, y); p.line(-3, y, 0, y - 2); p.line(0, y - 2, 3, y); p.line(3, y, 6, y - 2); p.line(6, y - 2, 9, y); }
      break;
    case 7:  // elliptical
      p.ring(0, 4, 5); p.line(0, 4, -3, -8); p.line(-3, -8, -7, -8); p.line(4, 4, 5, -6); p.line(5, -6, 8, -6); p.dot(0, 4, 1.5f); break;
    case 8:  // HIIT
      p.tri(3, -9, -4, 1, 1, 1); p.tri(-1, -1, 5, -1, -3, 9); break;
    case 9:  // yoga
      p.dot(0, -7, 2.2f); p.line(0, -4, 0, 2); p.line(0, -3, -5, 0); p.line(0, -3, 5, 0); p.line(-8, 6, 8, 6); p.line(-8, 6, 0, 2); p.line(8, 6, 0, 2); break;
    case 10:  // stretching
      p.dot(0, -8, 2.2f); p.line(0, -5, 0, 2); p.line(0, -4, -6, -8); p.line(0, -4, 6, -8); p.line(0, 2, -5, 9); p.line(0, 2, 5, 9); break;
    case 11:  // ski
      p.dot(-1, -7, 2); p.line(-1, -5, 1, 2); p.line(0, -4, 5, -1); p.line(5, -1, 6, 7); p.line(-7, 8, 8, 6); p.line(1, 2, -3, 6); break;
    case 13:  // choose for me: a die
      p.line(-7, -7, 7, -7); p.line(7, -7, 7, 7); p.line(7, 7, -7, 7); p.line(-7, 7, -7, -7);
      p.dot(-3, -3, 1.2f); p.dot(3, -3, 1.2f); p.dot(0, 0, 1.2f); p.dot(-3, 3, 1.2f); p.dot(3, 3, 1.2f); break;
    default:  // other
      p.dot(-6, 0, 2); p.dot(0, 0, 2); p.dot(6, 0, 2); break;
  }
}
void typeTile(int x, int y, int size, uint8_t id) {
  tft.fillRoundRect(x, y, size, size, max(6, size / 5), typeColor(id));
  drawTypeIcon(id, x + size / 2, y + size / 2, size - size / 4, 0xFFFF);
}
uint16_t onAccent() { return theme == 2 ? C_TEXT : 0xFFFF; }
int W_() { return screenWidth(); }
int H_() { return screenHeight(); }
bool imperial() { return imperialUnits; }
const char *distUnit(bool imp) { return imp ? "mi" : "km"; }
const char *speedUnit(bool imp) { return imp ? "mph" : "km/h"; }

// ---- drawing helpers ----------------------------------------------------------------
void addHit(int x, int y, int w, int h, Act a, int arg = 0) {
  if (hitCount < 80) hits[hitCount++] = Hit{(int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h, (uint8_t)a, (int16_t)arg};
}
int fontHeight(uint8_t f) { return f == 6 ? 48 : f == 4 ? 26 : f == 1 ? 8 : 16; }
void button(int x, int y, int w, int h, const char *label, Act a, int arg = 0, uint16_t fill = 0, uint16_t ink = 0, uint8_t font = 2) {
  if (!fill) fill = C_CARD;
  if (!ink) ink = C_TEXT;
  cardBox(x, y, w, h, fill);
  tft.setTextColor(ink, fill);
  if (tft.textWidth(label, font) > w - 8) font = font > 2 ? 2 : 1;
  tft.drawCentreString(label, x + w / 2, y + (h - fontHeight(font)) / 2, font);
  addHit(x, y, w, h, a, arg);
}
void header(const char *title, const char *back = "Back", bool clear = true) {
  if (clear) tft.fillScreen(C_BG);
  if (back[0]) { backButton(back); addHit(0, 0, 100, 48, A_Back); }
  headerTitle(title);
}
constexpr int kFoot = 30, kFootH = 46;  // the main button stays this far above the Home bar
void footerPrimary(const char *label, Act a, uint16_t fill = 0) {
  if (!fill) fill = C_GOOD;
  button(12, H_() - kFoot - kFootH, W_() - 24, kFootH, label, a, 0, fill, fill == C_NEUTRAL ? C_MUTED : inkOn(fill), 2);
}
// Continue with a white Skip of the same size: above it in portrait, beside it in landscape.
void footerWithSkip(const char *label, const char *skip, Act a) {
  if (isPortrait()) {
    footerPrimary(label, a);
    button(12, H_() - kFoot - 2 * kFootH - 14, W_() - 24, kFootH, skip, A_Skip);
    return;
  }
  const int w = (W_() - 38) / 2, y = H_() - kFoot - kFootH;
  button(12, y, w, kFootH, skip, A_Skip);
  button(26 + w, y, w, kFootH, label, a, 0, C_GOOD, inkOn(C_GOOD));
}
// After drawing a scrolling list, clamp the hit boxes added since `from` to the visible band [top, bottom).
void clipHits(uint8_t from, int top, int bottom) {
  uint8_t keep = from;
  for (uint8_t i = from; i < hitCount; ++i) {
    Hit h = hits[i];
    const int y1 = max((int)h.y, top), y2 = min((int)h.y + h.h, bottom);
    if (y2 <= y1) continue;
    h.y = (int16_t)y1; h.h = (int16_t)(y2 - y1);
    hits[keep++] = h;
  }
  hitCount = keep;
}
void segmented(int y, const char *const *labels, uint8_t n, uint8_t sel, Act a, bool disabled[] = nullptr) {
  const int w = (W_() - 24) / n;
  for (uint8_t i = 0; i < n; ++i) {
    const bool off = disabled && disabled[i];
    button(12 + i * w, y, w - 4, 36, labels[i], a, i, i == sel ? C_BLUE : C_CARD, i == sel ? onAccent() : (off ? C_MUTED : C_TEXT));
  }
}
// Goal and pace screens: the value on top with its buttons below, or side by side in landscape.
struct Area { int x, w, y; };
Area valueArea(int y) { return isPortrait() ? Area{12, W_() - 24, y} : Area{12, W_() / 2 - 18, y}; }
Area adjustArea(int y) { return isPortrait() ? Area{12, W_() - 24, y + 82} : Area{W_() / 2 + 6, W_() / 2 - 18, y}; }
void bigValue(int y, const char *value, const char *unit) {
  const Area a = valueArea(y);
  tft.setTextColor(C_TEXT, C_BG);
  tft.drawCentreString(value, a.x + a.w / 2, a.y, 6);
  tft.setTextColor(C_MUTED, C_BG);
  tft.drawCentreString(unit, a.x + a.w / 2, a.y + 54, 2);
}
void adjustRow(const Area &r, const char *l0, int a0, const char *l1, int a1, const char *l2, int a2, const char *l3, int a3) {
  const char *l[4] = {l0, l1, l2, l3};
  const int d[4] = {a0, a1, a2, a3};
  const int w = r.w / 4;
  for (int i = 0; i < 4; ++i) button(r.x + i * w, r.y, w - 6, 44, l[i], A_Adj, d[i], C_CARD, C_BLUE);
}
void infoRow(int y, const char *label, const char *value) {
  cardBox(12, y, W_() - 24, 36, C_CARD);
  tft.setTextColor(C_MUTED, C_CARD);
  tft.drawString(label, 22, y + 10, 2);
  tft.setTextColor(C_TEXT, C_CARD);
  tft.drawRightString(value, W_() - 22, y + 10, 2);
}
void toggle(int y, const char *label, bool on, Act a) {
  toggleRow(y, label, on);
  addHit(10, y, W_() - 20, listRowHeight() - 4, a);
}
void whenText(uint32_t epoch, char *out, size_t n) {
  if (!epoch) { snprintf(out, n, "No clock"); return; }
  time_t t = (time_t)epoch + (time_t)utcOffsetMinutes * 60;
  struct tm tm;
  gmtime_r(&t, &tm);
  strftime(out, n, clock24Hour ? "%b %d  %H:%M" : "%b %d  %I:%M %p", &tm);
}

// ---- SD storage ------------------------------------------------------------------------
bool ensureDir() {
  static bool made = false;  // looking for the folder takes about 20 ms, so do it once
  if (sdReady && !made) made = SD.exists(kDir) || SD.mkdir(kDir);
  return sdReady && made;
}
void routePath(uint32_t id, char *out, size_t n) { snprintf(out, n, "/workouts/r%lu.csv", (unsigned long)id); }

void saveCfg() {
  if (!ensureDir()) return;
  File f = SD.open(kSettings, FILE_WRITE);
  if (!f) return;
  f.printf("%u %u %u %u\n", cfg.weightKg, cfg.restSec, cfg.autoPause, cfg.gpsDefault);
  f.close();
}
void loadCfg() {
  if (!sdReady) return;
  File f = SD.open(kSettings, FILE_READ);
  if (!f) return;
  char line[48] = {0};
  f.readBytesUntil('\n', line, sizeof(line) - 1);
  f.close();
  unsigned w, r, a, g;
  if (sscanf(line, "%u %u %u %u", &w, &r, &a, &g) == 4 && w >= 30 && w <= 250 && r >= 15 && r <= 600) {
    cfg.weightKg = (uint8_t)w; cfg.restSec = (uint16_t)r; cfg.autoPause = a; cfg.gpsDefault = g;
  }
}

void recordLine(const Record &r, char *out, size_t n) {
  int len = snprintf(out, n, "%lu,%u,%lu,%lu,%.1f,%.0f,%u,%u,%u,%u,%.1f,%.6f,%u,%u,%u,%u,", (unsigned long)r.id, r.type, (unsigned long)r.epoch,
                     (unsigned long)r.movingSec, r.dist, r.elev, r.kcal, r.sets, r.laps, r.goalKind, r.goalValue, r.targetSpm, r.gps, r.imperial, r.effort, r.muscle);
  for (uint8_t i = 0; i < r.splitCount && len > 0 && (size_t)len + 8 < n; ++i) len += snprintf(out + len, n - len, "%s%u", i ? ";" : "", r.splits[i]);
  if (len > 0 && (size_t)len + 2 < n) { out[len] = '\n'; out[len + 1] = 0; }
}
bool parseRecord(const char *line, Record &r) {
  unsigned long id, ep, mv;
  unsigned ty, kc, st, lp, gk, gp, im, ef, mu;
  float d, el, gv, ts;
  int used = 0;
  if (sscanf(line, "%lu,%u,%lu,%lu,%f,%f,%u,%u,%u,%u,%f,%f,%u,%u,%u,%u,%n", &id, &ty, &ep, &mv, &d, &el, &kc, &st, &lp, &gk, &gv, &ts, &gp, &im, &ef, &mu, &used) < 16 || !used) return false;
  if (ty >= WK::kTypeCount || mu > 6) return false;
  r.id = id; r.type = ty; r.epoch = ep; r.movingSec = mv; r.dist = d; r.elev = el; r.kcal = kc; r.sets = st; r.laps = lp;
  r.goalKind = gk; r.goalValue = gv; r.targetSpm = ts; r.gps = gp; r.imperial = im; r.effort = ef; r.muscle = mu; r.splitCount = 0;
  for (const char *p = line + used; *p && *p != '\n' && *p != '\r' && r.splitCount < WK::kMaxSplits;) {
    r.splits[r.splitCount++] = (uint16_t)strtoul(p, nullptr, 10);
    p = strchr(p, ';');
    if (!p) break;
    ++p;
  }
  return true;
}
// Parses up to `count` more records, newest first, into hist. One file open, seeking by remembered offset.
void loadMore(uint8_t count) {
  if (!sdReady || !histTotal) return;
  File f = SD.open(kHistory, FILE_READ);
  if (!f) return;
  static char line[560];
  while (count && histCount < kHist && histCount < histTotal) {
    const uint16_t idx = histTotal - 1 - histCount;
    if (!f.seek(histOff[idx])) break;
    const size_t n = f.readBytesUntil('\n', line, sizeof(line) - 1);
    line[n] = 0;
    if (parseRecord(line, hist[histCount])) { ++histCount; --count; }
    else {  // damaged line: forget it
      memmove(&histOff[idx], &histOff[idx + 1], sizeof(uint32_t) * (histTotal - idx - 1));
      --histTotal;
    }
  }
  f.close();
}
// Scans history.csv once for line offsets (the newest kIdx lines), then loads the first page.
void loadHistory(uint8_t pages = 1) {
  histCount = 0; histTotal = 0; histReady = true;
  if (!sdReady) return;
  File f = SD.open(kHistory, FILE_READ);
  if (!f) return;
  static char line[560];
  while (f.available()) {
    const uint32_t off = f.position();
    const size_t n = f.readBytesUntil('\n', line, sizeof(line) - 1);
    if (n < 12) continue;
    if (histTotal == kIdx) { memmove(&histOff[0], &histOff[1], sizeof(uint32_t) * (kIdx - 1)); --histTotal; }
    histOff[histTotal++] = off;
  }
  f.close();
  loadMore(kHistPage * pages);
}
void ensureHistory() { if (!histReady) loadHistory(); }
// Offset the next appended line will start at.
uint32_t historySize() {
  File f = SD.open(kHistory, FILE_READ);
  if (!f) return 0;
  const uint32_t n = f.size();
  f.close();
  return n;
}
bool appendHistory(const Record &r) {
  if (!ensureDir()) return false;
  static char line[560];
  recordLine(r, line, sizeof(line));
  File f = SD.open(kHistory, FILE_APPEND);
  if (!f) return false;
  const bool ok = f.print(line) == strlen(line);
  f.close();
  return ok;
}
// Returns `id`, or one past the highest saved id when it is taken. Deleting removes every line and the route with
// that id, so two workouts must never share one. Reads the whole file: most workouts are not in `hist`.
uint32_t unusedId(uint32_t id) {
  File f = SD.open(kHistory, FILE_READ);
  if (!f) return id;
  static char line[560];
  bool taken = false;
  uint32_t top = id;
  while (f.available()) {
    line[f.readBytesUntil('\n', line, sizeof(line) - 1)] = 0;
    const uint32_t used = strtoul(line, nullptr, 10);
    if (used == id) taken = true;
    if (used > top) top = used;
  }
  f.close();
  return taken ? top + 1 : id;
}
bool removeFromHistory(uint32_t id) {
  if (!sdReady) return false;
  File in = SD.open(kHistory, FILE_READ);
  if (!in) return false;
  const char *tmp = "/workouts/history.tmp";
  File out = SD.open(tmp, FILE_WRITE);
  if (!out) { in.close(); return false; }
  static char line[560];
  bool ok = true;
  while (in.available()) {
    const size_t n = in.readBytesUntil('\n', line, sizeof(line) - 2);
    line[n] = 0;
    Record r;
    if (!parseRecord(line, r) || r.id == id) continue;
    line[n] = '\n'; line[n + 1] = 0;
    if (out.print(line) != n + 1) ok = false;
  }
  in.close(); out.close();
  if (!ok) { SD.remove(tmp); return false; }
  SD.remove(kHistory);
  ok = SD.rename(tmp, kHistory);
  char p[40];
  routePath(id, p, sizeof(p));
  SD.remove(p);
  return ok;
}

bool saveWanted = false;  // a forced save (pause, end) is waiting for the one before it
// Moves the waiting route points into the card writer's job. Saving runs in the background (CardWriter.h).
void takeRoute() {
  cardwriter::job.appendPath = kActive;
  for (uint8_t i = 0; i < routeBufCount; ++i)
    cardwriter::addPoint(routeBuf[i].lat, routeBuf[i].lon, routeBuf[i].alt, routeBuf[i].sec);
  routeBufCount = 0;
}
void flushRoute() {
  if (cardwriter::busy()) return;  // the points stay in the buffer for the next call
  if (!routeBufCount || !ensureDir()) { routeBufCount = 0; return; }
  takeRoute();
  cardwriter::start();
}
// Reads up to kRoutePts evenly spaced points of a route file into routeLat/routeLon.
void loadRoute(const char *path) {
  routeCount = 0;
  if (!sdReady) return;
  File f = SD.open(path, FILE_READ);
  if (!f) return;
  uint32_t total = 0;
  char line[64];
  while (f.available()) { f.readBytesUntil('\n', line, sizeof(line) - 1); ++total; }
  f.close();
  if (total < 2) return;
  uint32_t stride = (total + kRoutePts - 1) / kRoutePts;
  if (stride < 1) stride = 1;
  f = SD.open(path, FILE_READ);
  if (!f) return;
  uint32_t i = 0;
  long lat = 0, lon = 0;
  while (f.available() && routeCount < kRoutePts) {
    const size_t n = f.readBytesUntil('\n', line, sizeof(line) - 1);
    line[n] = 0;
    if (sscanf(line, "%ld,%ld", &lat, &lon) != 2) continue;
    if (i++ % stride == 0 || !f.available()) { routeLat[routeCount] = (int32_t)lat; routeLon[routeCount] = (int32_t)lon; ++routeCount; }
  }
  f.close();
}

void saveState(bool force = false) {
  if (!ses.active() || !sdReady) return;
  if (force) saveWanted = true;
  if (cardwriter::busy() || (!saveWanted && millis() - lastSave < 10000UL)) return;
  saveWanted = false;
  lastSave = millis();
  if (!ensureDir()) return;
  const uint32_t now = millis();
  int n = snprintf(cardwriter::job.write, sizeof(cardwriter::job.write), "%u,%u,%.1f,%u,%.6f,%u,%u,%u,%u,%u,%lu,%.1f,%.1f,%u,%u,%.2f,%.1f,%u,%.2f,%u,%u,%u,%u,", ses.plan.type, (unsigned)ses.plan.goal.kind, ses.plan.goal.value, ses.plan.paceOn, ses.plan.spm,
           ses.plan.gps, ses.plan.imperial, ses.plan.restSec, (ses.plan.autoPause ? 1u : 0u) | (ses.plan.lowPower ? 2u : 0u), ses.plan.weightKg > 0 ? (unsigned)ses.plan.weightKg : 70, (unsigned long)ses.elapsedMs(now),
           ses.dist, ses.elev, ses.sets, ses.laps, ses.lastLapSec, ses.lastLapDist, ses.splitCount, ses.lastSplitSec, ses.halfSaid, ses.goalDone, ses.plan.muscle, ses.plan.trail);
  const int cap = sizeof(cardwriter::job.write);
  for (uint8_t i = 0; i < ses.splitCount && n < cap; ++i) n += snprintf(cardwriter::job.write + n, cap - n, "%s%u", i ? ";" : "", ses.splitSec[i]);
  if (n < cap) n += snprintf(cardwriter::job.write + n, cap - n, "\n");
  cardwriter::job.writePath = kState;
  cardwriter::job.writeLen = n < cap ? n : 0;  // never write a cut-off state
  takeRoute();
  cardwriter::start();
}
bool loadState() {
  if (!sdReady) return false;
  cardwriter::wait();
  File f = SD.open(kState, FILE_READ);
  if (!f) return false;
  static char line[560];
  const size_t n = f.readBytesUntil('\n', line, sizeof(line) - 1);
  line[n] = 0;
  f.close();
  unsigned ty, gk, po, gp, im, rs, ap, wt, sets, laps, sc, hs, gd, mu, tr;
  unsigned long ms;
  float gv, spm, dist, elev, lls, lld, lss;
  int used = 0;
  if (sscanf(line, "%u,%u,%f,%u,%f,%u,%u,%u,%u,%u,%lu,%f,%f,%u,%u,%f,%f,%u,%f,%u,%u,%u,%u,%n", &ty, &gk, &gv, &po, &spm, &gp, &im, &rs, &ap, &wt, &ms, &dist, &elev, &sets, &laps, &lls, &lld, &sc, &lss, &hs, &gd, &mu, &tr, &used) < 23 ||
      ty >= WK::kTypeCount || gk > 2 || mu > 6) return false;
  WK::Plan p;
  p.type = ty; p.goal.kind = (WK::GoalKind)gk; p.goal.value = gv; p.paceOn = po; p.spm = spm; p.gps = gp; p.imperial = im; p.restSec = rs; p.autoPause = ap & 1; p.lowPower = ap & 2; p.weightKg = wt;
  p.muscle = mu; p.trail = tr;
  ses.begin(p);
  ses.movingMs = ms; ses.dist = dist; ses.elev = elev; ses.sets = sets; ses.laps = laps; ses.lastLapSec = lls; ses.lastLapDist = lld; ses.lastSplitSec = lss;
  ses.halfSaid = hs; ses.goalDone = gd; ses.splitCount = 0;
  for (const char *q = line + used; *q && ses.splitCount < WK::kMaxSplits && ses.splitCount < sc;) {
    ses.splitSec[ses.splitCount++] = (uint16_t)strtoul(q, nullptr, 10);
    q = strchr(q, ';');
    if (!q) break;
    ++q;
  }
  ses.state = WK::Session::State::Paused;
  return true;
}
void clearActiveFiles() {
  cardwriter::wait();
  saveWanted = false;
  routeBufCount = 0;
  if (!sdReady) return;
  SD.remove(kState);
  SD.remove(kActive);
}

// ---- workflow -----------------------------------------------------------------------
Record makeRecord() {
  Record r;
  r.id = gpsNavigation.utcEpoch();
  if (!r.id) r.id = 1000000UL + histTotal + 1;  // no clock: a counter (made unique when saved)
  r.epoch = gpsNavigation.utcEpoch();
  r.type = ses.plan.type;
  r.movingSec = ses.movingMs / 1000;
  r.dist = ses.dist; r.elev = ses.elev;
  r.kcal = ses.calories(millis());
  r.sets = ses.sets; r.laps = ses.laps;
  r.goalKind = (uint8_t)ses.plan.goal.kind; r.goalValue = ses.plan.goal.value;
  r.targetSpm = ses.plan.paceOn ? ses.plan.spm : 0;
  r.gps = ses.plan.gps; r.imperial = ses.plan.imperial; r.effort = 0; r.muscle = ses.plan.muscle;
  r.splitCount = ses.splitCount;
  memcpy(r.splits, ses.splitSec, sizeof(uint16_t) * ses.splitCount);
  return r;
}
void newPlan(uint8_t type) {
  plan = WK::Plan();
  plan.type = type;
  const WK::Type &t = WK::typeInfo(type);
  plan.spm = t.defaultSpm;
  plan.gps = t.gps && cfg.gpsDefault;
  plan.imperial = imperial();
  plan.restSec = cfg.restSec;
  plan.autoPause = cfg.autoPause && t.gps;
  plan.weightKg = cfg.weightKg;
  if (trails::followLine.n && trails::activityOfType(type) >= 0 && t.gps) plan.trail = true;
}
void freeRouteImage();
void go(Scr s) {
  if (scr == Scr::Type) typeScroll = scrollY;
  if (s != Scr::Summary) freeRouteImage();
  scr = s; scrollY = 0; ov = Ov::None; screenDirty = true;
}
void goMenu() { ensureHistory(); go(Scr::Menu); }
// Opening the app goes straight to the workout list; history is only read when the menu is opened.
// Bike has its own app. Returns true when it took over.
bool openBike(uint8_t type, bool onTrail) {
  if (!bike::kAvailable || type != bike::kWorkoutType) return false;
  if (onTrail) bike::openOnTrail(); else bike::open();
  return true;
}
void open() {
  if (bike::riding()) { bike::open(); return; }
  if (!loaded) { loadCfg(); loaded = true; }
  if (!ses.active()) loadState();  // a workout interrupted by a restart
  page = Page::Workout;
  hideId = 0;
  if (ses.state == WK::Session::State::Ended && !curSaved) { go(Scr::Summary); return; }  // ended, not yet saved
  if (ses.active()) { go(Scr::Live); ov = ses.state == WK::Session::State::Paused ? Ov::Paused : Ov::None; }
  else { typeSel = kNoType; viaChoose = false; typeRestrict = false; trails::clearFollow(); go(Scr::Type); }
}
bool busy() { return ses.active(); }  // a workout other than Bike is running or paused
// From the Trails app: the trail is already chosen (trails::followLine); pick the workout and the goal.
void openForTrail(uint8_t activity) {
  if (bike::riding()) { bike::open(); return; }
  if (!loaded) { loadCfg(); loaded = true; }
  if (!ses.active()) loadState();
  page = Page::Workout;
  if (ses.active()) { go(Scr::Live); ov = ses.state == WK::Session::State::Paused ? Ov::Paused : Ov::None; return; }
  typeRestrict = true; viaChoose = false;
  typeSel = trails::workoutType(activity);
  go(Scr::Type);
}
void beginSession() {
  ses.begin(plan);
  cardwriter::wait();
  if (sdReady) { ensureDir(); SD.remove(kActive); }
  routeBufCount = 0;
  trailCount = trailHead = 0; trailHave = false; pane = 0;
  ses.resume(millis());
  saveState(true);
  go(Scr::Live);
}
void finishSession() {
  ses.end(millis());
  cardwriter::wait();
  flushRoute();
  cardwriter::wait();  // the summary reads the route file next
  cur = makeRecord();
  curSaved = false;
  loadRoute(kActive);
  go(Scr::Summary);
}
void discardSession() {
  ses = WK::Session();
  clearActiveFiles();
  routeCount = 0;
  typeSel = kNoType; viaChoose = false;
  go(Scr::Type);
}
void saveWorkout() {
  if (!sdReady) { showNotice("Insert an SD card to save"); return; }
  ensureHistory();
  cur.id = unusedId(cur.id);
  char p[40];
  routePath(cur.id, p, sizeof(p));
  if (cur.gps && SD.exists(kActive)) { SD.remove(p); SD.rename(kActive, p); }
  const uint32_t off = historySize();
  if (!appendHistory(cur)) { showNotice("Could not save to SD"); return; }
  // Add it to the in-memory list instead of re-reading the file.
  if (histTotal == kIdx) { memmove(&histOff[0], &histOff[1], sizeof(uint32_t) * (kIdx - 1)); --histTotal; }
  histOff[histTotal++] = off;
  const uint8_t keep = histCount < kHist ? histCount : kHist - 1;
  memmove(&hist[1], &hist[0], sizeof(Record) * keep);
  hist[0] = cur;
  histCount = keep + 1;
  hideId = cur.id;
  ses = WK::Session();
  clearActiveFiles();
  routeCount = 0;
  showNotice("Workout saved");
  typeSel = kNoType;
  go(Scr::Menu);
}
void startFrom(const Record &r) {
  newPlan(r.type);
  plan.muscle = r.muscle;
  plan.goal.kind = (WK::GoalKind)r.goalKind; plan.goal.value = r.goalValue;
  plan.paceOn = r.targetSpm > 0; if (plan.paceOn) plan.spm = r.targetSpm;
  plan.gps = r.gps && WK::typeInfo(r.type).gps;
}

// Called from the main loop for every accepted GPS point.
void onFix(uint32_t now, int32_t latE6, int32_t lonE6, float alt) {
  if (ses.state != WK::Session::State::Running || !ses.plan.gps) return;
  ses.addPoint(now, latE6, lonE6, alt);
  // Recent breadcrumbs and heading for the trail view (heading follows the direction of travel).
  trailLat = latE6; trailLon = lonE6; trailHave = true;
  if (!trailCount) { trailPts[trailHead][0] = latE6; trailPts[trailHead][1] = lonE6; trailHead = (trailHead + 1) % kTrailPts; trailCount = 1; }
  else {
    const uint8_t last = (trailHead + kTrailPts - 1) % kTrailPts;
    if (WK::stepMeters(trailPts[last][0], trailPts[last][1], latE6, lonE6) >= 4.0f) {
      const float k = cosf(latE6 * 1e-6f * 0.017453293f);
      const float dir = atan2f((lonE6 - trailPts[last][1]) * k, (float)(latE6 - trailPts[last][0])) * 57.29578f;
      float d = fmodf(dir - trailHeading + 540.0f, 360.0f) - 180.0f;
      trailHeading = trailCount < 2 ? dir : trailHeading + d * 0.6f;
      trailHeading = fmodf(trailHeading + 360.0f, 360.0f);
      trailPts[trailHead][0] = latE6; trailPts[trailHead][1] = lonE6;
      trailHead = (trailHead + 1) % kTrailPts;
      if (trailCount < kTrailPts) ++trailCount;
    }
  }
  if (routeBufCount == kRouteBuf) {  // a very slow save: keep every second point, so the route gets coarser but has no gap
    for (uint8_t i = 0; i < kRouteBuf / 2; ++i) routeBuf[i] = routeBuf[2 * i + 1];
    routeBufCount = kRouteBuf / 2;
  }
  routeBuf[routeBufCount++] = RoutePt{latE6, lonE6, (int16_t)(isfinite(alt) ? alt : 0), ses.elapsedMs(now) / 1000};
  if (routeBufCount >= 6) flushRoute();  // early, so the buffer has room while a save runs
}

// Called every loop pass. Cheap when no workout is active.
// Power saving: with Low power mode chosen in the workout setup, the CPU runs at 80 MHz (the lowest speed that
// keeps Wi-Fi, SD and the display working) until the workout ends. Drawing then takes about three times as
// long, so it is off unless chosen. The speed changes once at the start and once at the end.
void applyPower(bool slow) {
  static uint32_t normalMhz = 0;
  if (!normalMhz) normalMhz = getCpuFrequencyMhz();
  if (workoutLowPower != slow) { workoutLowPower = slow; screenDirty = true; }
  const uint32_t want = slow ? 80 : normalMhz;
  if (getCpuFrequencyMhz() == want) return;
  setCpuFrequencyMhz(want);
  Serial.printf("[POWER] processor %lu MHz\n", (unsigned long)getCpuFrequencyMhz());
}
void poll(uint32_t now) {
  applyPower(ses.active() && ses.plan.lowPower);
  if (!ses.active()) return;
  const bool running = ses.state == WK::Session::State::Running;
  if (running) {
    if (ses.plan.autoPause && ses.plan.gps && gpsHasFix && ses.elapsedMs(now) > 15000 && now - ses.lastMoveAt > 8000) {
      ses.pause(now, true);
      showNotice("Auto-paused. Move to resume");
      saveState(true);
      screenDirty = true;
    }
    const uint8_t splits = ses.updateSplits(now);
    if (splits) {
      char t[16], msg[40];
      WK::fmtTime(ses.splitSec[ses.splitCount - 1], t, sizeof(t));
      snprintf(msg, sizeof(msg), "%s %u  %s", ses.plan.imperial ? "Mile" : "KM", ses.splitCount, t);
      showNotice(msg);
    }
    const float p = ses.progress(now);
    if (p >= 0.5f && !ses.halfSaid) { ses.halfSaid = true; showNotice("Halfway there"); }
    if (p >= 1.0f && !ses.goalDone) { ses.goalDone = true; showNotice("Goal reached! Keep going or end"); }
    if (ses.plan.type == 4 && !ses.restOver && ses.restLeft(now) == 0) { ses.restOver = true; showNotice("Rest over, next set"); }
  } else if (ses.autoPaused && gpsHasFix && freshGpsSpeedKmph() >= 4.0f) {
    ses.resume(now);
    ov = Ov::None;
    showNotice("Resumed");
    screenDirty = true;
  }
  // The trail view redraws the map, so it refreshes less often than the stats.
  const uint32_t every = pane == 1 ? (lowPowerActive() ? 3000UL : 1500UL) : (lowPowerActive() ? 1000UL : 500UL);
  if (page == Page::Workout && scr == Scr::Live && running && !swiping && now - lastDraw >= every) { lastDraw = now; screenDirty = true; }
  saveState();
}

// ---- screens ---------------------------------------------------------------------------
void tile(int x, int y, int w, int h, const char *label, const char *value) { drivingMetric(x, y, w, h, label, value); }

// The workout menu (reached with Cancel from the list): settings, repeat last, then previous workouts
// five at a time with a More button. Everything shown comes from RAM; the SD card is only read when More is tapped.
void historyValue(const Record &h, char *v, size_t n) {
  char dd[16], tt[16];
  WK::fmtTime(h.movingSec, tt, sizeof(tt));
  if (h.gps && h.dist > 0) { WK::fmtDist(h.dist, h.imperial, dd, sizeof(dd)); snprintf(v, n, "%s %s", dd, distUnit(h.imperial)); }
  else if (h.sets) snprintf(v, n, "%u sets", h.sets);
  else snprintf(v, n, "%s", tt);
}
void drawMenu() {
  const int W = W_(), H = H_();
  const int top = 50, bottom = H - kFoot - kFootH - 8, cardH = 44, rowH = 52;
  tft.fillScreen(C_BG);
  const uint8_t hitFrom = hitCount;
  int y = top - scrollY;
  auto visible = [&](int h) { return y + h > top - 4 && y < bottom + 4; };
  if (visible(cardH)) {
    cardBox(12, y, W - 24, cardH, C_CARD);
    tft.setTextColor(C_TEXT, C_CARD);
    tft.drawString("Settings", 24, y + 14, 2);
    meshui::chevronRight(W - 30, y + cardH / 2, C_MUTED);
    addHit(12, y, W - 24, cardH, A_Settings);
  }
  y += cardH + 8;
  if (histCount) {
    if (visible(cardH)) {
      char line[56], d[16];
      const Record &l = hist[0];
      WK::fmtDist(l.dist, l.imperial, d, sizeof(d));
      if (l.gps && l.dist > 0) snprintf(line, sizeof(line), "Repeat last: %s  %s %s", typeName(l.type), d, distUnit(l.imperial));
      else snprintf(line, sizeof(line), "Repeat last: %s", typeName(l.type));
      cardBox(12, y, W - 24, cardH, C_CARD);
      typeTile(18, y + 5, 34, l.type);
      tft.setTextColor(C_BLUE, C_CARD);
      drawFittedText(line, 62, y + 14, W - 90, 2);
      addHit(12, y, W - 24, cardH, A_Repeat);
    }
    y += cardH + 8;
  }
  uint8_t hidden = 0;  // the workout just finished is not a previous one yet
  for (uint8_t i = 0; i < histCount; ++i) if (hideId && hist[i].id == hideId) hidden = 1;
  const uint16_t listed = histTotal - hidden;
  if (visible(24)) {
    tft.setTextColor(C_MUTED, C_BG);
    tft.drawString(listed || hidden ? "Previous workouts" : "No workouts yet", 14, y + 2, 2);
    if (listed) {
      char c[16];
      snprintf(c, sizeof(c), "%u saved", listed);
      tft.drawRightString(c, W - 14, y + 5, 1);
    }
  }
  y += 26;
  if (!listed && visible(40)) {
    tft.setTextColor(C_MUTED, C_BG);
    drawFittedText(hidden ? "The workout you just did is listed next time." : sdReady ? "Tap New workout to record one." : "No SD card: workouts cannot be saved.", 14, y + 2, W - 28, 2);
    y += 40;
  }
  for (uint8_t i = 0; i < histCount; ++i) {
    if (hidden && hist[i].id == hideId) continue;
    if (!visible(rowH)) { y += rowH; continue; }
    const Record &h = hist[i];
    char when[28], v[32], tt[16], name[40];
    whenText(h.epoch, when, sizeof(when));
    WK::fmtTime(h.movingSec, tt, sizeof(tt));
    historyValue(h, v, sizeof(v));
    if (h.muscle) snprintf(name, sizeof(name), "%s - %s", typeName(h.type), WK::muscleName(h.muscle));
    else snprintf(name, sizeof(name), "%s", typeName(h.type));
    cardBox(12, y + 2, W - 24, rowH - 6, C_CARD);
    typeTile(18, y + 7, 36, h.type);
    tft.setTextColor(C_TEXT, C_CARD);
    drawFittedText(name, 62, y + 7, W - 150, 2);
    tft.setTextColor(C_MUTED, C_CARD);
    tft.drawString(when, 62, y + 27, 1);
    tft.setTextColor(C_TEXT, C_CARD);
    tft.drawRightString(v, W - 22, y + 8, 2);
    tft.setTextColor(C_MUTED, C_CARD);
    tft.drawRightString(tt, W - 22, y + 27, 1);
    addHit(12, y + 2, W - 24, rowH - 6, A_Row, i);
    y += rowH;
  }
  if (histCount < histTotal && histCount < kHist) {
    if (visible(44)) {
      button(12, y + 2, W - 24, 40, "Show older workouts", A_More, 0, C_CARD, C_BLUE);
    }
    y += 48;
  }
  scrollMax = max(0, y + scrollY + 4 - bottom);
  scrollY = constrain((int)scrollY, 0, (int)scrollMax);
  tft.fillRect(0, 0, W, top - 2, C_BG);
  tft.fillRect(0, bottom, W, H - bottom, C_BG);
  clipHits(hitFrom, top, bottom);
  header("Workout", appReturn == Page::Home ? "Home" : "Back", false);
  footerPrimary("New workout", A_Start);
  if (!sdReady && histTotal) {
    tft.setTextColor(C_ALERT, C_BG);
    tft.drawCentreString("No SD card", W / 2, bottom - 12, 1);
  }
}

// Marks workouts that can record a route: a map pin with GPS written under it.
void drawGpsMark(int cx, int cy) {
  tft.fillCircle(cx, cy - 11, 7, C_BLUE);
  tft.fillTriangle(cx - 6, cy - 8, cx + 6, cy - 8, cx, cy + 2, C_BLUE);
  tft.fillCircle(cx, cy - 11, 3, C_CARD);
  tft.setTextColor(C_MUTED, C_CARD);
  tft.drawCentreString("GPS", cx, cy + 6, 1);
}

void drawType() {
  const int rowH = 54, top = 50, n = typeRestrict ? 4 : WK::kTypeCount + 1;
  const int listBottom = H_() - kFoot - kFootH - 8;
  scrollMax = max(0, n * rowH - (listBottom - top));
  scrollY = constrain((int)scrollY, 0, (int)scrollMax);
  tft.fillScreen(C_BG);
  const uint8_t hitFrom = hitCount;
  for (uint8_t row = 0; row < n; ++row) {
    const uint8_t i = typeRestrict ? kTrailTypes[row] : row;
    const int y = top + row * rowH - scrollY;
    if (y + rowH < top || y > listBottom) continue;
    const bool choose = i == WK::kChoose;
    if (i == typeSel) { cardBox(12, y + 2, W_() - 24, rowH - 6, C_BLUE); tft.fillRoundRect(14, y + 4, W_() - 28, rowH - 10, 8, C_CARD); }
    else cardBox(12, y + 2, W_() - 24, rowH - 6, C_CARD);
    typeTile(20, y + 6, 40, i);
    tft.setTextColor(C_TEXT, C_CARD);
    tft.drawString(typeName(i), 70, y + 8, 2);
    tft.setTextColor(C_MUTED, C_CARD);
    drawFittedText(choose ? "No equipment, you pick the time" : WK::typeInfo(i).sub, 70, y + 28, W_() - 150, 1);
    if (!choose && WK::typeInfo(i).gps) drawGpsMark(W_() - 68, y + rowH / 2 - 1);
    if (i == typeSel) { tft.fillCircle(W_() - 32, y + rowH / 2 - 1, 11, C_BLUE); meshui::checkMark(W_() - 32, y + rowH / 2 - 1, onAccent()); }
    addHit(12, y + 2, W_() - 24, rowH - 6, A_Row, i);
  }
  tft.fillRect(0, 0, W_(), top - 2, C_BG);
  tft.fillRect(0, listBottom, W_(), H_() - listBottom, C_BG);
  clipHits(hitFrom, top, listBottom);
  char title[40];
  if (typeRestrict && trails::followLine.n) snprintf(title, sizeof(title), "On %s", trails::followLine.name);
  else snprintf(title, sizeof(title), "Choose a workout");
  header(title, typeRestrict ? "Back" : "Cancel", false);
  footerPrimary("Continue", A_Continue, typeSel == kNoType ? C_NEUTRAL : C_GOOD);
}

// "Choose for me": a random workout that needs no equipment, plus how long and (for paced ones) what pace.
void drawChoose() {
  const int W = W_(), top = 50, bottom = H_() - kFoot - kFootH - 8;
  tft.fillScreen(C_BG);
  const uint8_t hitFrom = hitCount;
  const WK::Type &t = WK::typeInfo(chPick);
  int y = top - scrollY;
  cardBox(12, y, W - 24, 64, C_CARD);
  typeTile(20, y + 10, 44, chPick);
  tft.setTextColor(C_TEXT, C_CARD);
  drawFittedText(t.name, 74, y + 8, W - 74 - 108, 4);
  tft.setTextColor(C_MUTED, C_CARD);
  drawFittedText(t.sub, 74, y + 38, W - 74 - 108, 1);
  button(W - 102, y + 12, 84, 40, "Shuffle", A_Shuffle, 0, C_CARD, C_BLUE);
  y += 72;
  tft.setTextColor(C_MUTED, C_BG);
  tft.drawString("How long?", 14, y, 2);
  y += 22;
  static const uint8_t mins[5] = {5, 15, 30, 45, 60};
  const int cw = (W - 24) / 5;
  for (int i = 0; i < 5; ++i) {
    char l[8];
    snprintf(l, sizeof(l), "%um", mins[i]);
    button(12 + i * cw, y, cw - 4, 36, l, A_Dur, i, i == chDur ? C_BLUE : C_CARD, i == chDur ? onAccent() : C_TEXT);
  }
  y += 46;
  if (t.metric != WK::Metric::None) {
    static const char *labels[2] = {"Target pace", "No pacing"};
    segmented(y, labels, 2, plan.paceOn ? 0 : 1, A_PaceOn);
    y += 44;
    if (plan.paceOn) {
      char v[24];
      rateText(t.metric, plan.spm, plan.imperial, v, sizeof(v));
      tft.setTextColor(C_TEXT, C_BG);
      tft.drawCentreString(v, W / 2, y, 4);
      y += 34;
      if (t.metric == WK::Metric::Speed) adjustRow(Area{12, W - 24, y}, "-1", -10, "-0.1", -1, "+0.1", 1, "+1", 10);
      else adjustRow(Area{12, W - 24, y}, "-30s", -30, "-5s", -5, "+5s", 5, "+30s", 30);
      y += 48;
    }
  }
  scrollMax = max(0, y + scrollY + 4 - bottom);
  scrollY = constrain((int)scrollY, 0, (int)scrollMax);
  tft.fillRect(0, 0, W, top - 2, C_BG);
  tft.fillRect(0, bottom, W, H_() - bottom, C_BG);
  clipHits(hitFrom, top, bottom);
  header("Choose for me", "Back", false);
  footerPrimary("Continue", A_Continue);
}

void drawMuscle() {
  header("Muscle Group");
  const int W = W_();
  tft.setTextColor(C_MUTED, C_BG);
  tft.drawString("What are you training today?", 14, 54, 2);
  const int cols = isPortrait() ? 2 : 3, cw = (W - 24 - 6 * (cols - 1)) / cols;
  for (int m = 1; m <= 6; ++m) {
    const int c = (m - 1) % cols, r = (m - 1) / cols;
    const bool on = plan.muscle == m;
    button(12 + c * (cw + 6), 84 + r * 64, cw, 56, WK::muscleName(m), A_Muscle, m, on ? C_BLUE : C_CARD, on ? onAccent() : C_TEXT, 4);
  }
  footerWithSkip("Continue", "Skip", A_Continue);
}

void drawGoal() {
  header("Set a Goal");
  const WK::Type &t = WK::typeInfo(plan.type);
  if (t.gps) {
    static const char *labels[3] = {"Distance", "Time", "No Goal"};
    segmented(52, labels, 3, (uint8_t)(plan.goal.kind == WK::GoalKind::Distance ? 0 : plan.goal.kind == WK::GoalKind::Time ? 1 : 2), A_GoalKind);
  } else {  // no distance is covered, so the goal is a time or nothing
    const int w = (W_() - 24) / 2;
    const bool timeOn = plan.goal.kind == WK::GoalKind::Time;
    button(12, 52, w - 4, 36, "Time", A_GoalKind, 1, timeOn ? C_BLUE : C_CARD, timeOn ? onAccent() : C_TEXT);
    button(12 + w, 52, w - 4, 36, "No Goal", A_GoalKind, 2, !timeOn ? C_BLUE : C_CARD, !timeOn ? onAccent() : C_TEXT);
  }
  const int y = 106;
  const bool imp = plan.imperial;
  if (plan.goal.kind == WK::GoalKind::Distance) {
    char v[16];
    WK::fmtDist(plan.goal.value, imp, v, sizeof(v));
    bigValue(y, v, imp ? "miles" : "kilometers");
    adjustRow(adjustArea(y), "-1", -100, "-0.1", -10, "+0.1", 10, "+1", 100);
    static const float pi[6] = {1, 2, 3.107f, 6.214f, 13.109f, 26.219f}, pm[6] = {1, 3, 5, 10, 21.1f, 42.2f};
    static const char *cl[6] = {"1", "2", "5K", "10K", "Half", "Full"}, *cm[6] = {"1", "3", "5K", "10K", "Half", "Full"};
    const Area chips = adjustArea(y);
    const int cw = chips.w / 6;
    for (int i = 0; i < 6; ++i) {
      const float u = (imp ? pi : pm)[i];
      const bool on = fabsf(plan.goal.value / WK::unitMeters(imp) - u) < 0.01f;
      button(chips.x + i * cw, chips.y + 52, cw - 4, 34, (imp ? cl : cm)[i], A_Chip, i, on ? C_BLUE : C_CARD, on ? onAccent() : C_TEXT);
    }
  } else if (plan.goal.kind == WK::GoalKind::Time) {
    char v[16];
    WK::fmtTime((uint32_t)plan.goal.value, v, sizeof(v));
    bigValue(y, v, "hours : minutes : seconds");
    adjustRow(adjustArea(y), "-10m", -10, "-1m", -1, "+1m", 1, "+10m", 10);
    static const uint8_t mins[6] = {10, 20, 30, 45, 60, 90};
    const Area chips = adjustArea(y);
    const int cw = chips.w / 6;
    for (int i = 0; i < 6; ++i) {
      char l[8];
      snprintf(l, sizeof(l), "%um", mins[i]);
      const bool on = (int)plan.goal.value == mins[i] * 60;
      button(chips.x + i * cw, chips.y + 52, cw - 4, 34, l, A_Chip, i, on ? C_BLUE : C_CARD, on ? onAccent() : C_TEXT);
    }
  } else {
    tft.setTextColor(C_MUTED, C_BG);
    drawFittedText("Just go. The timer, pace help and stats still work, with no target.", 24, y + 20, W_() - 48, 2);
  }
  footerWithSkip("Continue", "Skip", A_Continue);
}

void drawPace() {
  header("Pacing");
  const WK::Type &t = WK::typeInfo(plan.type);
  static const char *labels[2] = {"Target pace", "No pacing"};
  segmented(52, labels, 2, plan.paceOn ? 0 : 1, A_PaceOn);
  const int y = 106;
  const bool imp = plan.imperial;
  if (plan.paceOn) {
    char v[16], hint[56];
    if (t.metric == WK::Metric::Speed) {
      WK::fmtSpeed(plan.spm, imp, v, sizeof(v));
      bigValue(y, v, speedUnit(imp));
      adjustRow(adjustArea(y), "-1", -10, "-0.1", -1, "+0.1", 1, "+1", 10);
    } else if (t.metric == WK::Metric::Split) {
      WK::fmtSplit(plan.spm, v, sizeof(v));
      bigValue(y, v, "per 500 m");
      adjustRow(adjustArea(y), "-5s", -5, "-1s", -1, "+1s", 1, "+5s", 5);
    } else {
      WK::fmtPace(plan.spm, imp, v, sizeof(v));
      char u[12];
      snprintf(u, sizeof(u), "per %s", distUnit(imp));
      bigValue(y, v, u);
      adjustRow(adjustArea(y), "-30s", -30, "-5s", -5, "+5s", 5, "+30s", 30);
    }
    if (plan.goal.kind == WK::GoalKind::Distance) {
      char tm[16];
      WK::fmtTime((uint32_t)(plan.goal.value * plan.spm + 0.5f), tm, sizeof(tm));
      snprintf(hint, sizeof(hint), "At this pace you finish in %s", tm);
    } else if (plan.goal.kind == WK::GoalKind::Time) {
      char d[16];
      WK::fmtDist(plan.goal.value / plan.spm, imp, d, sizeof(d));
      snprintf(hint, sizeof(hint), "At this pace you cover %s %s", d, distUnit(imp));
    } else snprintf(hint, sizeof(hint), "You are told if you are ahead or behind");
    tft.setTextColor(C_MUTED, C_BG);
    tft.drawCentreString(hint, W_() / 2, y + (isPortrait() ? 140 : 84), 2);
    if (t.metric == WK::Metric::Split) {  // the usual rowing benchmarks at this split
      char a[16], b[16], line[48];
      WK::fmtTime((uint32_t)(plan.spm * 2000.0f + 0.5f), a, sizeof(a));
      WK::fmtTime((uint32_t)(plan.spm * 5000.0f + 0.5f), b, sizeof(b));
      snprintf(line, sizeof(line), "2000 m in %s, 5000 m in %s", a, b);
      if (isPortrait()) tft.drawCentreString(line, W_() / 2, y + 164, 2);
    }
  } else {
    tft.setTextColor(C_MUTED, C_BG);
    drawFittedText(t.metric == WK::Metric::Split ? "Go by feel. Your 500 m split still shows while you row."
                                                 : "Go by feel. Live pace and average pace still show while you move.", 24, y + 20, W_() - 48, 2);
  }
  footerWithSkip("Continue", "Skip", A_Continue);
}

void drawReady() {
  const int top = 50, bottom = H_() - kFoot - kFootH - 8;
  tft.fillScreen(C_BG);
  const uint8_t hitFrom = hitCount;
  const WK::Type &t = WK::typeInfo(plan.type);
  const bool imp = plan.imperial;
  const int rowH = listRowHeight();
  int y = top + 2 - scrollY;
  char v[40], d[16];
  if (t.gps && trailType(plan.type)) {  // first, so it is always in view
    toggle(y, plan.type == 5 ? "Water view (swipe to switch)" : "Trail view (swipe to switch)", plan.trail, A_Trail);
    y += rowH;
  }
  infoRow(y, "Workout", t.name); y += 40;
  if (trails::followLine.n && trails::activityOfType(plan.type) >= 0) { infoRow(y, "Trail", trails::followLine.name); y += 40; }
  if (plan.type == 4 && plan.muscle) { infoRow(y, "Muscle group", WK::muscleName(plan.muscle)); y += 40; }
  if (plan.goal.kind == WK::GoalKind::Distance) { WK::fmtDist(plan.goal.value, imp, d, sizeof(d)); snprintf(v, sizeof(v), "%s %s", d, distUnit(imp)); }
  else if (plan.goal.kind == WK::GoalKind::Time) WK::fmtLong((uint32_t)plan.goal.value, v, sizeof(v));
  else snprintf(v, sizeof(v), "None");
  infoRow(y, "Goal", v); y += 40;
  if (t.metric != WK::Metric::None) {
    if (!plan.paceOn) snprintf(v, sizeof(v), "None");
    else rateText(t.metric, plan.spm, imp, v, sizeof(v));
    infoRow(y, t.metric == WK::Metric::Speed ? "Speed" : t.metric == WK::Metric::Split ? "Split" : "Pace", v); y += 40;
  }
  y += 4;
  if (t.gps) {
    toggle(y, plan.goal.kind == WK::GoalKind::Distance ? "Record GPS (needed for goal)" : "Record route with GPS", plan.gps, A_Gps);
    y += rowH;
    if (plan.gps && !gpsHasFix) {
      tft.setTextColor(C_MUTED, C_BG);
      tft.drawString("Waiting for GPS. You can start now.", 22, y - 2, 2);
      y += 24;
    }
    toggle(y, "Auto-pause when stopped", plan.autoPause, A_Auto); y += rowH;
    if (t.metric == WK::Metric::Split && !plan.gps && plan.paceOn) {
      tft.setTextColor(C_MUTED, C_BG);
      drawFittedText("No GPS: distance is estimated from your target split.", 22, y + 4, W_() - 44, 1);
      y += 30;
    }
  } else if (t.kind == WK::Kind::Strength) {
    char r[32];
    snprintf(r, sizeof(r), "Rest between sets: %u s", plan.restSec);
    button(10, y, W_() - 20, rowH - 4, r, A_Rest);
    y += rowH;
  } else {
    tft.setTextColor(C_MUTED, C_BG);
    drawFittedText("No GPS for this workout. Time, laps and calories are recorded.", 22, y + 4, W_() - 44, 2);
    y += 40;
  }
  toggle(y, "Low power mode (slower screen)", plan.lowPower, A_LowPower); y += rowH;
  scrollMax = max(0, y + scrollY + 4 - bottom);
  scrollY = constrain((int)scrollY, 0, (int)scrollMax);
  tft.fillRect(0, 0, W_(), top - 2, C_BG);
  tft.fillRect(0, bottom, W_(), H_() - bottom, C_BG);
  clipHits(hitFrom, top, bottom);
  header("Tracking", "Back", false);
  footerPrimary("Start workout", A_Go);
}

void liveTiles(int x, int y, int w, int h, bool landscape) {
  const uint32_t now = millis();
  const WK::Type &t = WK::typeInfo(ses.plan.type);
  const bool imp = ses.plan.imperial;
  char a[24], c[40];
  if (ses.plan.type == 4) {  // strength
    const int cw = (w - 12) / 3;
    snprintf(c, sizeof(c), "%u", ses.sets);
    tile(x, y, cw, h, "Sets", c);
    const uint32_t left = ses.restLeft(now);
    if (left) WK::fmtTime(left, c, sizeof(c)); else snprintf(c, sizeof(c), ses.sets ? "Go" : "--");
    tile(x + cw + 6, y, cw, h, "Rest", c);
    snprintf(c, sizeof(c), "%u", ses.calories(now));
    tile(x + 2 * (cw + 6), y, cw, h, "Calories", c);
    return;
  }
  const int cw = (w - 6) / 2;
  if (!ses.plan.gps) {
    if (t.metric == WK::Metric::Split && ses.plan.paceOn) {  // erg: no GPS, so estimate from the target split
      WK::fmtDist(ses.elapsedSec(now) / ses.plan.spm, imp, a, sizeof(a), 2);
      snprintf(c, sizeof(c), "%s %s", a, distUnit(imp));
      tile(x, y, cw, h, "Est. distance", c);
      rateText(t.metric, ses.plan.spm, imp, c, sizeof(c));
      tile(x + cw + 6, y, cw, h, "Target split", c);
      snprintf(c, sizeof(c), "%u kcal", ses.calories(now));
      tile(x, y + h + 6, cw, h, "Calories", c);
      snprintf(c, sizeof(c), "%u", ses.laps);
      tile(x + cw + 6, y + h + 6, cw, h, "Laps", c);
      return;
    }
    snprintf(c, sizeof(c), "%u kcal", ses.calories(now));
    tile(x, y, cw, h, "Calories", c);
    snprintf(c, sizeof(c), "%u", ses.laps);
    tile(x + cw + 6, y, cw, h, "Laps", c);
    return;
  }
  WK::fmtDist(ses.dist, imp, a, sizeof(a));
  snprintf(c, sizeof(c), "%s %s", a, distUnit(imp));
  tile(x, y, cw, h, "Distance", c);
  rateText(t.metric, ses.currentSpm(now), imp, c, sizeof(c));
  tile(x + cw + 6, y, cw, h, rateLabel(t.metric, false), c);
  rateText(t.metric, ses.avgSpm(now), imp, c, sizeof(c));
  tile(x, y + h + 6, cw, h, rateLabel(t.metric, true), c);
  snprintf(c, sizeof(c), "+%.0f %s", imp ? ses.elev * 3.28084f : ses.elev, imp ? "ft" : "m");
  tile(x + cw + 6, y + h + 6, cw, h, "Elevation", c);
  (void)landscape;
}

void paceBanner(char *out, size_t n, uint16_t &color) {
  const uint32_t now = millis();
  color = C_MUTED;
  const WK::Metric m = WK::typeInfo(ses.plan.type).metric;
  const bool imp = ses.plan.imperial;
  if (ses.state == WK::Session::State::Paused) { snprintf(out, n, ses.autoPaused ? "Auto-paused" : "Workout paused"); return; }
  if (ses.goalDone) { color = C_GOOD; snprintf(out, n, "Goal reached. Keep going or end."); return; }
  if (ses.plan.paceOn && (ses.plan.gps || m == WK::Metric::Split)) {
    char tg[24];
    rateText(m, ses.plan.spm, imp, tg, sizeof(tg));
    if (!ses.plan.gps || ses.dist < 100 || ses.elapsedSec(now) < 45) { snprintf(out, n, "Target %s", tg); return; }
    const float ahead = ses.aheadSec(now);
    if (fabsf(ahead) <= 5) { color = C_GOOD; snprintf(out, n, "On pace  target %s", tg); }
    else if (ahead > 0) { color = C_GOOD; snprintf(out, n, "%.0fs ahead of pace", ahead); }
    else { color = C_ALERT; snprintf(out, n, "%.0fs behind pace  %s", -ahead, m == WK::Metric::Pace ? "speed up" : "pick it up"); }
    return;
  }
  if (ses.plan.gps) { snprintf(out, n, ses.dist < 20 ? "Start moving to record" : "Tracking route"); return; }
  if (ses.plan.type == 4) { if (ses.sets) snprintf(out, n, "%u set%s done", ses.sets, ses.sets == 1 ? "" : "s"); else snprintf(out, n, "Tap Add Set after each set"); return; }
  snprintf(out, n, "Workout running");
}

void sheetBox(int &x, int &y, int &w, int &h) {
  w = W_() - 16; x = 8; h = isPortrait() ? 300 : H_() - 56; y = H_() - h - 10;
  tft.fillRoundRect(x - 1, y - 1, w + 2, h + 2, 13, C_MUTED);
  tft.fillRoundRect(x, y, w, h, 12, C_BG);
}
// ---- trail / water view ----------------------------------------------------------------
// A small heading-up map around the athlete: the streets (or trails, or water when rowing) from the
// offline map pack, the breadcrumb trail behind them, and the name of the street or water they are on.
int liveFoot() { return isPortrait() ? 24 : 16; }
int paneBottom() { return H_() - liveFoot() - 56 - 6; }  // the live pane ends where the control buttons begin
bool trailOn() { return ses.plan.gps && ses.plan.trail && trailType(ses.plan.type); }

struct TrailLabel { int16_t x, y, w; char text[24]; };
struct TrailCtx {
  float ux, uy, sinH, cosH, mpp, mx, my;
  int32_t clat, clon;
  int w, h;
  uint8_t zoom;
  bool water;
  uint16_t fill;
  float roadD; char roadName[48]; FeatureType roadKind;
  float waterD; char waterName[48];
  TrailLabel labels[6];
  uint8_t labelCount;
};
TrailCtx tc;

void tproj(const GeoPoint &p, float &x, float &y) {
  const float dx = (p.lonE6 - tc.clon) * tc.mx, dy = (p.latE6 - tc.clat) * tc.my;  // metres east / north
  x = tc.ux + (dx * tc.cosH - dy * tc.sinH) / tc.mpp;
  y = tc.uy - (dx * tc.sinH + dy * tc.cosH) / tc.mpp;
}
float segDistPx(float ax, float ay, float bx, float by) {  // distance from the athlete to a segment, in pixels
  const float px = tc.ux - ax, py = tc.uy - ay, dx = bx - ax, dy = by - ay;
  const float l2 = dx * dx + dy * dy;
  float t = l2 > 0 ? (px * dx + py * dy) / l2 : 0;
  t = t < 0 ? 0 : (t > 1 ? 1 : t);
  const float ex = px - t * dx, ey = py - t * dy;
  return sqrtf(ex * ex + ey * ey);
}
int clampPx(float v) { return (int)constrain(v, -16000.0f, 16000.0f); }
void thickLine(float x0, float y0, float x1, float y1, int w, uint16_t c) {
  if ((x0 < -40 && x1 < -40) || (y0 < -40 && y1 < -40) || (x0 > tc.w + 40 && x1 > tc.w + 40) || (y0 > tc.h + 40 && y1 > tc.h + 40)) return;
  tft.drawLine(clampPx(x0), clampPx(y0), clampPx(x1), clampPx(y1), c);
  if (w <= 1) return;
  const float dx = x1 - x0, dy = y1 - y0, len = sqrtf(dx * dx + dy * dy);
  if (len < 0.5f) return;
  const float px = -dy / len, py = dx / len;
  for (int k = 1; k <= w / 2; ++k) {
    tft.drawLine(clampPx(x0 + px * k), clampPx(y0 + py * k), clampPx(x1 + px * k), clampPx(y1 + py * k), c);
    tft.drawLine(clampPx(x0 - px * k), clampPx(y0 - py * k), clampPx(x1 - px * k), clampPx(y1 - py * k), c);
  }
}
void trailSpan(int16_t x, int16_t y, int16_t length, void *) { tft.drawFastHLine(x, y, length, tc.fill); }
void queueTrailLabel(const char *name, float fx, float fy) {
  if (!name[0] || tc.labelCount >= 6) return;
  const int x = (int)fx + 4, y = (int)fy - 5;
  if (x < 6 || x > tc.w - 70 || y < 50 || y > tc.h - 58) return;
  const int w = tft.textWidth(name, 1);
  if (x + w > tc.w - 6) return;
  for (uint8_t i = 0; i < tc.labelCount; ++i) {
    const TrailLabel &l = tc.labels[i];
    if (abs(y - l.y) < 12 && x < l.x + l.w + 6 && x + w + 6 > l.x) return;
    if (!strcmp(l.text, name)) return;
  }
  TrailLabel &l = tc.labels[tc.labelCount++];
  l.x = x; l.y = y; l.w = w;
  snprintf(l.text, sizeof(l.text), "%s", name);
}
bool trailVisit(FeatureType type, uint8_t minZoom, const char *name, const GeoPoint *pts, uint16_t n, const FeatureGeometry &g, void *) {
  if (!n || tc.zoom < minZoom) return true;
  const bool isWater = type == FeatureType::Water, isRiver = type == FeatureType::River;
  const bool road = type == FeatureType::RoadMajor || type == FeatureType::RoadMinor || type == FeatureType::Trail;
  if (g.kind == GeometryKind::Polygon && (isWater || (type == FeatureType::Park && !tc.water))) {
    if (g.flags & FeatureStart) {
      const GeoPoint corner[4] = {{g.maxLatE6, g.minLonE6}, {g.maxLatE6, g.maxLonE6}, {g.minLatE6, g.minLonE6}, {g.minLatE6, g.maxLonE6}};
      float lo_x = 1e9f, lo_y = 1e9f, hi_x = -1e9f, hi_y = -1e9f;
      for (const GeoPoint &c : corner) {
        float x, y;
        tproj(c, x, y);
        lo_x = min(lo_x, x); hi_x = max(hi_x, x); lo_y = min(lo_y, y); hi_y = max(hi_y, y);
      }
      polygonFill.begin(tc.w, tc.h, (int16_t)clampPx(lo_x), (int16_t)clampPx(lo_y), (int16_t)clampPx(hi_x), (int16_t)clampPx(hi_y));
      tc.fill = isWater ? C_WATER : C_PARK;
    }
    float px = 0, py = 0;
    for (uint16_t i = 0; i < n; ++i) {
      float x, y;
      tproj(pts[i], x, y);
      if (i) {
        polygonFill.addEdge(px, py, x, y);
        if (isWater && name[0]) {
          const float d = segDistPx(px, py, x, y) * tc.mpp;
          if (d < tc.waterD) { tc.waterD = d; snprintf(tc.waterName, sizeof(tc.waterName), "%s", name); }
        }
      }
      px = x; py = y;
    }
    if (g.flags & FeatureEnd) polygonFill.finish(trailSpan, nullptr);
    BackgroundService::run();
    return true;
  }
  if (g.kind != GeometryKind::Line || !(road || isRiver)) return true;
  const uint16_t color = type == FeatureType::RoadMajor ? C_MAJOR_ROAD : type == FeatureType::RoadMinor ? C_ROAD : type == FeatureType::Trail ? C_TRAIL : C_RIVER;
  const int width = tc.water && road ? 1 : type == FeatureType::RoadMajor ? 5 : type == FeatureType::RoadMinor ? 3 : type == FeatureType::Trail ? 2 : 4;
  float px = 0, py = 0, best = 1e9f;
  for (uint16_t i = 0; i < n; ++i) {
    float x, y;
    tproj(pts[i], x, y);
    if (i) {
      thickLine(px, py, x, y, width, color);
      best = min(best, segDistPx(px, py, x, y));
    }
    px = x; py = y;
  }
  const float d = best * tc.mpp;
  if (road && d < tc.roadD) { tc.roadD = d; tc.roadKind = type; snprintf(tc.roadName, sizeof(tc.roadName), "%s", name); }
  if (isRiver && name[0] && d < tc.waterD) { tc.waterD = d; snprintf(tc.waterName, sizeof(tc.waterName), "%s", name); }
  if (name[0] && (isRiver || type == FeatureType::RoadMajor || type == FeatureType::RoadMinor)) queueTrailLabel(name, px, py);
  BackgroundService::run();
  return true;
}

void drawTrailPane() {
  const int W = W_(), ph = paneBottom();
  const bool water = ses.plan.type == 5;
  const uint32_t now = millis();
  const WK::Type &t = WK::typeInfo(ses.plan.type);
  const bool imp = ses.plan.imperial;
  if (!trailHave || !gpsHasFix) {
    tft.setTextColor(C_TEXT, C_LAND);
    tft.drawCentreString("Waiting for GPS...", W / 2, ph / 2 - 20, 4);
    tft.setTextColor(C_MUTED, C_LAND);
    tft.drawCentreString(water ? "Water view appears once you have a fix" : "Trail view appears once you have a fix", W / 2, ph / 2 + 14, 2);
    return;
  }
  memset(&tc, 0, sizeof(tc));
  tc.w = W; tc.h = ph; tc.water = water;
  tc.ux = W / 2.0f; tc.uy = ph * 0.64f;
  tc.mpp = t.metric == WK::Metric::Pace ? 1.4f : water ? 2.5f : 3.0f;  // metres per pixel
  tc.zoom = tc.mpp <= 1.5f ? 6 : tc.mpp <= 3.0f ? 5 : 4;
  tc.clat = trailLat; tc.clon = trailLon;
  tc.my = 1e-6f * 111132.0f;                                          // metres per E6 degree of latitude
  tc.mx = 1e-6f * 111320.0f * cosf(trailLat * 1e-6f * 0.017453293f);
  const float th = trailHeading * 0.017453293f;
  tc.sinH = sinf(th); tc.cosH = cosf(th);
  tc.roadD = tc.waterD = 1e9f;
  tc.roadKind = FeatureType::RoadMinor;
  // Map from the offline pack. The visit area is larger than the pane so rotation leaves no gaps.
  bool haveMap = false;
  if (sdReady) {
    MapView mv{{trailLat, trailLon}, tc.mpp};
    LayerSettings L;
    L.contours = false; L.streetNames = true; L.trails = true; L.riverNames = true; L.water = true; L.countyLines = false;
    L.mountains = false; L.summits = false; L.parks = !water; L.railways = false; L.buildings = false; L.hazards = false;
    const uint16_t span = (uint16_t)(max(W, ph) * 1.45f);
    MapStore::frameDeadline = millis() + 300;
    haveMap = maps.visitVisible(mv, L, trailVisit, nullptr, span, span, tc.zoom, mapQuality, false);
    MapStore::frameDeadline = 0;
  }
  tft.setTextColor(C_TEXT);
  for (uint8_t i = 0; i < tc.labelCount; ++i) tft.drawString(tc.labels[i].text, tc.labels[i].x, tc.labels[i].y, 1);
  // The trail being followed (from the Trails app): a white casing under a green line, start and end dots.
  if (trails::followLine.n >= 2 && !water) {
    float fx = 0, fy = 0;
    for (int pass = 0; pass < 2; ++pass)
      for (uint16_t i = 0; i < trails::followLine.n; ++i) {
        float x, y;
        tproj(trails::followLine.pts[i], x, y);
        if (i) thickLine(fx, fy, x, y, pass == 0 ? 8 : 5, pass == 0 ? 0xFFFF : C_GOOD);
        fx = x; fy = y;
      }
    float sx, sy, ex, ey;
    tproj(trails::followLine.pts[0], sx, sy);
    tproj(trails::followLine.pts[trails::followLine.n - 1], ex, ey);
    if (sx > 0 && sx < W && sy > 50 && sy < ph) { tft.fillCircle((int)sx, (int)sy, 8, 0xFFFF); tft.fillCircle((int)sx, (int)sy, 5, C_GOOD); }
    if (ex > 0 && ex < W && ey > 50 && ey < ph) { tft.fillCircle((int)ex, (int)ey, 8, 0xFFFF); tft.fillCircle((int)ex, (int)ey, 5, C_ALERT); }
  }
  // The trail behind the athlete.
  float px = 0, py = 0;
  for (uint8_t i = 0; i < trailCount; ++i) {
    const uint8_t idx = (trailHead + kTrailPts - trailCount + i) % kTrailPts;
    float x, y;
    tproj(GeoPoint{trailPts[idx][0], trailPts[idx][1]}, x, y);
    if (i) thickLine(px, py, x, y, 4, C_BLUE);
    px = x; py = y;
  }
  if (trailCount) thickLine(px, py, tc.ux, tc.uy, 4, C_BLUE);
  const int ux = (int)tc.ux, uy = (int)tc.uy;
  tft.fillCircle(ux, uy, 10, 0xFFFF);
  tft.fillCircle(ux, uy, 7, C_BLUE);
  tft.fillTriangle(ux, uy - 20, ux - 7, uy - 8, ux + 7, uy - 8, C_BLUE);
  // Street / trail / water name, top left like a navigation app.
  const char *kind = water ? "WATER" : tc.roadKind == FeatureType::Trail ? "TRAIL" : "STREET";
  const char *label;
  if (water) label = tc.waterD < 1500 && tc.waterName[0] ? tc.waterName : "Open water";
  else if (tc.roadD < 40 && tc.roadName[0]) label = tc.roadName;
  else if (tc.roadD < 40) label = tc.roadKind == FeatureType::Trail ? "Trail" : "Unnamed road";
  else label = haveMap ? "Off road" : "No map data here";
  const int cardW = constrain(tft.textWidth(label, 2) + 24, 120, W - 80);
  cardBox(8, 8, cardW, 42, C_CARD);
  tft.setTextColor(C_MUTED, C_CARD);
  tft.drawString(kind, 18, 13, 1);
  tft.setTextColor(C_TEXT, C_CARD);
  drawFittedText(label, 18, 26, cardW - 20, 2);
  // Compass: the letter sits toward north.
  const int cx = W - 30, cy = 30;
  tft.fillCircle(cx, cy, 20, C_CARD);
  tft.drawCircle(cx, cy, 20, C_MUTED);
  tft.setTextColor(C_ALERT, C_CARD);
  tft.drawCentreString("N", cx + (int)lroundf(-tc.sinH * 11), cy + (int)lroundf(-tc.cosH * 11) - 4, 1);
  // Scale bar and a short stats strip.
  static const float metric[] = {20, 50, 100, 200, 500, 1000, 2000}, feet[] = {15.24f, 30.48f, 60.96f, 152.4f, 304.8f};
  float meters = imp ? feet[0] : metric[0];
  if (imp) { for (float c : feet) if (c / tc.mpp <= 90) meters = c; }
  else for (float c : metric) if (c / tc.mpp <= 90) meters = c;
  const int barY = ph - 46, barW = (int)(meters / tc.mpp);
  tft.drawFastHLine(12, barY, barW, C_TEXT);
  tft.drawFastVLine(12, barY - 4, 5, C_TEXT);
  tft.drawFastVLine(12 + barW, barY - 4, 5, C_TEXT);
  char sc[16];
  if (imp) { const float ft = meters * 3.28084f; snprintf(sc, sizeof(sc), "%.0f ft", ft); }
  else if (meters >= 1000) snprintf(sc, sizeof(sc), "%.0f km", meters / 1000.0f);
  else snprintf(sc, sizeof(sc), "%.0f m", meters);
  tft.setTextColor(C_TEXT);
  tft.drawString(sc, 16 + barW, barY - 8, 1);
  char a[16], b[24], c[24];
  WK::fmtTime(ses.elapsedMs(now) / 1000, a, sizeof(a));
  WK::fmtDist(ses.dist, imp, b, sizeof(b));
  snprintf(c, sizeof(c), "%s %s", b, distUnit(imp));
  char r[24];
  rateText(t.metric, ses.currentSpm(now), imp, r, sizeof(r));
  cardBox(8, ph - 34, W - 16, 30, C_CARD);
  tft.setTextColor(C_TEXT, C_CARD);
  tft.drawCentreString(a, W / 6 + 4, ph - 27, 2);
  tft.drawCentreString(c, W / 2, ph - 27, 2);
  tft.drawCentreString(r, W * 5 / 6 - 4, ph - 27, 2);
}

// ---- live screen -------------------------------------------------------------------------
void setPaneClip(bool on) {
  const int off = tft.contentOffset();
  if (!on) { tft.setContentOffset(off); return; }  // restores the full content clip
#if CONFIG_BOARD_PROFILE == 1
  tft.setClipRect(0, off, W_(), paneBottom());
#else
  tft.setViewport(0, off, W_(), paneBottom(), false);
#endif
}

void drawStatsPane() {
  const bool portrait = isPortrait();
  const int W = W_();
  const uint32_t now = millis();
  const WK::Type &t = WK::typeInfo(ses.plan.type);
  typeTile(12, 6, 34, ses.plan.type);
  tft.setTextColor(C_TEXT, C_BG);
  char title[40];
  if (ses.plan.muscle) snprintf(title, sizeof(title), "%s - %s", t.name, WK::muscleName(ses.plan.muscle));
  else snprintf(title, sizeof(title), "%s", t.name);
  drawFittedText(title, 54, 10, ses.plan.gps && !gpsHasFix ? W - 54 - 110 : W - 66, 4);
  if (ses.plan.gps && !gpsHasFix) {
    const char *g = "No GPS yet";
    tft.fillCircle(W - 14 - tft.textWidth(g, 2) - 12, 24, 5, C_ALERT);
    tft.setTextColor(C_MUTED, C_BG);
    tft.drawRightString(g, W - 14, 16, 2);
  }
  char banner[48];
  uint16_t bc;
  paceBanner(banner, sizeof(banner), bc);
  const int leftW = portrait ? W : W / 2;
  cardBox(12, 46, leftW - 24, 30, C_CARD);
  tft.setTextColor(bc == C_MUTED ? C_TEXT : bc, C_CARD);
  tft.drawCentreString(banner, leftW / 2, 53, 2);
  char tm[16];
  WK::fmtTime(ses.elapsedMs(now) / 1000, tm, sizeof(tm));
  tft.setTextColor(ses.state == WK::Session::State::Paused ? C_MUTED : C_TEXT, C_BG);
  tft.drawCentreString(tm, leftW / 2, 88, 6);
  char sub[48] = "";
  const float p = ses.progress(now);
  if (ses.plan.goal.kind == WK::GoalKind::Distance) {
    char r[16];
    WK::fmtDist(max(0.0f, ses.plan.goal.value - ses.dist), ses.plan.imperial, r, sizeof(r));
    snprintf(sub, sizeof(sub), p >= 1 ? "Goal reached" : "%s %s to go", r, distUnit(ses.plan.imperial));
  } else if (ses.plan.goal.kind == WK::GoalKind::Time) {
    char r[16];
    WK::fmtTime(ses.elapsedSec(now) < ses.plan.goal.value ? (uint32_t)(ses.plan.goal.value - ses.elapsedSec(now)) : 0, r, sizeof(r));
    snprintf(sub, sizeof(sub), p >= 1 ? "Goal reached" : "%s remaining", r);
  }
  tft.setTextColor(C_MUTED, C_BG);
  tft.drawCentreString(sub, leftW / 2, 142, 2);
  if (p >= 0) {
    tft.fillRoundRect(24, 166, leftW - 48, 10, 5, C_LINE);
    if (p > 0.01f) tft.fillRoundRect(24, 166, max(10, (int)((leftW - 48) * p)), 10, 5, C_GOOD);
    char pc[8];
    snprintf(pc, sizeof(pc), "%.0f%%", p * 100);
    tft.drawRightString(pc, leftW - 24, 180, 1);
  }
  const bool wide = ses.plan.type == 4 || !ses.plan.gps;
  if (portrait) liveTiles(12, 200, W - 24, 62, false);
  else liveTiles(W / 2 + 4, 52, W / 2 - 16, wide ? 90 : 76, true);
}

void drawPane(int which) {
  setPaneClip(true);
  tft.fillRect(0, 0, W_(), paneBottom(), which == 1 ? C_LAND : C_BG);
  if (which == 1) drawTrailPane(); else drawStatsPane();
  setPaneClip(false);
}

// Smooth swipe between the stats and the trail view. Both panes are snapshotted once, then slid
// across with the finger and settled with an ease-out. The control buttons stay where they are.
uint16_t *snapA = nullptr, *snapB = nullptr;
int swDx = 0;
uint32_t swLastT = 0;
int swLastX = 0;
float swVel = 0;
bool swapOk() {
  const size_t bytes = (size_t)W_() * paneBottom() * 2;
  snapA = (uint16_t *)heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  snapB = (uint16_t *)heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (snapA && snapB) return true;
  if (snapA) heap_caps_free(snapA);
  if (snapB) heap_caps_free(snapB);
  snapA = snapB = nullptr;
  return false;
}
void swapFree() {
  if (snapA) heap_caps_free(snapA);
  if (snapB) heap_caps_free(snapB);
  snapA = snapB = nullptr;
}
void swipeFrame(int dx) {
  const int W = W_(), off = tft.contentOffset(), ph = paneBottom();
  setPaneClip(true);
#if CONFIG_BOARD_PROFILE == 1
  tft.pushImage(dx, off, W, ph, (const lgfx::rgb565_t *)snapA);
  tft.pushImage(dx + (dx < 0 ? W : -W), off, W, ph, (const lgfx::rgb565_t *)snapB);
#endif
  setPaneClip(false);
  tft.present();
  swDx = dx;
}
// Returns true when the swipe has started and the panes are snapshotted.
bool swipeBegin() {
#if CONFIG_BOARD_PROFILE != 1
  return false;  // the slide animation needs the framebuffer display
#else
  if (!swapOk()) return false;
  const int W = W_(), off = tft.contentOffset(), ph = paneBottom();
  tft.readRect(0, off, W, ph, (lgfx::rgb565_t *)snapA);   // what is on screen now
  drawPane(1 - pane);                                      // the pane being revealed
  tft.readRect(0, off, W, ph, (lgfx::rgb565_t *)snapB);
  swDx = 0;
  swiping = true;
  return true;
#endif
}
void swipeEnd(bool commit) {
  const int W = W_();
  const int target = commit ? (pane == 0 ? -W : W) : 0;
  const int start = swDx;
  for (int i = 1; i <= 7; ++i) {
    const float t = i / 7.0f, e = 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t);
    swipeFrame(start + (int)((target - start) * e));
  }
  swapFree();
  if (commit) pane = 1 - pane;
  swiping = false;
  lastDraw = millis();
  screenDirty = true;
}

void drawLive() {
  const int W = W_(), H = H_();
  const bool strength = ses.plan.type == 4;
  if (!trailOn()) pane = 0;
  tft.fillScreen(C_BG);
  drawPane(pane);
  if (trailOn()) {  // pager dots
    const int dy = paneBottom() + 4;
    tft.fillCircle(W / 2 - 8, dy, pane == 0 ? 3 : 2, pane == 0 ? C_TEXT : C_MUTED);
    tft.fillCircle(W / 2 + 8, dy, pane == 1 ? 3 : 2, pane == 1 ? C_TEXT : C_MUTED);
  }
  // controls
  const int by = H - liveFoot() - 56, bw = (W - 36) / 3;
  const bool paused = ses.state == WK::Session::State::Paused;
  button(12, by, bw, 56, strength ? "+ Set" : "Lap", strength ? A_Rest : A_Lap, 1);
  button(18 + bw, by, bw, 56, paused ? "Resume" : "Pause", A_Pause, 0, paused ? C_GOOD : C_BLUE, inkOn(paused ? C_GOOD : C_BLUE), 2);
  button(24 + 2 * bw, by, bw, 56, "End", A_End, 0, C_CARD, C_ALERT);
  const uint32_t now = millis();
  // overlays
  if (ov == Ov::Paused) {
    int x, y, w, h;
    sheetBox(x, y, w, h);
    tft.setTextColor(C_TEXT, C_BG);
    tft.drawCentreString("Paused", W / 2, y + 10, 4);
    const bool imp = ses.plan.imperial;
    char a[16], c[32];
    const bool wide = h < 300;  // landscape: three columns, and the buttons side by side
    const int cols = wide ? 3 : 2, cw = (w - 24 - 6 * (cols - 1)) / cols, th = wide ? 54 : 50;
    int ty = y + 46, i = 0;
    auto put = [&](const char *label, const char *value) {
      tile(x + 12 + (i % cols) * (cw + 6), ty + (i / cols) * (th + 6), cw, th, label, value);
      ++i;
    };
    WK::fmtTime(ses.movingMs / 1000, a, sizeof(a));
    put("Time", a);
    if (ses.plan.gps) {
      char d[16];
      WK::fmtDist(ses.dist, imp, d, sizeof(d));
      snprintf(c, sizeof(c), "%s %s", d, distUnit(imp));
      put("Distance", c);
      const WK::Metric m = WK::typeInfo(ses.plan.type).metric;
      rateText(m, ses.avgSpm(now), imp, c, sizeof(c));
      put(rateLabel(m, true), c);
    }
    if (strength) { snprintf(c, sizeof(c), "%u", ses.sets); put("Sets", c); }
    else if (ses.laps) { snprintf(c, sizeof(c), "%u", ses.laps); put("Laps", c); }
    snprintf(c, sizeof(c), "%u kcal", ses.calories(now));
    put("Calories", c);
    if (wide) {
      const int half = (w - 24 - 14) / 2, top = y + h - 64;
      button(x + 12, top, half, 44, "End workout", A_End, 0, C_CARD, C_ALERT);
      button(x + 12 + half + 14, top, half, 44, "Resume", A_Pause, 0, C_GOOD, onAccent());
    } else {
      button(x + 12, y + h - 104, w - 24, 44, "Resume", A_Pause, 0, C_GOOD, onAccent());
      button(x + 12, y + h - 54, w - 24, 44, "End workout", A_End, 0, C_CARD, C_ALERT);
    }
  }
}

// ---- map of a finished workout -----------------------------------------------------------
// The offline map around the route when the card has it. Otherwise a plain background: green, blue for
// rowing, white for skiing. The map takes a while to draw, so the finished picture is kept for scrolling.
uint16_t *routeImage = nullptr;
struct RouteKey { uint32_t id; int w, h; uint8_t theme; uint16_t points; } routeKey{};
void freeRouteImage() {
  if (routeImage) heap_caps_free(routeImage);
  routeImage = nullptr;
}
uint16_t noMapColor(uint8_t type) {
  if (theme == 2) return C_CARD;
  if (type == 5) return C_WATER;
  if (type == 11) return theme ? 0xC638 : 0xFFFF;
  return C_PARK;
}
struct RouteFrame { int x, y, w, h; bool mapped; } routeFrame;
bool routeVisit(FeatureType type, uint8_t minZoom, const char *name, const GeoPoint *pts, uint16_t n, const FeatureGeometry &g, void *context) {
  if (!routeFrame.mapped) {  // the first feature: there is a map here
    routeFrame.mapped = true;
    tft.fillRect(routeFrame.x, routeFrame.y, routeFrame.w, routeFrame.h, C_LAND);
  }
  return trailVisit(type, minZoom, name, pts, n, g, context);
}
void setBoxClip(int x, int y, int w, int h) {
  const int off = tft.contentOffset();
#if CONFIG_BOARD_PROFILE == 1
  tft.setClipRect(x, y + off, w, h);
#else
  tft.setViewport(x, y + off, w, h, false);
#endif
}
void drawRouteBox(int x, int y, int w, int h) {
  if (y + h < 0 || y >= H_()) return;
  cardBox(x, y, w, h, C_CARD);
  if (routeCount < 2) {
    tft.setTextColor(C_MUTED, C_CARD);
    tft.drawCentreString(sdReady ? "No route recorded" : "Route needs an SD card", x + w / 2, y + h / 2 - 8, 2);
    return;
  }
  const int off = tft.contentOffset(), bx = x + 2, by = y + 2, bw = w - 4, bh = h - 4;
#if CONFIG_BOARD_PROFILE == 1
  if (routeImage && routeKey.id == cur.id && routeKey.w == bw && routeKey.h == bh && routeKey.theme == theme && routeKey.points == routeCount) {
    tft.pushImage(bx, by + off, bw, bh, (const lgfx::rgb565_t *)routeImage);
    return;
  }
#endif
  int32_t minLat = routeLat[0], maxLat = routeLat[0], minLon = routeLon[0], maxLon = routeLon[0];
  for (uint16_t i = 1; i < routeCount; ++i) {
    minLat = min(minLat, routeLat[i]); maxLat = max(maxLat, routeLat[i]);
    minLon = min(minLon, routeLon[i]); maxLon = max(maxLon, routeLon[i]);
  }
  memset(&tc, 0, sizeof(tc));
  tc.clat = minLat + (maxLat - minLat) / 2; tc.clon = minLon + (maxLon - minLon) / 2;
  tc.my = 1e-6f * 111132.0f; tc.mx = 1e-6f * 111320.0f * cosf(tc.clat * 1e-6f * 0.017453293f);
  tc.mpp = max(1.0f, max((maxLon - minLon) * tc.mx / (bw - 32), (maxLat - minLat) * tc.my / (bh - 32)));
  tc.ux = bx + bw / 2.0f; tc.uy = by + bh / 2.0f;
  tc.cosH = 1;  // north up
  tc.w = W_(); tc.h = H_();
  tc.water = cur.type == 5;
  tc.zoom = tc.mpp <= 1.5f ? 6 : tc.mpp <= 3.0f ? 5 : tc.mpp <= 7.0f ? 4 : tc.mpp <= 18.0f ? 3 : tc.mpp <= 55.0f ? 2 : 1;
  tc.roadD = tc.waterD = 1e9f;
  tc.labelCount = 6;  // no street names in the small map
  setBoxClip(bx, by, bw, bh);
  tft.fillRect(bx, by, bw, bh, noMapColor(cur.type));
  routeFrame = RouteFrame{bx, by, bw, bh, false};
  if (sdReady) {
    MapView mv{{tc.clat, tc.clon}, tc.mpp};
    LayerSettings L;
    L.contours = false; L.streetNames = false; L.trails = true; L.riverNames = false; L.water = true; L.countyLines = false;
    L.mountains = false; L.summits = false; L.parks = !tc.water; L.railways = false; L.buildings = false; L.hazards = false;
    MapStore::frameDeadline = millis() + 500;
    maps.visitVisible(mv, L, routeVisit, nullptr, bw, bh, tc.zoom, mapQuality, false);
    MapStore::frameDeadline = 0;
  }
  for (int pass = 0; pass < 2; ++pass) {
    float px = 0, py = 0;
    for (uint16_t i = 0; i < routeCount; ++i) {
      float rx, ry;
      tproj(GeoPoint{routeLat[i], routeLon[i]}, rx, ry);
      if (i) thickLine(px, py, rx, ry, pass ? 3 : 6, pass ? C_BLUE : theme == 2 ? C_BG : 0xFFFF);
      px = rx; py = ry;
    }
  }
  for (int end = 0; end < 2; ++end) {
    float rx, ry;
    const uint16_t i = end ? routeCount - 1 : 0;
    tproj(GeoPoint{routeLat[i], routeLon[i]}, rx, ry);
    tft.fillCircle((int)rx, (int)ry, 7, 0xFFFF);
    tft.fillCircle((int)rx, (int)ry, 5, end ? C_ALERT : C_GOOD);
  }
  setPaneClip(false);
#if CONFIG_BOARD_PROFILE == 1
  // Keep it only when all of it is on screen and no touch cut the map short.
  if (by < 0 || by + bh > H_() || touchSampler.pressWaiting()) return;
  freeRouteImage();
  routeImage = (uint16_t *)heap_caps_malloc((size_t)bw * bh * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!routeImage) return;
  tft.readRect(bx, by + off, bw, bh, (lgfx::rgb565_t *)routeImage);
  routeKey = RouteKey{cur.id, bw, bh, theme, routeCount};
#endif
}

void drawSummary() {
  const bool fresh = !curSaved;
  const int W = W_(), H = H_();
  const int top = 50, bottom = fresh ? H - kFoot - kFootH - 4 - 40 - 4 : H - kFoot - kFootH - 6;
  const bool imp = cur.imperial;
  tft.fillScreen(C_BG);
  int y = top - scrollY;
  // title card
  char when[28];
  whenText(cur.epoch, when, sizeof(when));
  typeTile(12, y, 40, cur.type);
  tft.setTextColor(C_TEXT, C_BG);
  char title[40];
  if (cur.muscle) snprintf(title, sizeof(title), "%s - %s", typeName(cur.type), WK::muscleName(cur.muscle));
  else snprintf(title, sizeof(title), "%s", typeName(cur.type));
  drawFittedText(title, 62, y + 2, W - 74, 4);
  tft.setTextColor(C_MUTED, C_BG);
  tft.drawString(when, 62, y + 28, 2);
  y += 50;
  if (cur.gps) { drawRouteBox(12, y, W - 24, 130); y += 138; }
  // stats
  char a[24], b[24];
  const int cw = (W - 24 - 6) / 2, th = 58;
  int i = 0;
  auto put = [&](const char *label, const char *value) {
    tile(12 + (i % 2) * (cw + 6), y + (i / 2) * (th + 6), cw, th, label, value);
    ++i;
  };
  WK::fmtTime(cur.movingSec, a, sizeof(a));
  put("Time", a);
  if (cur.gps) {
    WK::fmtDist(cur.dist, imp, a, sizeof(a));
    snprintf(b, sizeof(b), "%s %s", a, distUnit(imp));
    put("Distance", b);
    const float spm = cur.dist > 20 ? cur.movingSec / cur.dist : 0;
    rateText(WK::typeInfo(cur.type).metric, spm, imp, b, sizeof(b));
    put(rateLabel(WK::typeInfo(cur.type).metric, true), b);
    snprintf(b, sizeof(b), "+%.0f %s", imp ? cur.elev * 3.28084f : cur.elev, imp ? "ft" : "m");
    put("Elevation", b);
  }
  if (!cur.gps && cur.type == 5 && cur.targetSpm > 0) {  // erg: distance estimated from the target split
    WK::fmtDist(cur.movingSec / cur.targetSpm, imp, a, sizeof(a));
    snprintf(b, sizeof(b), "%s %s", a, distUnit(imp));
    put("Est. distance", b);
  }
  if (cur.sets) { snprintf(b, sizeof(b), "%u", cur.sets); put("Sets", b); }
  if (cur.laps) { snprintf(b, sizeof(b), "%u", cur.laps); put("Laps", b); }
  snprintf(b, sizeof(b), "%u kcal", cur.kcal);
  put("Calories", b);
  y += ((i + 1) / 2) * (th + 6) + 4;
  // goal / pace result
  if (cur.goalKind) {
    const bool hit = cur.goalKind == 1 ? cur.dist >= cur.goalValue : cur.movingSec >= cur.goalValue;
    const int pct = cur.goalValue > 0 ? (int)((cur.goalKind == 1 ? cur.dist : (float)cur.movingSec) * 100 / cur.goalValue) : 0;
    if (cur.goalKind == 1) { WK::fmtDist(cur.goalValue, imp, a, sizeof(a)); snprintf(b, sizeof(b), "%s %s", a, distUnit(imp)); }
    else WK::fmtLong((uint32_t)cur.goalValue, b, sizeof(b));
    char line[64];
    snprintf(line, sizeof(line), hit ? "Goal %s: completed" : "Goal %s: %d%% reached", b, pct);
    cardBox(12, y, W - 24, 34, C_CARD);
    tft.setTextColor(hit ? C_GOOD : C_TEXT, C_CARD);
    drawFittedText(line, 22, y + 9, W - 44, 2);
    y += 40;
  }
  if (cur.targetSpm > 0 && cur.dist > 20) {
    const float spm = cur.movingSec / cur.dist, diff = (spm - cur.targetSpm) * WK::unitMeters(imp);
    char line[64];
    if (fabsf(diff) < 3) snprintf(line, sizeof(line), "Average pace: right on target");
    else snprintf(line, sizeof(line), "Average pace: %.0fs per %s %s than target", fabsf(diff), distUnit(imp), diff < 0 ? "faster" : "slower");
    cardBox(12, y, W - 24, 34, C_CARD);
    tft.setTextColor(C_TEXT, C_CARD);
    drawFittedText(line, 22, y + 9, W - 44, 2);
    y += 40;
  }
  // splits
  if (cur.splitCount) {
    tft.setTextColor(C_MUTED, C_BG);
    char head[24];
    snprintf(head, sizeof(head), "Splits (%s)", distUnit(imp));
    tft.drawString(head, 14, y + 2, 2);
    y += 24;
    uint16_t best = 65535;
    for (uint8_t s = 0; s < cur.splitCount; ++s) best = min(best, cur.splits[s]);
    for (uint8_t s = 0; s < cur.splitCount; ++s, y += 26) {
      cardBox(12, y, W - 24, 24, C_CARD, 6);
      char l[12], t[12];
      snprintf(l, sizeof(l), "%u", s + 1);
      WK::fmtTime(cur.splits[s], t, sizeof(t));
      tft.setTextColor(C_MUTED, C_CARD);
      tft.drawString(l, 20, y + 4, 2);
      const int bw = max(8, (int)((W - 150) * best / (float)(cur.splits[s] ? cur.splits[s] : 1)));
      tft.fillRoundRect(52, y + 8, bw, 8, 4, cur.splits[s] == best ? C_GOOD : C_BLUE);
      tft.setTextColor(C_TEXT, C_CARD);
      tft.drawRightString(t, W - 20, y + 4, 2);
    }
    y += 4;
  }
  // effort
  tft.setTextColor(C_MUTED, C_BG);
  tft.drawString("How did it feel?", 14, y + 2, 2);
  y += 24;
  static const char *eff[5] = {"1", "2", "3", "4", "5"};
  const int ew = (W - 24) / 5;
  for (int e = 0; e < 5; ++e) {
    const bool on = cur.effort == e + 1;
    const int ey = y;
    if (fresh) button(12 + e * ew, ey, ew - 4, 36, eff[e], A_Effort, e + 1, on ? C_BLUE : C_CARD, on ? onAccent() : C_TEXT);
    else { cardBox(12 + e * ew, ey, ew - 4, 36, on ? C_BLUE : C_CARD); tft.setTextColor(on ? onAccent() : C_MUTED, on ? C_BLUE : C_CARD); tft.drawCentreString(eff[e], 12 + e * ew + (ew - 4) / 2, ey + 10, 2); }
  }
  tft.setTextColor(C_MUTED, C_BG);
  tft.drawString("Easy", 14, y + 40, 1);
  tft.drawRightString("Max effort", W - 14, y + 40, 1);
  y += 60;
  scrollMax = max(0, y + scrollY - bottom);
  scrollY = constrain((int)scrollY, 0, (int)scrollMax);
  tft.fillRect(0, 0, W, top - 2, C_BG);
  tft.fillRect(0, bottom, W, H - bottom, C_BG);
  // Hits registered above are unclipped; drop any that sit under the header or footer.
  uint8_t keep = 0;
  for (uint8_t h = 0; h < hitCount; ++h)
    if (hits[h].y >= top && hits[h].y + hits[h].h <= bottom) hits[keep++] = hits[h];
  hitCount = keep;
  header(fresh ? "Summary" : "Workout", fresh ? "" : "Back", false);
  if (fresh) {
    footerPrimary(sdReady ? "Save workout" : "Save (no SD card)", A_Save);
    const int bw = (W - 30) / 2, fy = H - kFoot - kFootH - 44;
    button(12, fy, bw, 40, "Resume", A_Resume);
    button(18 + bw, fy, bw, 40, "Discard", A_Discard, 0, C_CARD, C_ALERT);
  } else {
    footerPrimary("Delete workout", A_Delete, C_ALERT);
  }
}

void drawSettings() {
  header("Workout settings");
  const int rowH = listRowHeight();
  int y = 52;
  char l[48];
  const bool imp = imperial();
  snprintf(l, sizeof(l), "Weight: %d %s", imp ? (int)(cfg.weightKg * 2.20462f + 0.5f) : (int)cfg.weightKg, imp ? "lb" : "kg");
  button(10, y, W_() - 20, rowH - 4, l, A_Weight);
  y += rowH;
  snprintf(l, sizeof(l), "Rest timer: %u s", cfg.restSec);
  button(10, y, W_() - 20, rowH - 4, l, A_Rest, 9);
  y += rowH;
  toggle(y, "Auto-pause by default", cfg.autoPause, A_Auto);
  y += rowH;
  toggle(y, "GPS on by default", cfg.gpsDefault, A_GpsDef);
  y += rowH;
  button(10, y, W_() - 20, rowH - 4, "Delete all workouts", A_Clear, 0, C_CARD, C_ALERT);
  tft.setTextColor(C_MUTED, C_BG);
  drawFittedText("Weight is only used for the calorie estimate. Units follow the device setting.", 14, y + rowH + 6, W_() - 28, 1);
}

void render() {
  hitCount = 0;
  tft.setTextDatum(TL_DATUM);
  switch (scr) {
    case Scr::Menu: drawMenu(); break;
    case Scr::Type: drawType(); break;
    case Scr::Choose: drawChoose(); break;
    case Scr::Muscle: drawMuscle(); break;
    case Scr::Goal: drawGoal(); break;
    case Scr::Pace: drawPace(); break;
    case Scr::Ready: drawReady(); break;
    case Scr::Live: drawLive(); break;
    case Scr::Summary: drawSummary(); break;
    case Scr::Settings: drawSettings(); break;
  }
}

// ---- touch --------------------------------------------------------------------------
void nextAfterGoal() { go(WK::typeInfo(plan.type).metric != WK::Metric::None ? Scr::Pace : Scr::Ready); }
const uint8_t kChooseMins[5] = {5, 15, 30, 45, 60};
// Applies the "Choose for me" pick and length to a fresh plan (a timed goal, pace off).
void applyChoose() {
  newPlan(chPick);
  plan.goal.kind = WK::GoalKind::Time;
  plan.goal.value = kChooseMins[chDur] * 60.0f;
}
// Picks a random workout that needs no equipment. A 5 minute hike makes no sense, so it is skipped then.
void choosePick(bool avoidCurrent) {
  uint8_t cand[WK::kTypeCount], n = 0;
  for (uint8_t i = 0; i < WK::kTypeCount; ++i)
    if (WK::noEquipment(i) && !(i == 2 && chDur == 0) && !(avoidCurrent && i == chPick)) cand[n++] = i;
  chPick = cand[random(n)];
  applyChoose();
}
void backToTypes() { const int16_t keep = typeScroll; go(Scr::Type); scrollY = typeScroll = keep; }  // the list stays where it was
void backFrom() {
  switch (scr) {
    case Scr::Menu: page = appReturn; screenDirty = true; return;
    case Scr::Type: if (typeRestrict) { typeRestrict = false; page = Page::Trails; screenDirty = true; return; } goMenu(); return;
    case Scr::Choose:
    case Scr::Muscle: backToTypes(); return;
    case Scr::Goal: if (plan.type == 4) go(Scr::Muscle); else backToTypes(); return;
    case Scr::Pace: go(Scr::Goal); return;
    case Scr::Ready: go(viaChoose ? Scr::Choose : WK::typeInfo(plan.type).metric != WK::Metric::None ? Scr::Pace : Scr::Goal); return;
    case Scr::Summary: if (curSaved) goMenu(); return;
    case Scr::Settings: goMenu(); return;
    default: return;
  }
}
void adjust(int d) {
  const bool imp = plan.imperial;
  if (scr == Scr::Goal) {
    if (plan.goal.kind == WK::GoalKind::Distance) plan.goal.value = max(WK::unitMeters(imp) * 0.1f, plan.goal.value + d * WK::unitMeters(imp) / 100.0f);
    else plan.goal.value = constrain(plan.goal.value + d * 60.0f, 60.0f, 36000.0f);
  } else if (scr == Scr::Pace || scr == Scr::Choose) {
    const WK::Metric m = WK::typeInfo(plan.type).metric;
    if (m == WK::Metric::Speed) {
      const float v = constrain(3600.0f / (plan.spm * WK::unitMeters(imp)) + d / 10.0f, 1.0f, 80.0f);
      plan.spm = 3600.0f / (v * WK::unitMeters(imp));
    } else if (m == WK::Metric::Split) plan.spm = constrain(plan.spm * 500.0f + d, 60.0f, 600.0f) / 500.0f;
    else plan.spm = constrain(plan.spm * WK::unitMeters(imp) + d, 120.0f, 3600.0f) / WK::unitMeters(imp);
  }
}
// When a hike, bike, ski or row workout starts and a saved trail is under you, ask whether to follow it.
int offeredTrail = -1;
void followOffered() {
  if (offeredTrail >= 0 && trails::setFollowSaved((uint8_t)offeredTrail) && trails::activityOfType(plan.type) >= 0) plan.trail = true;
  offeredTrail = -1;
}
void offerNearbyTrail(uint8_t type) {
  const int8_t act = trails::activityOfType(type);
  if (act < 0 || trails::followLine.n || !gpsHasFix || gpsPositionRejected || !plan.gps) return;
  const int idx = trails::nearbySaved(lastGpsPoint, act, 150.0f);
  if (idx < 0) return;
  offeredTrail = idx;
  char msg[96];
  snprintf(msg, sizeof(msg), "You are on %s. Follow it in the trail view?", trails::P->saved[idx].name);
  static const AlertButton buttons[2] = {{"No thanks", nullptr}, {"Follow it", followOffered, kAlertPrimary}};
  showAlert("Trail nearby", msg, buttons, 2);
}
void deleteShown() {
  if (removeFromHistory(cur.id)) {
    const uint8_t pages = max(1, (histCount + kHistPage - 1) / kHistPage);
    loadHistory(pages);  // the file changed: offsets are rebuilt once
    showNotice("Workout deleted");
  } else showNotice("Could not delete");
  goMenu();
}
void deleteAll() {
  if (sdReady) { SD.remove(kHistory); File d = SD.open(kDir); if (d) { File e; while ((e = d.openNextFile())) { char p[48]; snprintf(p, sizeof(p), "%s/%s", kDir, e.name()); const bool r = e.name()[0] == 'r'; e.close(); if (r) SD.remove(p); } d.close(); } }
  loadHistory();
  showNotice("All workouts deleted");
  go(Scr::Settings);
}
void act(uint8_t a, int arg) {
  const uint32_t now = millis();
  switch ((Act)a) {
    case A_Back: backFrom(); break;
    case A_Settings: go(Scr::Settings); break;
    case A_Start: go(Scr::Type); break;
    case A_Repeat: if (histCount && !openBike(hist[0].type, false)) { startFrom(hist[0]); typeSel = plan.type; viaChoose = false; go(Scr::Ready); } break;
    case A_More: loadMore(kHistPage); break;
    case A_Row:
      if (scr == Scr::Menu) {
        if (arg < histCount) {
          cur = hist[arg]; curSaved = true;
          char p[40];
          routePath(cur.id, p, sizeof(p));
          loadRoute(p);
          go(Scr::Summary);
        }
      } else if (scr == Scr::Type && !openBike((uint8_t)arg, typeRestrict)) typeSel = typeSel == arg ? kNoType : (uint8_t)arg;  // tapping the chosen one clears it
      break;
    case A_Continue:
      if (scr == Scr::Type && typeSel == kNoType) { showNotice("Choose a workout first"); break; }
      if ((scr == Scr::Type && openBike(typeSel, typeRestrict)) || (scr == Scr::Choose && openBike(plan.type, false))) break;
      if (scr == Scr::Type) {
        if (typeSel == WK::kChoose) { chDur = 1; chPick = 255; choosePick(false); viaChoose = true; go(Scr::Choose); }
        else { newPlan(typeSel); viaChoose = false; go(typeSel == 4 ? Scr::Muscle : Scr::Goal); offerNearbyTrail(typeSel); }
      }
      else if (scr == Scr::Muscle) go(Scr::Goal);
      else if (scr == Scr::Choose) go(Scr::Ready);
      else if (scr == Scr::Goal) nextAfterGoal();
      else if (scr == Scr::Pace) go(Scr::Ready);
      break;
    case A_Skip:
      if (scr == Scr::Muscle) { plan.muscle = 0; go(Scr::Goal); }
      else if (scr == Scr::Goal) { plan.goal = WK::Goal(); nextAfterGoal(); }
      else if (scr == Scr::Pace) { plan.paceOn = false; go(Scr::Ready); }
      break;
    case A_Muscle: plan.muscle = plan.muscle == arg ? 0 : (uint8_t)arg; break;
    case A_Shuffle: choosePick(true); break;
    case A_Dur:
      chDur = (uint8_t)arg;
      if (chPick == 2 && chDur == 0) choosePick(true);
      else plan.goal.value = kChooseMins[chDur] * 60.0f;
      break;
    case A_Trail: plan.trail = !plan.trail; break;
    case A_GoalKind:
      if (arg == 0 && !WK::typeInfo(plan.type).gps) showNotice("No distance for this workout");
      else if (arg == 0) { plan.goal.kind = WK::GoalKind::Distance; plan.goal.value = plan.imperial ? 3.0f * WK::kMile : 5000.0f; plan.gps = true; }
      else if (arg == 1) { plan.goal.kind = WK::GoalKind::Time; plan.goal.value = 1800; }
      else if (arg == 2) plan.goal = WK::Goal();
      break;
    case A_Adj: adjust(arg); break;
    case A_Chip:
      if (plan.goal.kind == WK::GoalKind::Distance) {
        static const float pi[6] = {1, 2, 3.107f, 6.214f, 13.109f, 26.219f}, pm[6] = {1, 3, 5, 10, 21.1f, 42.2f};
        plan.goal.value = (plan.imperial ? pi : pm)[arg] * WK::unitMeters(plan.imperial);
      } else { static const uint8_t mins[6] = {10, 20, 30, 45, 60, 90}; plan.goal.value = mins[arg] * 60.0f; }
      break;
    case A_PaceOn: plan.paceOn = arg == 0; if (plan.paceOn && plan.spm <= 0) plan.spm = WK::typeInfo(plan.type).defaultSpm; break;
    case A_Gps: if (plan.goal.kind == WK::GoalKind::Distance && plan.gps) showNotice("A distance goal needs GPS"); else { plan.gps = !plan.gps; if (!plan.gps) plan.autoPause = false; } break;
    case A_Auto:
      if (scr == Scr::Settings) { cfg.autoPause = !cfg.autoPause; saveCfg(); }
      else plan.autoPause = plan.gps && !plan.autoPause;
      break;
    case A_LowPower: plan.lowPower = !plan.lowPower; break;
    case A_GpsDef: cfg.gpsDefault = !cfg.gpsDefault; saveCfg(); break;
    case A_Rest:
      if (scr == Scr::Live) { if (ses.state == WK::Session::State::Running) { ses.addSet(now); showNotice("Set done. Rest started"); } }
      else if (scr == Scr::Settings) { cfg.restSec = cfg.restSec >= 180 ? 60 : cfg.restSec + 30; saveCfg(); }
      else plan.restSec = plan.restSec >= 180 ? 60 : plan.restSec + 30;
      break;
    case A_Weight: cfg.weightKg = cfg.weightKg >= 120 ? 45 : cfg.weightKg + 5; saveCfg(); break;
    case A_Go: beginSession(); break;
    case A_Lap:
      if (ses.state == WK::Session::State::Running) {
        ses.addLap(now);
        char t[16], m[40];
        WK::fmtTime((uint32_t)ses.lastLapTime, t, sizeof(t));
        snprintf(m, sizeof(m), "Lap %u  %s", ses.laps, t);
        showNotice(m);
      } else showNotice("Resume to record a lap");
      break;
    case A_Pause:
      if (ses.state == WK::Session::State::Running) { ses.pause(now); saveState(true); ov = Ov::Paused; }
      else { ses.resume(now); ov = Ov::None; }
      break;
    case A_End:
      if (scr == Scr::Live) { if (ses.state == WK::Session::State::Running) ses.pause(now); saveState(true); ov = Ov::Paused;
        confirmDanger("End workout?", "You can look at your stats next, and then save or discard it.", "End", []() { finishSession(); }); }
      break;
    case A_Discard:
      if (scr == Scr::Summary) confirmDanger("Discard workout?", "It will not be saved. This cannot be undone.", "Discard", []() { discardSession(); });
      break;
    case A_Resume:
      if (scr == Scr::Summary && !curSaved) { ses.state = WK::Session::State::Paused; ses.autoPaused = false; go(Scr::Live); ov = Ov::Paused; }
      break;
    case A_Save: saveWorkout(); break;
    case A_Effort: cur.effort = cur.effort == arg ? 0 : arg; break;
    case A_Delete: confirmDanger("Delete workout?", "It is removed from your history. This cannot be undone.", "Delete", deleteShown); break;
    case A_Clear: confirmDanger("Delete all workouts?", "Every saved workout and route is erased. This cannot be undone.", "Delete all", deleteAll); break;
  }
  screenDirty = true;
}
void tap(int x, int y) {
  // The topmost hit box wins, so overlays and headers cover rows scrolled beneath them.
  for (int i = hitCount - 1; i >= 0; --i) {
    const Hit &h = hits[i];
    if (x >= h.x && x < h.x + h.w && y >= h.y && y < h.y + h.h) {
      // Modal overlays: only their own buttons respond.
      if (ov != Ov::None && h.act != A_Pause && h.act != A_End) continue;
      act(h.act, h.arg);
      return;
    }
  }
}
bool scrollable() { return scr == Scr::Type || scr == Scr::Summary || scr == Scr::Menu || scr == Scr::Choose || scr == Scr::Ready; }
void press(int x, int y) {
  pressing = true; dragging = false; swipeFallback = false;
  x0 = (int16_t)x; y0 = lastY = (int16_t)y;
}
void track(bool down, int x, int y) {
  if (page != Page::Workout) { pressing = false; return; }
  if (!pressing) return;
  const bool liveSwipe = scr == Scr::Live && ov == Ov::None && trailOn();
  if (down) {
    const int dx = x - x0;
    // Horizontal drag on the live screen: slide between the stats and the trail view.
    if (liveSwipe && !swiping && !swipeFallback && abs(dx) > 14 && abs(dx) > abs(y - y0) && (pane == 0 ? dx < 0 : dx > 0)) {
      if (swipeBegin()) { swLastT = millis(); swLastX = x; swVel = 0; swipeFrame(0); }
      else swipeFallback = true;  // not enough memory for the animation: switch on release
    }
    if (swiping) {
      const int W = W_();
      const int d = pane == 0 ? constrain(dx, -W, 0) : constrain(dx, 0, W);
      const uint32_t t = millis();
      if (t > swLastT) { swVel = swVel * 0.5f + 0.5f * (float)(x - swLastX) / (float)(t - swLastT); swLastT = t; swLastX = x; }
      if (abs(d - swDx) >= 3) swipeFrame(d);
      return;
    }
    if (!dragging && scrollable() && ov == Ov::None && abs(y - y0) > 10) dragging = true;
    if (dragging) {
      scrollY = (int16_t)constrain((int)scrollY - (y - lastY), 0, (int)scrollMax);
      if (millis() - lastDraw >= 50) { lastDraw = millis(); screenDirty = true; }
    }
    lastY = (int16_t)y;
  } else {
    pressing = false;
    if (swiping) {
      const bool dirOk = pane == 0 ? swVel < 0 : swVel > 0;
      swipeEnd(abs(swDx) > W_() / 3 || (dirOk && fabsf(swVel) > 0.5f && abs(swDx) > 12));
      return;
    }
    if (swipeFallback) {
      swipeFallback = false;
      if (pane == 0 ? x < x0 - 60 : x > x0 + 60) { pane = 1 - pane; lastDraw = millis(); screenDirty = true; }
      return;
    }
    if (dragging) screenDirty = true;
    else tap(x0, y0);
  }
}
}  // namespace wo
