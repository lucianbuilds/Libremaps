// Weather app: a city list and an iOS-style forecast page, drawn with primitives (no
// image files). Included by OfflineMapNavigator.cpp after the drawing helpers.
//   Page::Weather      saved cities, white cards, or tinted by the sky in the dark theme
//   Page::WeatherCity  header, hourly strip, 14-day list, ten detail tiles
//   Page::WeatherAdd   results of an online city search
// Data comes from WeatherCities.h (download, search) and WeatherData.h (parsing).

namespace wx {
using WeatherData::has;
using WeatherData::Icon;

WeatherData::Data *data = nullptr;  // the city shown on the forecast page, in PSRAM
int8_t loadedCity = -1;
struct Summary { bool valid; float temp, hi, lo; uint8_t code, isDay; };
Summary summaries[WeatherCities::kMaxCities];
uint8_t selected = 0;
int16_t scroll = 0, hourScroll = 0;
bool queued[WeatherCities::kMaxCities];
char status[WeatherCities::kMaxCities][36];
bool summariesDirty = true;

char query[28];
WeatherData::Place places[5];
int8_t placeCount = 0;
bool searchPending = false, searchDone = false;

bool pressing = false, dragging = false, horizontal = false;
int16_t x0 = 0, y0 = 0, lastX = 0, lastY = 0;
uint32_t lastDraw = 0;

constexpr int kPad = 10;

uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) { return uint16_t(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)); }
uint16_t lerp(uint16_t a, uint16_t b, int t, int max) {
  if (max <= 0) return a;
  t = constrain(t, 0, max);
  const int ar = (a >> 11) & 31, ag = (a >> 5) & 63, ab = a & 31, br = (b >> 11) & 31, bg = (b >> 5) & 63, bb = b & 31;
  return uint16_t(((ar + (br - ar) * t / max) << 11) | ((ag + (bg - ag) * t / max) << 5) | (ab + (bb - ab) * t / max));
}

// Light theme: white cards on the app background, like every other app. The dark theme keeps the sky colours.
bool light() { return theme == 0; }
struct Sky { uint16_t top, bottom; };
Sky skyFor(Icon icon, bool day) {
  if (light()) return {C_BG, C_BG};
  if (theme == 2) return {rgb(20, 0, 0), rgb(70, 8, 8)};  // red theme keeps the night-vision look
  switch (icon) {
    case Icon::Sun: case Icon::PartlySun: return {rgb(28, 108, 200), rgb(96, 176, 238)};
    case Icon::Moon: case Icon::PartlyMoon: return {rgb(10, 14, 44), rgb(38, 52, 104)};
    case Icon::Thunder: return {rgb(40, 44, 70), rgb(84, 88, 114)};
    case Icon::Rain: case Icon::HeavyRain: case Icon::Drizzle: case Icon::Showers: case Icon::Sleet:
      return day ? Sky{rgb(62, 78, 100), rgb(104, 120, 138)} : Sky{rgb(24, 30, 46), rgb(56, 66, 84)};
    case Icon::Snow: return day ? Sky{rgb(104, 128, 156), rgb(176, 194, 212)} : Sky{rgb(34, 44, 66), rgb(80, 96, 120)};
    case Icon::Fog: return day ? Sky{rgb(112, 124, 136), rgb(168, 176, 184)} : Sky{rgb(44, 50, 60), rgb(86, 92, 100)};
    default: return day ? Sky{rgb(88, 110, 138), rgb(150, 168, 186)} : Sky{rgb(28, 34, 52), rgb(62, 72, 92)};
  }
}
void drawSky(const Sky &sky) {
  if (light()) { tft.fillScreen(C_BG); return; }
  const int h = screenHeight();
  for (int y = 0; y < h; y += 4) tft.fillRect(0, y, screenWidth(), 4, lerp(sky.top, sky.bottom, y, h));
}
uint16_t tileColor(const Sky &sky, int screenY) {
  if (light()) return C_CARD;
  return lerp(lerp(sky.top, sky.bottom, screenY, screenHeight()), 0xFFFF, 20, 100);
}
constexpr uint16_t kWhite = 0xFFFF;
uint16_t muted() { return light() ? C_MUTED : theme == 2 ? rgb(190, 90, 90) : rgb(212, 224, 238); }
uint16_t ink() { return light() ? C_TEXT : theme == 2 ? rgb(255, 120, 120) : kWhite; }

uint16_t rainInk() { return light() ? C_BLUE : rgb(130, 200, 255); }
uint16_t separator() { return light() ? C_LINE : muted(); }
void card(int x, int y, int w, int h, const Sky &sky, int colorY, int r = 12) {
  if (light()) cardBox(x, y, w, h, C_CARD, r);
  else tft.fillRoundRect(x, y, w, h, r, tileColor(sky, colorY));
}

// ---- units ------------------------------------------------------------------------
float tempOut(float c) { return imperialUnits ? c * 1.8f + 32.0f : c; }
void speedText(char *t, size_t n, float kmh) {
  if (!has(kmh)) snprintf(t, n, "--");
  else snprintf(t, n, "%d", (int)lroundf(imperialUnits ? kmh * 0.621371f : kmh));
}
const char *speedUnit() { return imperialUnits ? "mph" : "km/h"; }
void rainText(char *t, size_t n, float mm) {
  if (!has(mm)) snprintf(t, n, "--");
  else if (imperialUnits) snprintf(t, n, "%.2f", mm / 25.4f);
  else snprintf(t, n, "%.1f", mm);
}
const char *rainUnit() { return imperialUnits ? "in" : "mm"; }

