// Bike app: the ride map.
//
// Drawing the map from the card takes too long to do for every frame, so it is drawn once, north up and
// larger than the screen, into a picture in PSRAM. Each frame then only turns, scales and shifts that
// picture, which keeps panning, zooming and turning smooth. When you get near the edge of the picture or
// change the zoom, the next one is drawn beside it, a small square per loop pass, and then swapped in.
//
// Included from OfflineMapNavigator.cpp after BikeTrails.h.
#pragma once

namespace bike {

// Rounds to the nearest colour the display has; cutting off instead turns the light greys pink.
constexpr uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) { return ((r * 31 + 127) / 255) << 11 | ((g * 63 + 127) / 255) << 5 | (b * 31 + 127) / 255; }
constexpr uint16_t cLand = rgb(0xF4, 0xF1, 0xE7), cPark = rgb(0xD2, 0xE7, 0xC9), cWater = rgb(0xA8, 0xD5, 0xF5);
constexpr uint16_t cContour = rgb(0xDD, 0xD9, 0xC4), cRoad = rgb(0xBF, 0xC7, 0xD1), cMajor = rgb(0xA6, 0xB1, 0xC0), cPath = rgb(0x8D, 0x96, 0x9F);

constexpr int kSide = 720;            // picture size, pixels
constexpr int kCell = 180;            // it is drawn in squares of this size
constexpr int kCells = kSide / kCell;
constexpr int kLabels = 40;
constexpr float kZooms[] = {0.7f, 1.0f, 1.5f, 2.2f, 3.3f, 5.0f, 7.5f, 11.0f, 17.0f};  // metres per pixel
constexpr uint8_t kZoomCount = sizeof(kZooms) / sizeof(kZooms[0]);

struct Label { GeoPoint at; char text[28]; };
struct Picture {
  lgfx::LGFX_Sprite sprite;
  GeoPoint center{};
  float mpp = 0;
  bool valid = false;   // something is drawn in it
  Label labels[kLabels];
  uint8_t labelCount = 0;
};
Picture pictures[2];
uint8_t shown = 0;          // the picture on screen
bool drawing = false;       // pictures[drawTo] is being drawn
uint8_t drawTo = 0, drawCell = 0;
uint16_t drawTile = 0;
bool mapMemory = false, twoPictures = false;

// ---- the view ------------------------------------------------------------------------------------
// `at` is the place shown at pixel (ax, ay); the map is turned so that `turn` degrees points up.
struct View { GeoPoint at; float ax, ay, mpp, sinT, cosT, mx; int w, h; } vw;
constexpr float kMy = 0.11132f;  // metres per E6 degree of latitude
void setView(const GeoPoint &at, float ax, float ay, float mpp, float turn, int w, int h) {
  vw.at = at; vw.ax = ax; vw.ay = ay; vw.mpp = mpp; vw.w = w; vw.h = h;
  vw.sinT = sinf(turn * 0.017453293f); vw.cosT = cosf(turn * 0.017453293f);
  vw.mx = kMy * cosf(at.latE6 * 1e-6f * 0.017453293f);
}
void toScreen(const GeoPoint &p, float &x, float &y) {
  const float e = (p.lonE6 - vw.at.lonE6) * vw.mx, n = (p.latE6 - vw.at.latE6) * kMy;
  x = vw.ax + (e * vw.cosT - n * vw.sinT) / vw.mpp;
  y = vw.ay - (e * vw.sinT + n * vw.cosT) / vw.mpp;
}
GeoPoint fromScreen(float x, float y) {
  const float ex = (x - vw.ax) * vw.mpp, up = (vw.ay - y) * vw.mpp;
  const float e = ex * vw.cosT + up * vw.sinT, n = up * vw.cosT - ex * vw.sinT;
  return GeoPoint{vw.at.latE6 + (int32_t)(n / kMy), vw.at.lonE6 + (int32_t)(e / vw.mx)};
}