// ---- text -------------------------------------------------------------------------
// Draws a temperature as digits plus a drawn degree ring (the display fonts lack the
// degree sign). align: 0 left, 1 centre, 2 right. Returns the width drawn.
int drawTemp(float c, int x, int y, uint8_t font, uint8_t size, int8_t align, uint16_t color) {
  char b[12];
  if (!has(c)) snprintf(b, sizeof(b), "--");
  else snprintf(b, sizeof(b), "%d", (int)lroundf(tempOut(c)));
  tft.setTextSize(1);
  const int w1 = tft.textWidth(b, font) * size;
  const int r = size >= 3 ? 5 : size == 2 ? 4 : font == 4 ? 3 : 2;
  const int total = w1 + (has(c) ? 2 * r + 3 : 0);
  const int sx = align == 1 ? x - total / 2 : align == 2 ? x - total : x;
  tft.setTextColor(color);
  tft.setTextSize(size);
  tft.drawString(b, sx, y, font);
  tft.setTextSize(1);
  if (has(c)) {
    const int cx = sx + w1 + r + 2, cy = y + r + 2 * size;
    tft.drawCircle(cx, cy, r, color);
    if (r >= 4) tft.drawCircle(cx, cy, r - 1, color);
  }
  return total;
}
void text(const char *s, int x, int y, uint8_t font, uint16_t color, int8_t align = 0) {
  tft.setTextColor(color);
  if (align == 1) tft.drawCentreString(s, x, y, font);
  else if (align == 2) tft.drawRightString(s, x, y, font);
  else tft.drawString(s, x, y, font);
}
void bigNumber(const char *s, int x, int y, uint8_t size, uint16_t color) {
  tft.setTextColor(color);
  tft.setTextSize(size);
  tft.drawString(s, x, y, 4);
  tft.setTextSize(1);
}
int numberWidth(const char *s, uint8_t size) {
  tft.setTextSize(1);
  return tft.textWidth(s, 4) * size;
}

// ---- icons ------------------------------------------------------------------------
void thickLine(int x1, int y1, int x2, int y2, uint16_t c, bool thick) {
  tft.drawLine(x1, y1, x2, y2, c);
  if (thick) {
    tft.drawLine(x1 + 1, y1, x2 + 1, y2, c);
    tft.drawLine(x1, y1 + 1, x2, y2 + 1, c);
  }
}
void cloud(int cx, int cy, int s, uint16_t c) {
  tft.fillCircle(cx - s * 16 / 100, cy + s * 2 / 100, s * 20 / 100, c);
  tft.fillCircle(cx + s * 8 / 100, cy - s * 8 / 100, s * 26 / 100, c);
  tft.fillCircle(cx + s * 28 / 100, cy + s * 6 / 100, s * 17 / 100, c);
  tft.fillRoundRect(cx - s * 38 / 100, cy + s * 2 / 100, s * 76 / 100, s * 20 / 100, s * 10 / 100, c);
}
void sun(int cx, int cy, int s) {
  const uint16_t body = rgb(255, 206, 52), ray = rgb(255, 190, 40);
  const int r = s * 22 / 100;
  static const float dirs[8][2] = {{1, 0}, {0.707f, 0.707f}, {0, 1}, {-0.707f, 0.707f}, {-1, 0}, {-0.707f, -0.707f}, {0, -1}, {0.707f, -0.707f}};
  for (const auto &d : dirs)
    thickLine(cx + int(d[0] * (r + s * 8 / 100)), cy + int(d[1] * (r + s * 8 / 100)), cx + int(d[0] * (r + s * 19 / 100)),
              cy + int(d[1] * (r + s * 19 / 100)), ray, s >= 28);
  tft.fillCircle(cx, cy, r, body);
}
void moon(int cx, int cy, int s) {
  const uint16_t body = light() ? rgb(112, 124, 176) : rgb(238, 238, 214), crater = light() ? rgb(88, 98, 148) : rgb(206, 206, 184);
  tft.fillCircle(cx, cy, s * 26 / 100, body);
  tft.fillCircle(cx - s * 8 / 100, cy - s * 6 / 100, max(1, s * 6 / 100), crater);
  tft.fillCircle(cx + s * 8 / 100, cy + s * 8 / 100, max(1, s * 8 / 100), crater);
  tft.fillCircle(cx + s * 10 / 100, cy - s * 12 / 100, max(1, s * 4 / 100), crater);
}
void drops(int cx, int cy, int s, int n, int length) {
  const uint16_t drop = light() ? C_BLUE : rgb(100, 172, 255);
  for (int i = 0; i < n; ++i) {
    const int x = cx - s * 24 / 100 + i * (s * 48 / 100) / (n > 1 ? n - 1 : 1);
    thickLine(x, cy, x - s * 7 / 100, cy + length, drop, s >= 28);
  }
}
void drawIcon(Icon icon, int cx, int cy, int s) {
  const bool l = light();  // white clouds cannot be seen on white cards
  const uint16_t white = l ? rgb(176, 192, 212) : rgb(246, 248, 252), grey = l ? rgb(150, 164, 184) : rgb(178, 188, 202), dark = l ? rgb(108, 118, 140) : rgb(128, 136, 156);
  const uint16_t flake = l ? rgb(90, 160, 230) : kWhite, mist = l ? rgb(170, 180, 194) : rgb(214, 220, 228);
  switch (icon) {
    case Icon::Sun: sun(cx, cy, s * 11 / 10); break;
    case Icon::Moon: moon(cx, cy, s * 11 / 10); break;
    case Icon::PartlySun:
      sun(cx - s * 16 / 100, cy - s * 14 / 100, s * 75 / 100);
      cloud(cx + s * 6 / 100, cy + s * 10 / 100, s * 9 / 10, white);
      break;
    case Icon::PartlyMoon:
      moon(cx - s * 12 / 100, cy - s * 14 / 100, s * 70 / 100);
      cloud(cx + s * 6 / 100, cy + s * 10 / 100, s * 9 / 10, l ? white : rgb(226, 230, 238));
      break;
    case Icon::Cloud: cloud(cx, cy + s * 4 / 100, s, white); break;
    case Icon::Fog: {
      cloud(cx, cy - s * 12 / 100, s * 9 / 10, mist);
      const int h = max(2, s * 6 / 100);
      for (int i = 0; i < 3; ++i) tft.fillRoundRect(cx - s * (34 - i * 6) / 100, cy + s * (18 + i * 12) / 100, s * (68 - i * 12) / 100, h, h / 2, mist);
      break;
    }
    case Icon::Drizzle:
      cloud(cx, cy - s * 10 / 100, s * 95 / 100, grey);
      drops(cx, cy + s * 22 / 100, s, 3, s * 10 / 100);
      break;
    case Icon::Rain:
      cloud(cx, cy - s * 10 / 100, s * 95 / 100, grey);
      drops(cx, cy + s * 22 / 100, s, 3, s * 16 / 100);
      break;
    case Icon::HeavyRain:
      cloud(cx, cy - s * 10 / 100, s * 95 / 100, dark);
      drops(cx, cy + s * 22 / 100, s, 4, s * 20 / 100);
      break;
    case Icon::Showers:
      sun(cx - s * 20 / 100, cy - s * 22 / 100, s * 6 / 10);
      cloud(cx + s * 4 / 100, cy - s * 4 / 100, s * 9 / 10, grey);
      drops(cx + s * 4 / 100, cy + s * 26 / 100, s, 3, s * 14 / 100);
      break;
    case Icon::Snow:
      cloud(cx, cy - s * 10 / 100, s * 95 / 100, l ? white : rgb(204, 212, 224));
      for (int i = 0; i < 3; ++i) tft.fillCircle(cx - s * 20 / 100 + i * s * 20 / 100, cy + s * (26 + (i % 2) * 8) / 100, max(2, s * 5 / 100), flake);
      break;
    case Icon::Sleet:
      cloud(cx, cy - s * 10 / 100, s * 95 / 100, grey);
      thickLine(cx - s * 14 / 100, cy + s * 22 / 100, cx - s * 21 / 100, cy + s * 36 / 100, l ? C_BLUE : rgb(100, 172, 255), s >= 28);
      tft.fillCircle(cx + s * 14 / 100, cy + s * 30 / 100, max(2, s * 5 / 100), flake);
      break;
    case Icon::Thunder: {
      cloud(cx, cy - s * 12 / 100, s * 95 / 100, dark);
      const uint16_t bolt = rgb(255, 214, 10);
      tft.fillTriangle(cx + s * 8 / 100, cy + s * 12 / 100, cx - s * 8 / 100, cy + s * 36 / 100, cx + s * 3 / 100, cy + s * 36 / 100, bolt);
      tft.fillTriangle(cx - s * 2 / 100, cy + s * 30 / 100, cx + s * 12 / 100, cy + s * 30 / 100, cx - s * 6 / 100, cy + s * 52 / 100, bolt);
      break;
    }
  }
}