// ---- drawing a picture ------------------------------------------------------------------------------
struct { Picture *p; float mx; int x0, y0; uint16_t fill; float dash; } dc;
void toCell(const GeoPoint &g, float &x, float &y) {  // pixels from the square's top left corner
  x = kSide / 2 + (g.lonE6 - dc.p->center.lonE6) * dc.mx / dc.p->mpp - dc.x0;
  y = kSide / 2 - (g.latE6 - dc.p->center.latE6) * kMy / dc.p->mpp - dc.y0;
}
int px(float v) { return (int)lroundf(constrain(v, -8000.0f, 8000.0f)); }
void cellSpan(int16_t x, int16_t y, int16_t n, void *) { dc.p->sprite.drawFastHLine(dc.x0 + x, dc.y0 + y, n, dc.fill); }
void cellLine(float x0, float y0, float x1, float y1, int width, uint16_t c) {
  const float pad = 6;
  if (max(x0, x1) < -pad || max(y0, y1) < -pad || min(x0, x1) > kCell + pad || min(y0, y1) > kCell + pad) return;
  auto &s = dc.p->sprite;
  const int ax = px(x0) + dc.x0, ay = px(y0) + dc.y0, bx = px(x1) + dc.x0, by = px(y1) + dc.y0;
  s.drawLine(ax, ay, bx, by, c);
  const bool flat = fabsf(x1 - x0) >= fabsf(y1 - y0);  // widen across the line
  for (int k = 1; k < width; ++k) {
    const int o = k & 1 ? (k + 1) / 2 : -k / 2;
    s.drawLine(ax + (flat ? 0 : o), ay + (flat ? o : 0), bx + (flat ? 0 : o), by + (flat ? o : 0), c);
  }
}
void dashedLine(float x0, float y0, float x1, float y1, int width, uint16_t c) {
  constexpr float kOn = 5, kPeriod = 8;
  const float len = sqrtf((x1 - x0) * (x1 - x0) + (y1 - y0) * (y1 - y0));
  if (len < 0.01f) return;
  const float pad = 6;
  if (max(x0, x1) < -pad || max(y0, y1) < -pad || min(x0, x1) > kCell + pad || min(y0, y1) > kCell + pad) { dc.dash = fmodf(dc.dash + len, kPeriod); return; }
  for (float at = 0; at < len;) {
    const float phase = fmodf(dc.dash, kPeriod);
    const float run = min(len - at, (phase < kOn ? kOn : kPeriod) - phase + 0.01f);
    if (phase < kOn) cellLine(x0 + (x1 - x0) * at / len, y0 + (y1 - y0) * at / len, x0 + (x1 - x0) * (at + run) / len, y0 + (y1 - y0) * (at + run) / len, width, c);
    at += run; dc.dash += run;
  }
  dc.dash = fmodf(dc.dash, kPeriod);
}
void addLabel(const char *name, const GeoPoint &at) {
  Picture &p = *dc.p;
  if (!name[0] || p.labelCount >= kLabels || strlen(name) >= sizeof(Label::text)) return;
  for (uint8_t i = 0; i < p.labelCount; ++i)
    if (!strcmp(p.labels[i].text, name) && trails::meters(p.labels[i].at.latE6, p.labels[i].at.lonE6, at.latE6, at.lonE6) < 320 * p.mpp) return;
  Label &l = p.labels[p.labelCount++];
  l.at = at;
  snprintf(l.text, sizeof(l.text), "%s", name);
}
bool drawVisit(FeatureType type, uint8_t, const char *name, const GeoPoint *pts, uint16_t n, const FeatureGeometry &g, void *) {
  const float mpp = dc.p->mpp;
  if (g.kind == GeometryKind::Polygon) {
    if (type != FeatureType::Water && type != FeatureType::Park) return true;
    if (g.flags & FeatureStart) {
      float l, t, r, b;
      toCell(GeoPoint{g.maxLatE6, g.minLonE6}, l, t);
      toCell(GeoPoint{g.minLatE6, g.maxLonE6}, r, b);
      polygonFill.begin(kCell, kCell, px(l), px(t), px(r), px(b));
      dc.fill = type == FeatureType::Water ? cWater : cPark;
    }
    float ax = 0, ay = 0;
    for (uint16_t i = 0; i < n; ++i) {
      float x, y;
      toCell(pts[i], x, y);
      if (i) polygonFill.addEdge(ax, ay, x, y);
      ax = x; ay = y;
    }
    if (g.flags & FeatureEnd) polygonFill.finish(cellSpan, nullptr);
    return true;
  }
  if (g.kind != GeometryKind::Line) return true;
  int width = 1;
  uint16_t color = cContour;
  switch (type) {
    case FeatureType::RoadMajor: width = mpp < 4 ? 4 : 2; color = cMajor; break;
    case FeatureType::RoadMinor: width = mpp < 1.8f ? 3 : mpp < 6 ? 2 : 1; color = cRoad; break;
    case FeatureType::Trail: width = mpp < 6 ? 2 : 1; color = cPath; break;
    case FeatureType::River: width = 2; color = cWater; break;
    case FeatureType::Contour: break;
    default: return true;
  }
  if (g.flags & FeatureStart) dc.dash = 0;
  float ax = 0, ay = 0;
  bool inside = false;
  for (uint16_t i = 0; i < n; ++i) {
    float x, y;
    toCell(pts[i], x, y);
    if (i) type == FeatureType::Trail ? dashedLine(ax, ay, x, y, width, color) : cellLine(ax, ay, x, y, width, color);
    if (!inside && x >= 0 && y >= 0 && x < kCell && y < kCell && type != FeatureType::Contour) {
      inside = true;
      if (i || n == 1) addLabel(name, pts[i]);
    }
    ax = x; ay = y;
  }
  return true;
}