// ---- data -------------------------------------------------------------------------
int64_t localNow(const WeatherData::Data &d) {
  const time_t now = ::time(nullptr);
  return now >= NetCheck::kMinValidTime ? int64_t(now) + d.utcOffset : d.cur.t;
}
// For MET data the current values are the hour that contains "now".
void settle(WeatherData::Data &d) {
  if (d.source != WeatherData::Source::MetNorway || !d.hourCount) return;
  const WeatherData::Hour &h = d.hours[WeatherData::hourIndexAt(d, localNow(d))];
  d.cur.temp = h.temp; d.cur.feels = h.feels; d.cur.humidity = h.humidity; d.cur.precip = h.precip; d.cur.cloud = h.cloud;
  d.cur.pressure = h.pressure; d.cur.wind = h.wind; d.cur.windDir = h.windDir; d.cur.code = h.code; d.cur.isDay = h.isDay;
}
// Fills a missing sunrise or sunset from the position, so MET Norway data shows them too.
void fillSun(WeatherData::Data &d) {
  for (uint8_t i = 0; i < d.dayCount; ++i) {
    WeatherData::Day &day = d.days[i];
    if (day.sunrise >= 0 && day.sunset >= 0) continue;
    int y, m, dd;
    WeatherData::civilFromSeconds(day.t, y, m, dd);
    float rise, set;
    if (!has(d.lat) || !Backcountry::solarTimes(y, m, dd, d.lat, d.lon, rise, set)) continue;
    const int offset = d.utcOffset / 60;
    day.sunrise = int16_t(((int)lroundf(rise) + offset + 1440) % 1440);
    day.sunset = int16_t(((int)lroundf(set) + offset + 1440) % 1440);
  }
}
bool loadFile(uint8_t index, WeatherData::Data &out) {
  if (!sdReady || index >= WeatherCities::count) return false;
  char p[32];
  WeatherCities::path(WeatherCities::cities[index].id, p, sizeof(p));
  if (!SD.exists(p)) return false;
  File f = SD.open(p, FILE_READ);
  if (!f) return false;
  const size_t n = f.size();
  if (n < 50 || n > 400000) { f.close(); return false; }
  char *buf = (char *)ps_malloc(n + 1);
  if (!buf) { f.close(); return false; }
  const bool whole = f.read((uint8_t *)buf, n) == n;
  buf[n] = 0;
  f.close();
  // A file with zeros inside was not saved properly: show no forecast instead of half of one.
  const bool ok = whole && strlen(buf) == n && WeatherData::parse(buf, out);
  free(buf);
  if (ok) {
    if (!has(out.lat)) { out.lat = WeatherCities::cities[index].lat; out.lon = WeatherCities::cities[index].lon; }
    settle(out);
    fillSun(out);
  }
  return ok;
}
bool ensureData() { return data || (data = (WeatherData::Data *)ps_malloc(sizeof(WeatherData::Data))); }
// Loads the forecast page's city. False when it has no downloaded forecast.
bool loadCity(uint8_t index) {
  if (!ensureData()) return false;
  if (loadedCity == (int8_t)index && data->valid) return true;
  loadedCity = -1;
  if (!loadFile(index, *data)) { data->valid = false; return false; }
  loadedCity = (int8_t)index;
  return true;
}
// Reads every city's file once for the card summaries.
void refreshSummaries() {
  summariesDirty = false;
  if (!ensureData()) return;
  loadedCity = -1;
  for (uint8_t i = 0; i < WeatherCities::count; ++i) {
    Summary &s = summaries[i];
    s = Summary{};
    if (!loadFile(i, *data)) continue;
    const int64_t now = localNow(*data);
    int day = 0;
    for (uint8_t k = 0; k < data->dayCount; ++k)
      if (data->days[k].t <= now) day = k;
    s.valid = true;
    s.temp = data->cur.temp;
    s.hi = data->days[day].hi;
    s.lo = data->days[day].lo;
    s.code = data->cur.code;
    s.isDay = data->cur.isDay;
  }
  data->valid = false;
}
void queueDownload(uint8_t index) {
  if (index >= WeatherCities::count) return;
  if (index == 0) {
    const GeoPoint p = displayedPosition();
    WeatherCities::setHere(p.latE6 / 1000000.0f, p.lonE6 / 1000000.0f, sdReady);
  }
  queued[index] = true;
  snprintf(status[index], sizeof(status[index]), "Queued");
}
void queueAll() {
  for (uint8_t i = 0; i < WeatherCities::count; ++i) queueDownload(i);
}
void open() {
  if (sdReady) WeatherCities::load(sdReady);
  else if (!WeatherCities::count) WeatherCities::load(false);
  scroll = 0;
  summariesDirty = true;
  page = Page::Weather;
}
bool anyQueued() {
  for (uint8_t i = 0; i < WeatherCities::count; ++i)
    if (queued[i]) return true;
  return false;
}

// Runs queued work after the screen has been drawn (each step blocks for a few seconds).
void poll() {
  if (searchPending) {
    searchPending = false;
    placeCount = (int8_t)WeatherCities::search(query, places, 5);
    searchDone = true;
    screenDirty = true;
    return;
  }
  for (uint8_t i = 0; i < WeatherCities::count; ++i) {
    if (!queued[i]) continue;
    queued[i] = false;
    if (!WifiLink::connected()) {
      snprintf(status[i], sizeof(status[i]), "Join Wi-Fi first");
    } else {
      const NetFetch::Outcome o = WeatherCities::download(WeatherCities::cities[i], sdReady);
      if (o.result == NetFetch::Result::Ok) snprintf(status[i], sizeof(status[i]), "Updated (%s)", WeatherCities::lastSource);
      else snprintf(status[i], sizeof(status[i]), "%s", NetFetch::resultText(o.result));
    }
    summariesDirty = true;
    loadedCity = -1;
    screenDirty = true;
    return;  // one city per loop pass keeps touch responsive between downloads
  }
}

// ---- forecast page layout -----------------------------------------------------------
struct Layout { int hdr, hourlyY, hourlyH, dailyY, dailyH, tilesY, tileW, tileH, cols, rows, footY, total; };
constexpr int kTileCount = 10;
Layout layout(const WeatherData::Data &d) {
  Layout L;
  L.hdr = 190;
  L.hourlyY = L.hdr;
  L.hourlyH = 122;
  L.dailyY = L.hourlyY + L.hourlyH + kPad;
  const int days = min<int>(d.dayCount, 14);
  L.dailyH = 40 + days * 36 + 6;
  L.tilesY = L.dailyY + L.dailyH + kPad;
  L.cols = screenWidth() >= 400 ? 3 : 2;
  L.tileW = (screenWidth() - kPad * (L.cols + 1)) / L.cols;
  L.tileH = 104;
  L.rows = (kTileCount + L.cols - 1) / L.cols;
  L.footY = L.tilesY + L.rows * (L.tileH + kPad) + 6;
  L.total = L.footY + 150;
  return L;
}
constexpr int kListTop = 50, kListPitch = 84;
int listBottom() { return screenHeight() - 56; }
int maxScroll() {
  if (page == Page::Weather) return max(0, WeatherCities::count * kListPitch + 8 - (listBottom() - kListTop));
  if (page == Page::WeatherCity && data && data->valid) return max(0, layout(*data).total - screenHeight());
  return 0;
}
int maxHourScroll() {
  if (!data || !data->valid) return 0;
  const int cols = min<int>(48, data->hourCount - WeatherData::hourIndexAt(*data, localNow(*data)));
  return max(0, cols * 56 + 16 - (screenWidth() - 2 * kPad));
}