bool openMap() {
  if (mapMemory) return true;
  for (int i = 0; i < 2; ++i) {
    pictures[i].valid = false;
    pictures[i].sprite.setPsram(true);
    pictures[i].sprite.setColorDepth(16);
    // Keep 1 MB of PSRAM free for everything else.
    const bool room = heap_caps_get_free_size(MALLOC_CAP_SPIRAM) > kSide * kSide * 2 + 1024UL * 1024;
    const bool ok = room && pictures[i].sprite.createSprite(kSide, kSide) != nullptr;
    if (!i) mapMemory = ok; else twoPictures = ok;
    if (!ok) break;
  }
  shown = 0; drawing = false;
  return mapMemory;
}
void closeMap() {
  if (!mapMemory) return;
  for (Picture &p : pictures) { p.sprite.deleteSprite(); p.valid = false; }
  mapMemory = twoPictures = drawing = false;
}
// Starts a new picture when the one on screen no longer covers the view well.
void checkPicture(float mpp) {
  if (!mapMemory || !tilesReady) return;
  const GeoPoint middle = fromScreen(vw.w / 2.0f, vw.h / 2.0f);
  const float reach = sqrtf((float)vw.w * vw.w + (float)vw.h * vw.h) / 2;  // pixels from the middle to a corner
  const float spare = max(20.0f, (kSide / 2 - reach) * 0.6f);
  auto fits = [&](const Picture &p) { return p.mpp == mpp && trails::meters(p.center.latE6, p.center.lonE6, middle.latE6, middle.lonE6) < spare * mpp; };
  if (drawing ? fits(pictures[drawTo]) : pictures[shown].valid && fits(pictures[shown])) return;
  drawTo = twoPictures && pictures[shown].valid ? 1 - shown : shown;
  Picture &p = pictures[drawTo];
  if (!p.valid || drawTo == shown) p.sprite.fillScreen(cLand);
  p.center = middle; p.mpp = mpp; p.valid = false; p.labelCount = 0;
  drawing = true; drawCell = 0; drawTile = 0;
}
// Draws for about `budgetMs`. Returns true when the screen should be redrawn.
bool stepPicture(uint32_t budgetMs) {
  if (!drawing) return false;
  static const uint8_t order[kCells * kCells] = {5, 6, 9, 10, 1, 2, 4, 7, 8, 11, 13, 14, 0, 3, 12, 15};  // middle first
  const uint32_t t0 = millis();
  Picture &p = pictures[drawTo];
  dc.p = &p;
  dc.mx = kMy * cosf(p.center.latE6 * 1e-6f * 0.017453293f);
  LayerSettings l;
  l.contours = p.mpp < 9; l.streetNames = l.riverNames = l.water = l.parks = l.trails = true;
  l.countyLines = l.mountains = l.summits = l.railways = l.buildings = l.hazards = false;
  const uint8_t zoom = p.mpp < 3.4f ? 6 : p.mpp < 8 ? 4 : 3, quality = p.mpp < 2.5f ? 100 : 50;
  while (drawCell < kCells * kCells) {
    const int cell = order[drawCell];
    dc.x0 = cell % kCells * kCell; dc.y0 = cell / kCells * kCell;
    p.sprite.setClipRect(dc.x0, dc.y0, kCell, kCell);
    if (!drawTile) p.sprite.fillRect(dc.x0, dc.y0, kCell, kCell, cLand);
    // The square on the ground, a little larger so that lines on its edge are complete.
    const float west = (dc.x0 - kSide / 2 - 6) * p.mpp / dc.mx, north = (kSide / 2 - dc.y0 + 6) * p.mpp / kMy;
    const int32_t minLon = p.center.lonE6 + (int32_t)west, maxLat = p.center.latE6 + (int32_t)north;
    const int32_t maxLon = minLon + (int32_t)((kCell + 12) * p.mpp / dc.mx), minLat = maxLat - (int32_t)((kCell + 12) * p.mpp / kMy);
    while (drawTile < tileCount) {
      const Tile &t = D->tiles[drawTile++];
      const int32_t a = max(minLat, t.minLat + 10), b = max(minLon, t.minLon + 10), c = min(maxLat, t.maxLat - 10), d = min(maxLon, t.maxLon - 10);
      if (a >= c || b >= d) continue;
      visitArea(a, b, c, d, l, zoom, quality, drawVisit);
      if (millis() - t0 >= budgetMs) { p.sprite.clearClipRect(); return false; }
    }
    drawTile = 0; ++drawCell;
    // Before there is any map on screen, show each square as it is ready.
    if (drawTo == shown) { p.valid = true; p.sprite.clearClipRect(); if (millis() - t0 >= budgetMs) return true; }
  }
  p.sprite.clearClipRect();
  p.valid = true; drawing = false; shown = drawTo;
  return true;
}