void hourLabel(int hour, char *t, size_t n) {
  if (clock24Hour) snprintf(t, n, "%02d", hour);
  else snprintf(t, n, "%d%s", hour % 12 ? hour % 12 : 12, hour < 12 ? "AM" : "PM");
}
const char *dayName(int64_t t) {
  static const char *names[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
  return names[WeatherData::weekday(t)];
}
uint16_t tempColor(float c) {
  if (!has(c)) return rgb(200, 200, 200);
  if (c <= 0) return rgb(110, 170, 255);
  if (c <= 15) return lerp(rgb(110, 170, 255), rgb(120, 220, 170), (int)(c * 10), 150);
  if (c <= 25) return lerp(rgb(120, 220, 170), rgb(255, 214, 70), (int)((c - 15) * 10), 100);
  return lerp(rgb(255, 214, 70), rgb(255, 120, 50), (int)((c - 25) * 10), 120);
}

void button(int x, int y, int w, int h, const char *label, const Sky &sky) {
  card(x, y, w, h, sky, y + h / 2, 10);
  text(label, x + w / 2, y + h / 2 - 8, 2, ink(), 1);
}
void backPill(const Sky &sky, const char *label) {
  if (light()) { backButton(label); return; }
  tft.fillRoundRect(8, 4, 34 + tft.textWidth(label, 2), 32, 16, tileColor(sky, 18));
  meshui::chevronLeft(20, 20, ink());
  text(label, 28, 12, 2, ink());
}

void drawHeader(const WeatherData::Data &d, const Sky &sky, int top) {
  const WeatherCities::City &c = WeatherCities::cities[selected];
  const Icon icon = WeatherData::iconFor(d.cur.code, d.cur.isDay);
  const int cx = screenWidth() / 2;
  char name[32];
  snprintf(name, sizeof(name), "%s", c.name);
  text(name, cx, top + 36, 4, ink(), 1);
  const int w = drawTemp(d.cur.temp, cx + 6, top + 62, 4, 3, 1, ink());
  (void)w;
  drawIcon(icon, cx - 92 > 40 ? cx - 100 : 40, top + 98, 56);
  text(WeatherData::conditionText(d.cur.code), cx, top + 148, 2, ink(), 1);
  const int64_t now = localNow(d);
  int day = 0;
  for (uint8_t k = 0; k < d.dayCount; ++k)
    if (d.days[k].t <= now) day = k;
  const int hx = cx - 52;
  text("H:", hx, top + 168, 2, muted());
  drawTemp(d.days[day].hi, hx + 22, top + 168, 2, 1, 0, ink());
  text("L:", cx + 6, top + 168, 2, muted());
  drawTemp(d.days[day].lo, cx + 28, top + 168, 2, 1, 0, ink());
}

void drawHourly(const WeatherData::Data &d, const Sky &sky, int y) {
  const int tx = kPad, tw = screenWidth() - 2 * kPad;
  card(tx, y, tw, 122, sky, y + 61);
  text("HOURLY FORECAST", tx + 12, y + 8, 2, muted());
  tft.drawFastHLine(tx + 8, y + 28, tw - 16, separator());
  const int start = WeatherData::hourIndexAt(d, localNow(d));
  for (int i = 0; i < 48 && start + i < d.hourCount; ++i) {
    const int colX = tx + 8 + i * 56 - hourScroll;
    if (colX < tx + 4 || colX + 56 > tx + tw - 4) continue;
    const WeatherData::Hour &h = d.hours[start + i];
    const int cx = colX + 28;
    char label[12];
    if (i == 0) snprintf(label, sizeof(label), "Now");
    else hourLabel(int((h.t % 86400) / 3600), label, sizeof(label));
    text(label, cx, y + 34, 2, ink(), 1);
    drawIcon(WeatherData::iconFor(h.code, h.isDay), cx, y + 66, 28);
    if (has(h.precipProb) && h.precipProb >= 20) {
      char pct[8];
      snprintf(pct, sizeof(pct), "%d%%", (int)lroundf(h.precipProb));
      text(pct, cx, y + 82, 1, rainInk(), 1);
    }
    drawTemp(h.temp, cx, y + 96, 2, 1, 1, ink());
  }
}

void drawDaily(const WeatherData::Data &d, const Sky &sky, int y) {
  const int tx = kPad, tw = screenWidth() - 2 * kPad;
  const int days = min<int>(d.dayCount, 14);
  card(tx, y, tw, 40 + days * 36 + 6, sky, y + 100);
  text("14-DAY FORECAST", tx + 12, y + 8, 2, muted());
  tft.drawFastHLine(tx + 8, y + 28, tw - 16, separator());
  float lo = 99, hi = -99;
  for (int i = 0; i < days; ++i) {
    if (has(d.days[i].lo) && d.days[i].lo < lo) lo = d.days[i].lo;
    if (has(d.days[i].hi) && d.days[i].hi > hi) hi = d.days[i].hi;
  }
  if (hi - lo < 1) hi = lo + 1;
  const int64_t now = localNow(d);
  const int barX = tx + 128, barW = tw - 128 - 56;
  for (int i = 0; i < days; ++i) {
    const WeatherData::Day &day = d.days[i];
    const int ry = y + 36 + i * 36;
    const bool today = day.t <= now && now < day.t + 86400;
    text(today ? "Today" : dayName(day.t), tx + 12, ry + 9, 2, ink());
    drawIcon(WeatherData::iconFor(day.code, true), tx + 84, ry + 14, 24);
    if (has(day.precipProb) && day.precipProb >= 20) {
      char pct[8];
      snprintf(pct, sizeof(pct), "%d%%", (int)lroundf(day.precipProb));
      text(pct, tx + 84, ry + 26, 1, rainInk(), 1);
    }
    drawTemp(day.lo, barX - 8, ry + 9, 2, 1, 2, muted());
    tft.fillRoundRect(barX, ry + 15, barW, 5, 2, light() ? C_NEUTRAL : lerp(tileColor(sky, ry), 0x0000, 25, 100));
    if (has(day.lo) && has(day.hi)) {
      const int a = barX + int((day.lo - lo) / (hi - lo) * barW), b = barX + int((day.hi - lo) / (hi - lo) * barW);
      tft.fillRoundRect(a, ry + 15, max(5, b - a), 5, 2, tempColor((day.lo + day.hi) / 2));
      if (today && has(d.cur.temp)) {
        const int dot = barX + int(constrain((d.cur.temp - lo) / (hi - lo), 0.0f, 1.0f) * barW);
        tft.fillCircle(dot, ry + 17, 4, ink());
      }
    }
    drawTemp(day.hi, tx + tw - 12, ry + 9, 2, 1, 2, ink());
  }
}

void tileFrame(const Sky &sky, int x, int y, int w, int h, const char *title) {
  card(x, y, w, h, sky, y + h / 2);
  text(title, x + 10, y + 6, 2, muted());
}
void valueUnit(const char *value, const char *unit, int x, int y) {
  bigNumber(value, x, y, 2, ink());
  if (unit && unit[0]) text(unit, x + numberWidth(value, 2) + 4, y + 30, 2, muted());
}
void sub(const char *s, int x, int y, int w) {
  tft.setTextColor(ink());
  drawFittedText(s, x, y, w, 2);
}

void drawTile(const WeatherData::Data &d, const Sky &sky, int i, int x, int y, int w, int h) {
  static const char *titles[kTileCount] = {"FEELS LIKE", "HUMIDITY", "WIND", "PRECIPITATION", "PRESSURE", "VISIBILITY",
                                          "UV INDEX", "CLOUD COVER", "DEW POINT", "SUN"};
  tileFrame(sky, x, y, w, h, titles[i]);
  const int64_t now = localNow(d);
  const int hi = WeatherData::hourIndexAt(d, now);
  const WeatherData::Hour &hr = d.hours[hi];
  int day = 0;
  for (uint8_t k = 0; k < d.dayCount; ++k)
    if (d.days[k].t <= now) day = k;
  const WeatherData::Day &today = d.days[day];
  char v[24], s[48];
  const int ix = x + 10, vy = y + 26, sy = y + 82, sw = w - 16;
  switch (i) {
    case 0: {
      drawTemp(d.cur.feels, ix, vy, 4, 2, 0, ink());
      const float diff = has(d.cur.feels) && has(d.cur.temp) ? d.cur.feels - d.cur.temp : 0;
      sub(diff < -1.5f ? "Wind makes it feel colder" : diff > 1.5f ? "Feels warmer than the air" : "Close to the actual temp", ix, sy, sw);
      break;
    }
    case 1:
      snprintf(v, sizeof(v), has(d.cur.humidity) ? "%d" : "--", (int)lroundf(d.cur.humidity));
      valueUnit(v, "%", ix, vy);
      sub(d.cur.humidity > 70 ? "Humid" : d.cur.humidity < 30 ? "Dry" : "Comfortable", ix, sy, sw);
      break;
    case 2: {
      speedText(v, sizeof(v), d.cur.wind);
      valueUnit(v, speedUnit(), ix, vy);
      speedText(s, sizeof(s), d.cur.gust);
      char line[48];
      if (has(d.cur.gust)) snprintf(line, sizeof(line), "Gusts %s, %s", s, WeatherData::compassText(d.cur.windDir));
      else snprintf(line, sizeof(line), "From the %s", WeatherData::compassText(d.cur.windDir));
      sub(line, ix, sy, sw);
      if (has(d.cur.windDir) && w > 120) {  // arrow points where the wind blows to
        const int dx = x + w - 28, dy = y + 50;
        tft.drawCircle(dx, dy, 18, muted());
        const float a = (d.cur.windDir + 180.0f) * 0.0174533f;
        const int hx = dx + int(sinf(a) * 13), hy = dy - int(cosf(a) * 13);
        tft.drawLine(dx - int(sinf(a) * 9), dy + int(cosf(a) * 9), hx, hy, ink());
        tft.fillCircle(hx, hy, 3, ink());
        tft.fillCircle(dx, dy, 2, muted());
      }
      break;
    }
    case 3: {
      float next24 = 0;
      for (int k = hi; k < d.hourCount && k < hi + 24; ++k)
        if (has(d.hours[k].precip)) next24 += d.hours[k].precip;
      rainText(v, sizeof(v), has(today.precipSum) ? today.precipSum : next24);
      valueUnit(v, rainUnit(), ix, vy);
      if (has(today.precipProb)) snprintf(s, sizeof(s), "%d%% chance today", (int)lroundf(today.precipProb));
      else { rainText(v, sizeof(v), next24); snprintf(s, sizeof(s), "%s %s next 24 h", v, rainUnit()); }
      sub(s, ix, sy, sw);
      break;
    }
    case 4: {
      if (!has(d.cur.pressure)) snprintf(v, sizeof(v), "--");
      else if (imperialUnits) snprintf(v, sizeof(v), "%.2f", d.cur.pressure * 0.02953f);
      else snprintf(v, sizeof(v), "%d", (int)lroundf(d.cur.pressure));
      bigNumber(v, ix, vy, 2, ink());
      text(imperialUnits ? "inHg" : "hPa", ix, vy + 54, 2, muted());
      const int later = min<int>(d.hourCount - 1, hi + 3);
      const float diff = has(d.hours[later].pressure) && has(hr.pressure) ? d.hours[later].pressure - hr.pressure : 0;
      sub(diff > 1 ? "Rising" : diff < -1 ? "Falling" : "Steady", x + w - 70, vy + 54, 60);
      break;
    }
    case 5: {
      if (!has(hr.vis)) { snprintf(v, sizeof(v), "--"); snprintf(s, sizeof(s), "Not available"); }
      else {
        const float km = hr.vis / 1000.0f;
        if (imperialUnits) snprintf(v, sizeof(v), km * 0.621371f < 10 ? "%.1f" : "%.0f", km * 0.621371f);
        else snprintf(v, sizeof(v), km < 10 ? "%.1f" : "%.0f", km);
        snprintf(s, sizeof(s), km >= 10 ? "Clear view" : km >= 4 ? "Moderate" : km >= 1 ? "Reduced" : "Poor");
      }
      valueUnit(v, imperialUnits ? "mi" : "km", ix, vy);
      sub(s, ix, sy, sw);
      break;
    }
    case 6: {
      const float uv = has(hr.uv) ? hr.uv : today.uvMax;
      snprintf(v, sizeof(v), has(uv) ? "%d" : "--", (int)lroundf(uv));
      bigNumber(v, ix, vy, 2, ink());
      snprintf(s, sizeof(s), "%s", WeatherData::uvText(uv));
      text(s, ix + numberWidth(v, 2) + 8, vy + 30, 2, muted());
      if (has(uv)) {
        const int bx = ix, bw = w - 20, by = y + h - 14;
        for (int k = 0; k < bw; ++k) {
          const float p = float(k) / bw;
          tft.drawFastVLine(bx + k, by, 5, p < 0.27f ? rgb(90, 200, 90) : p < 0.55f ? rgb(240, 210, 60) : p < 0.73f ? rgb(255, 150, 50) : p < 0.99f ? rgb(230, 70, 60) : rgb(170, 90, 200));
        }
        tft.fillCircle(bx + int(constrain(uv / 11.0f, 0.0f, 1.0f) * bw), by + 2, 4, ink());
      }
      break;
    }
    case 7:
      snprintf(v, sizeof(v), has(d.cur.cloud) ? "%d" : "--", (int)lroundf(d.cur.cloud));
      valueUnit(v, "%", ix, vy);
      sub(d.cur.cloud < 15 ? "Clear sky" : d.cur.cloud < 50 ? "Partly cloudy" : d.cur.cloud < 85 ? "Mostly cloudy" : "Overcast", ix, sy, sw);
      break;
    case 8: {
      drawTemp(hr.dew, ix, vy, 4, 2, 0, ink());
      sub(!has(hr.dew) ? "Not available" : hr.dew < 10 ? "Dry air" : hr.dew < 16 ? "Comfortable" : hr.dew < 21 ? "Humid" : "Oppressive", ix, sy, sw);
      break;
    }
    case 9: {
      char t[16];
      if (today.sunrise >= 0) formatLocalClock(today.sunrise, t, sizeof(t)); else snprintf(t, sizeof(t), "--");
      text("Sunrise", ix, y + 30, 2, muted());
      text(t, x + w - 10, y + 30, 2, ink(), 2);
      if (today.sunset >= 0) formatLocalClock(today.sunset, t, sizeof(t)); else snprintf(t, sizeof(t), "--");
      text("Sunset", ix, y + 56, 2, muted());
      text(t, x + w - 10, y + 56, 2, ink(), 2);
      if (today.sunrise >= 0 && today.sunset >= 0) {
        const int len = today.sunset - today.sunrise;
        snprintf(s, sizeof(s), "%dh %02dm of daylight", len / 60, len % 60);
        sub(s, ix, sy, sw);
      }
      break;
    }
  }
}

void drawFooter(const WeatherData::Data &d, const Sky &sky, int y) {
  char line[64];
  int minutes = 0;
  if (d.cur.t) minutes = int((d.cur.t % 86400) / 60);
  char clock[16];
  formatLocalClock(minutes, clock, sizeof(clock));
  snprintf(line, sizeof(line), "Updated %s local - %s", clock, d.source == WeatherData::Source::MetNorway ? "MET Norway" : "Open-Meteo");
  text(line, screenWidth() / 2, y, 2, muted(), 1);
  const int half = (screenWidth() - 3 * kPad) / 2;
  button(kPad, y + 28, half, 44, "Refresh", sky);
  button(2 * kPad + half, y + 28, half, 44, selected == 0 ? "Daylight / note" : "Remove city", sky);
  if (selected != 0) button(kPad, y + 82, screenWidth() - 2 * kPad, 44, "Daylight / note", sky);
}

void renderCity() {
  tft.setTextDatum(TL_DATUM);
  const bool ok = loadCity(selected);
  if (!ok) {
    const Sky sky = skyFor(Icon::Cloud, false);
    drawSky(sky);
    backPill(sky, "Back");
    text(WeatherCities::cities[selected].name, screenWidth() / 2, 60, 4, ink(), 1);
    drawIcon(Icon::Cloud, screenWidth() / 2, 130, 64);
    text(WifiLink::connected() ? "No forecast downloaded yet" : "Join Wi-Fi to download a forecast", screenWidth() / 2, 190, 2, ink(), 1);
    button(kPad, 230, screenWidth() - 2 * kPad, 44, queued[selected] ? "Downloading..." : "Download forecast", sky);
    return;
  }
  const WeatherData::Data &d = *data;
  const Sky sky = skyFor(WeatherData::iconFor(d.cur.code, d.cur.isDay), d.cur.isDay);
  drawSky(sky);
  const Layout L = layout(d);
  const int top = -scroll;
  const int H = screenHeight();
  drawHeader(d, sky, top);
  if (top + L.hourlyY + 122 > 0 && top + L.hourlyY < H) drawHourly(d, sky, top + L.hourlyY);
  if (top + L.dailyY + L.dailyH > 0 && top + L.dailyY < H) drawDaily(d, sky, top + L.dailyY);
  for (int i = 0; i < kTileCount; ++i) {
    const int x = kPad + (i % L.cols) * (L.tileW + kPad), y = top + L.tilesY + (i / L.cols) * (L.tileH + kPad);
    if (y + L.tileH > 0 && y < H) drawTile(d, sky, i, x, y, L.tileW, L.tileH);
  }
  if (top + L.footY < H) drawFooter(d, sky, top + L.footY);
  backPill(sky, "Back");
  if (anyQueued()) {
    card(screenWidth() - 112, 8, 104, 32, sky, 18, 16);
    text("Updating...", screenWidth() - 60, 16, 2, ink(), 1);
  }
}

void renderList() {
  tft.setTextDatum(TL_DATUM);
  if (summariesDirty) refreshSummaries();
  tft.fillScreen(C_BG);
  const int bottom = listBottom();
  for (uint8_t i = 0; i < WeatherCities::count; ++i) {
    const int y = kListTop + i * kListPitch - scroll;
    if (y + kListPitch - 8 < kListTop || y > bottom) continue;
    const Summary &s = summaries[i];
    const int w = screenWidth() - 2 * kPad, h = kListPitch - 8;
    const Sky sky = s.valid ? skyFor(WeatherData::iconFor(s.code, s.isDay), s.isDay) : Sky{rgb(40, 44, 54), rgb(54, 58, 70)};
    if (light()) cardBox(kPad, y, w, h, C_CARD, 12);
    else tft.fillRoundRect(kPad, y, w, h, 14, lerp(sky.top, sky.bottom, 1, 2));
    char name[32];
    snprintf(name, sizeof(name), "%s", WeatherCities::cities[i].name);
    tft.setTextColor(ink());
    drawFittedText(name, kPad + 12, y + 8, w - 150, 4);
    if (s.valid) {
      text(WeatherData::conditionText(s.code), kPad + 12, y + 34, 2, ink());
      drawIcon(WeatherData::iconFor(s.code, s.isDay), kPad + w - 112, y + h / 2, 38);
      drawTemp(s.temp, kPad + w - 12, y + 6, 4, 2, 2, ink());
      drawTemp(s.hi, kPad + w - 12, y + h - 24, 2, 1, 2, ink());
      text("H", kPad + w - 12 - 36, y + h - 24, 2, muted(), 2);
      drawTemp(s.lo, kPad + 12 + 26, y + h - 24, 2, 1, 0, ink());
      text("L", kPad + 12, y + h - 24, 2, muted());
    } else {
      text(status[i][0] ? status[i] : "No forecast yet - tap to download", kPad + 12, y + 44, 2, muted());
    }
    if (queued[i]) text("Updating...", kPad + w - 12, y + h - 24, 2, ink(), 2);
  }
  tft.fillRect(0, bottom, screenWidth(), screenHeight() - bottom, C_BG);
  tft.fillRect(0, 0, screenWidth(), kListTop - 2, C_BG);
  backButton(appReturn == Page::Home ? "Home" : "Back");
  headerTitle("Weather");
  const int half = (screenWidth() - 3 * kPad) / 2;
  roundedButton(kPad, screenHeight() - 50, half, 42, WeatherCities::full() ? "List full" : "Add city");
  roundedButton(2 * kPad + half, screenHeight() - 50, half, 42, anyQueued() ? "Updating..." : "Update all", C_GOOD);
}

void renderAdd() {
  pageHeader("Add city");
  tft.setTextColor(C_MUTED, C_BG);
  char line[64];
  snprintf(line, sizeof(line), "Search: %s", query);
  drawFittedText(line, 12, 54, screenWidth() - 24, 2);
  tft.setTextColor(C_TEXT, C_BG);
  if (searchPending || (!searchDone)) tft.drawString("Searching...", 12, 90, 2);
  else if (placeCount < 0) tft.drawString("Search failed. Check Wi-Fi.", 12, 90, 2);
  else if (placeCount == 0) tft.drawString("No matching places.", 12, 90, 2);
  for (int i = 0; i < placeCount; ++i) {
    const int y = 84 + i * 50;
    roundedButton(10, y, screenWidth() - 20, 46, "");
    char row[64];
    snprintf(row, sizeof(row), "%s%s%s", places[i].name, places[i].region[0] ? ", " : "", places[i].region);
    tft.setTextColor(C_TEXT, C_CARD);
    drawFittedText(row, 20, y + 5, screenWidth() - 40, 2);
    tft.setTextColor(C_MUTED, C_CARD);
    drawFittedText(places[i].country, 20, y + 25, screenWidth() - 40, 2);
  }
  roundedButton(10, screenHeight() - 50, screenWidth() - 20, 42, "Search again");
}

// ---- touch ------------------------------------------------------------------------
void startSearch() {
  if (!WifiLink::connected()) { showNotice("Join a Wi-Fi network first"); return; }
  snprintf(query, sizeof(query), "%s", editText);
  placeCount = 0;
  searchDone = false;
  searchPending = true;
  page = Page::WeatherAdd;
}
void tapAdd(int x, int y) {
  if (y < 48 && x < 100) { page = Page::Weather; return; }
  if (y >= screenHeight() - 50) { beginEditor(EditTarget::WeatherCity, Page::Weather, ""); return; }
  const int i = (y - 84) / 50;
  if (y < 84 || i < 0 || i >= placeCount) return;
  const WeatherData::Place &p = places[i];
  if (WeatherCities::full()) { showNotice("City list is full (6)"); return; }
  if (!WeatherCities::add(p.name, p.lat, p.lon, sdReady)) { showNotice("That city is already saved"); return; }
  queueDownload(WeatherCities::count - 1);
  summariesDirty = true;
  scroll = 0;
  page = Page::Weather;
  showNotice("City added; downloading forecast");
}
void tapList(int x, int y) {
  if (y < 48 && x < 100) { page = appReturn; return; }
  if (y >= screenHeight() - 50) {
    const int half = (screenWidth() - 3 * kPad) / 2;
    if (x < kPad + half + kPad / 2) {
      if (WeatherCities::full()) showNotice("City list is full (6)");
      else beginEditor(EditTarget::WeatherCity, Page::Weather, "");
    } else if (!WifiLink::connected()) showNotice("Join a Wi-Fi network first");
    else { queueAll(); showNotice("Updating all cities"); }
    return;
  }
  if (y < kListTop || y >= listBottom()) return;
  const int i = (y - kListTop + scroll) / kListPitch;
  if (i < 0 || i >= WeatherCities::count) return;
  selected = (uint8_t)i;
  hourScroll = 0;
  scroll = 0;
  loadedCity = -1;
  page = Page::WeatherCity;
  if (!summaries[i].valid && WifiLink::connected() && !queued[i] && !lowDataMode) queueDownload(i);
}
void tapCity(int x, int y) {
  if (y < 48 && x < 100) { page = Page::Weather; scroll = 0; summariesDirty = true; return; }
  const int half = (screenWidth() - 3 * kPad) / 2;
  if (!data || !data->valid || loadedCity != (int8_t)selected) {
    if (y >= 230 && y < 274) {
      if (!WifiLink::connected()) showNotice("Join a Wi-Fi network first");
      else queueDownload(selected);
    }
    return;
  }
  const Layout L = layout(*data);
  const int cy = y + scroll - L.footY;  // position inside the footer
  if (cy >= 28 && cy < 72) {
    if (x < kPad + half + kPad / 2) {
      if (!WifiLink::connected()) showNotice("Join a Wi-Fi network first");
      else { queueDownload(selected); showNotice("Updating forecast"); }
    } else if (selected == 0) { navigation.readWeatherNote(weatherNote, sizeof(weatherNote)); page = Page::Daylight; }
    else {
      for (uint8_t i = selected; i + 1 < WeatherCities::kMaxCities; ++i) {  // these follow the city's position
        queued[i] = queued[i + 1];
        memcpy(status[i], status[i + 1], sizeof(status[i]));
      }
      queued[WeatherCities::kMaxCities - 1] = false;
      status[WeatherCities::kMaxCities - 1][0] = 0;
      WeatherCities::remove(selected, sdReady);
      selected = 0;
      scroll = 0;
      summariesDirty = true;
      loadedCity = -1;
      page = Page::Weather;
      showNotice("City removed");
    }
  } else if (cy >= 82 && cy < 126 && selected != 0) { navigation.readWeatherNote(weatherNote, sizeof(weatherNote)); page = Page::Daylight; }
}
bool inHourly(int x, int y) {
  if (!data || !data->valid) return false;
  const Layout L = layout(*data);
  const int top = L.hourlyY - scroll;
  return y >= top && y < top + L.hourlyH && x >= kPad && x < screenWidth() - kPad;
}
void tap(int x, int y) {
  if (page == Page::Weather) tapList(x, y);
  else if (page == Page::WeatherCity) tapCity(x, y);
}
void press(int x, int y) {
  if (page == Page::WeatherAdd) { tapAdd(x, y); return; }
  pressing = true;
  dragging = horizontal = false;
  x0 = lastX = (int16_t)x;
  y0 = lastY = (int16_t)y;
}
// Called every touch poll. A drag scrolls (sideways inside the hourly strip); a press
// and release without movement is a tap.
void track(bool down, int x, int y) {
  if (page != Page::Weather && page != Page::WeatherCity) { pressing = false; return; }
  if (!pressing) return;
  if (down) {
    if (!dragging && (abs(x - x0) > 10 || abs(y - y0) > 10)) {
      dragging = true;
      horizontal = page == Page::WeatherCity && abs(x - x0) > abs(y - y0) && inHourly(x0, y0);
    }
    if (dragging) {
      if (horizontal) hourScroll = (int16_t)constrain(hourScroll - (x - lastX), 0, maxHourScroll());
      else scroll = (int16_t)constrain(scroll - (y - lastY), 0, maxScroll());
      if (millis() - lastDraw >= 50) { lastDraw = millis(); screenDirty = true; }
    }
    lastX = (int16_t)x;
    lastY = (int16_t)y;
  } else {
    pressing = false;
    if (dragging) screenDirty = true;
    else tap(x0, y0);
  }
}
}  // namespace wx