// ---- drawing the frame ----------------------------------------------------------------------------------
void drawPicture() {
  tft.fillRect(0, 0, vw.w, vw.h, cLand);
  Picture &p = pictures[shown];
  if (!mapMemory || !p.valid) return;
  float x, y;
  toScreen(p.center, x, y);
  const float turn = atan2f(vw.sinT, vw.cosT) * 57.29578f, scale = p.mpp / vw.mpp;
  p.sprite.pushRotateZoom(&tft, x, y + tft.contentOffset(), -turn, scale, scale);
}
// A line on the ground over the map; points closer than a few pixels are skipped.
void drawGround(const GeoPoint *pts, uint16_t n, float radius, uint16_t color) {
  float ax = 0, ay = 0;
  bool have = false;
  for (uint16_t i = 0; i < n; ++i) {
    if (isBreak(pts[i])) { have = false; continue; }
    float x, y;
    toScreen(pts[i], x, y);
    if (have) {
      const bool last = i + 1 == n || isBreak(pts[i + 1]);
      if (!last && fabsf(x - ax) + fabsf(y - ay) < 5) continue;
      const float pad = radius + 2;
      if (!(max(x, ax) < -pad || max(y, ay) < -pad || min(x, ax) > vw.w + pad || min(y, ay) > vw.h + pad)) {
        // Cut far-away ends so that a long leg does not cost time off screen.
        float x0 = ax, y0 = ay, x1 = x, y1 = y;
        const float lo = -60, hx = vw.w + 60, hy = vw.h + 60;
        auto cut = [&](float &u, float &v, float ou, float ov) {
          if (u < lo) { v += (ov - v) * (lo - u) / (ou - u); u = lo; } else if (u > hx) { v += (ov - v) * (hx - u) / (ou - u); u = hx; }
          if (v < lo) { u += (ou - u) * (lo - v) / (ov - v); v = lo; } else if (v > hy) { u += (ou - u) * (hy - v) / (ov - v); v = hy; }
        };
        cut(x0, y0, x, y); cut(x1, y1, ax, ay);
        if (max(x0, x1) >= lo - 1 && min(x0, x1) <= hx + 1) meshui::line(px(x0), px(y0), px(x1), px(y1), radius, color);
      }
    }
    ax = x; ay = y; have = true;
  }
}

}  // namespace bike
