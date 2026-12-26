#pragma once
// Driving screen, portrait only: icon tabs along the bottom and a simple map tab.
//
// The map is heading-up, drawn from the offline pack the same way as the Workout
// trail view. It shows the position dot, the road under the dot in blue, and the
// roads around it. When the road under the dot has a name, a box at the top left
// shows it (like a navigation app). Without a name there is no name box; the top
// left box shows speed and heading instead.
//
// Included from OfflineMapNavigator.cpp after the drivingScreen and driveDashboard
// globals and the drawing helpers.

namespace DrivingMap {

constexpr unsigned kScreen = DrivingDashboard::Screens;  // 6: the map tab (portrait only)
constexpr unsigned kRoadPoints = 96;                     // points kept of the road under the dot
constexpr float kOnRoadMeters = 30.0f;                   // nearer than this counts as on that road
constexpr float kAheadPixels = 180.0f;                   // how far from the dot the blue road is drawn

struct Ctx {
  float ux, uy, sinH, cosH, mpp, mx, my;
  int32_t clat, clon;
  uint8_t zoom;
  float roadD;
  FeatureType roadKind;
  char roadName[40];
  GeoPoint road[kRoadPoints];
  unsigned roadCount;
};
Ctx dm;

void project(const GeoPoint &p, float &x, float &y) {
  const float dx = (p.lonE6 - dm.clon) * dm.mx, dy = (p.latE6 - dm.clat) * dm.my;  // metres east / north
  x = dm.ux + (dx * dm.cosH - dy * dm.sinH) / dm.mpp;
  y = dm.uy - (dx * dm.sinH + dy * dm.cosH) / dm.mpp;
}

int clampPx(float v) { return (int)constrain(v, -4000.0f, 4000.0f); }

// A line of the given width (pixels). The caller's clip rectangle keeps it on the map.
void mapLine(float x0, float y0, float x1, float y1, int width, uint16_t color) {
  tft.drawLine(clampPx(x0), clampPx(y0), clampPx(x1), clampPx(y1), color);
  if (width <= 1) return;
  const float dx = x1 - x0, dy = y1 - y0, len = sqrtf(dx * dx + dy * dy);
  if (len < 0.5f) return;
  const float px = -dy / len, py = dx / len;
  for (int k = 1; k <= width / 2; ++k) {
    tft.drawLine(clampPx(x0 + px * k), clampPx(y0 + py * k), clampPx(x1 + px * k), clampPx(y1 + py * k), color);
    tft.drawLine(clampPx(x0 - px * k), clampPx(y0 - py * k), clampPx(x1 - px * k), clampPx(y1 - py * k), color);
  }
}

// Distance in pixels from the position dot to a segment.
float dotDistance(float ax, float ay, float bx, float by) {
  const float px = dm.ux - ax, py = dm.uy - ay, dx = bx - ax, dy = by - ay;
  const float l2 = dx * dx + dy * dy;
  float t = l2 > 0 ? (px * dx + py * dy) / l2 : 0;
  t = constrain(t, 0.0f, 1.0f);
  const float ex = px - t * dx, ey = py - t * dy;
  return sqrtf(ex * ex + ey * ey);
}

bool visitRoad(FeatureType type, uint8_t minZoom, const char *name, const GeoPoint *pts, uint16_t n,
               const FeatureGeometry &g, void *) {
  const bool road = type == FeatureType::RoadMajor || type == FeatureType::RoadMinor || type == FeatureType::Trail;
  if (!n || !road || g.kind != GeometryKind::Line || dm.zoom < minZoom) return true;
  const uint16_t color = type == FeatureType::RoadMajor ? C_MAJOR_ROAD : type == FeatureType::Trail ? C_TRAIL : C_ROAD;
  const int width = type == FeatureType::RoadMajor ? 5 : type == FeatureType::RoadMinor ? 3 : 2;
  float px = 0, py = 0, best = 1e9f;
  for (uint16_t i = 0; i < n; ++i) {
    float x, y;
    project(pts[i], x, y);
    if (i) {
      mapLine(px, py, x, y, width, color);
      best = min(best, dotDistance(px, py, x, y));
    }
    px = x; py = y;
  }
  const float d = best * dm.mpp;
  if (d < dm.roadD) {
    // Keep a copy of the nearest road so it can be drawn in blue after the scan.
    dm.roadD = d;
    dm.roadKind = type;
    snprintf(dm.roadName, sizeof(dm.roadName), "%s", name ? name : "");
    dm.roadCount = n < kRoadPoints ? n : kRoadPoints;
    memcpy(dm.road, pts, dm.roadCount * sizeof(GeoPoint));
  }
  BackgroundService::run();
  return true;
}

// The road under the dot, drawn over the grey roads, near the dot only.
void drawRoadAhead() {
  float px = 0, py = 0;
  for (unsigned i = 0; i < dm.roadCount; ++i) {
    float x, y;
    project(dm.road[i], x, y);
    if (i && dotDistance(px, py, x, y) < kAheadPixels) mapLine(px, py, x, y, 5, C_BLUE);
    px = x; py = y;
  }
}

// Tabs: the favourite screens, plus the map in portrait. Drawing and touch both use this list.
inline unsigned tabList(unsigned *shown) {
  unsigned n = 0;
  for (unsigned i = 0; i < DrivingDashboard::Screens; ++i)
    if (driveDashboard.favorites & (1u << i) || i == drivingScreen) shown[n++] = i;
  if (isPortrait()) shown[n++] = kScreen;
  if (!n) shown[n++] = 0;
  return n;
}

// Icons for the portrait tabs, drawn inside about 22 x 22 pixels centred on (cx, cy).
void drawTabIcon(unsigned screen, int cx, int cy, uint16_t ink, uint16_t back) {
  switch (screen) {
    case 0:  // speed gauge
      tft.drawCircle(cx, cy + 2, 10, ink);
      tft.drawCircle(cx, cy + 2, 9, ink);
      mapLine(cx, cy + 2, cx + 6, cy - 4, 2, ink);
      tft.fillCircle(cx, cy + 2, 2, ink);
      break;
    case 1:  // camera
      tft.fillRoundRect(cx - 10, cy - 5, 20, 15, 3, ink);
      tft.fillRect(cx - 4, cy - 9, 8, 5, ink);
      tft.fillCircle(cx, cy + 2, 4, back);
      break;
    case 2:  // trip: a route from start to end
      tft.fillCircle(cx - 8, cy + 8, 3, ink);
      tft.fillCircle(cx + 8, cy - 8, 3, ink);
      mapLine(cx - 8, cy + 8, cx + 2, cy + 8, 2, ink);
      mapLine(cx + 2, cy + 8, cx + 2, cy - 8, 2, ink);
      mapLine(cx + 2, cy - 8, cx + 8, cy - 8, 2, ink);
      break;
    case 3:  // radar
      tft.drawCircle(cx, cy, 10, ink);
      tft.drawCircle(cx, cy, 5, ink);
      mapLine(cx, cy, cx + 7, cy - 7, 2, ink);
      tft.fillCircle(cx, cy, 2, ink);
      break;
    case 4:  // ahead: an up arrow
      tft.fillTriangle(cx, cy - 10, cx - 9, cy + 1, cx + 9, cy + 1, ink);
      tft.fillRect(cx - 3, cy, 6, 10, ink);
      break;
    case 5:  // mine: four squares
      tft.fillRoundRect(cx - 9, cy - 9, 8, 8, 2, ink);
      tft.fillRoundRect(cx + 1, cy - 9, 8, 8, 2, ink);
      tft.fillRoundRect(cx - 9, cy + 1, 8, 8, 2, ink);
      tft.fillRoundRect(cx + 1, cy + 1, 8, 8, 2, ink);
      break;
    default:  // map: a folded map
      tft.drawRect(cx - 10, cy - 8, 20, 16, ink);
      tft.drawRect(cx - 9, cy - 7, 18, 14, ink);
      tft.drawFastVLine(cx - 3, cy - 8, 16, ink);
      tft.drawFastVLine(cx + 4, cy - 8, 16, ink);
      break;
  }
}

// Bottom tabs. In portrait they are icons only, with the map tab added. In landscape they keep their names.
void drawTabs(int w, int footer) {
  static const char *names[] = {"Speed", "Cameras", "Trip", "Radar", "Ahead", "Mine"};
  unsigned shown[DrivingDashboard::Screens + 1];
  const unsigned n = tabList(shown);
  const int tw = (w - 16) / (int)n;
  const bool portrait = isPortrait();
  for (unsigned t = 0; t < n; ++t) {
    const unsigned s = shown[t];
    const bool on = s == (unsigned)drivingScreen;
    const int x = 8 + (int)t * tw, bw = tw - 4;
    const uint16_t fill = on ? C_BLUE : C_CARD;
    if (portrait) {
      cardBox(x, footer, bw, 48, fill);
      drawTabIcon(s, x + bw / 2, footer + 24, inkOn(fill), fill);
    } else {
      roundedButton(x, footer, bw, 48, s == kScreen ? "Map" : names[s], fill);
    }
  }
}

// The map tab. The area is a rounded box between the top bar and the tabs.
void render(int w, int top, int footer) {
  const int x0 = 8, y0 = top, aw = w - 16, ah = footer - top - 8;
  tft.fillRoundRect(x0, y0, aw, ah, 10, C_LINE);
  tft.fillRoundRect(x0 + 1, y0 + 1, aw - 2, ah - 2, 9, C_LAND);
  tft.setTextColor(C_MUTED, C_LAND);
  if (!gpsHasFix || gpsPositionRejected) {
    tft.drawCentreString("Waiting for GPS...", x0 + aw / 2, y0 + ah / 2 - 8, 2);
    return;
  }
  if (!sdReady) {
    tft.drawCentreString("Insert the SD card to see roads", x0 + aw / 2, y0 + ah / 2 - 8, 2);
    return;
  }
  const float speed = freshGpsSpeedKmph(), course = freshGpsCourseDegrees();
  const bool moving = isfinite(speed) && speed >= 3 && isfinite(course);
  dm.ux = x0 + aw / 2.0f;
  dm.uy = y0 + ah * 0.62f;
  dm.mpp = 3.0f;   // about 0.9 km across, the same scale as the trail view
  dm.zoom = 5;
  dm.clat = lastGpsPoint.latE6;
  dm.clon = lastGpsPoint.lonE6;
  dm.my = 1e-6f * 111132.0f;
  dm.mx = 1e-6f * 111320.0f * cosf(dm.clat * 1e-6f * 0.017453293f);
  const float th = (moving ? course : 0.0f) * 0.017453293f;  // heading up while moving, north up otherwise
  dm.sinH = sinf(th);
  dm.cosH = cosf(th);
  dm.roadD = 1e9f;
  dm.roadKind = FeatureType::RoadMinor;
  dm.roadName[0] = 0;
  dm.roadCount = 0;

  tft.setClipRect(x0 + 1, y0 + 1, aw - 2, ah - 2);
  MapView view{{dm.clat, dm.clon}, dm.mpp};
  LayerSettings layers;
  layers.contours = false; layers.streetNames = true; layers.trails = true; layers.riverNames = false;
  layers.water = false; layers.countyLines = false; layers.mountains = false; layers.summits = false;
  layers.parks = false; layers.railways = false; layers.buildings = false; layers.hazards = false;
  const uint16_t span = (uint16_t)(max(aw, ah) * 1.8f);  // big enough to cover the rotated pane
  MapStore::frameDeadline = millis() + 300;
  const bool haveMap = maps.visitVisible(view, layers, visitRoad, nullptr, span, span, dm.zoom, mapQuality, false);
  MapStore::frameDeadline = 0;
  if (dm.roadCount >= 2 && dm.roadD < kOnRoadMeters) drawRoadAhead();
  // Position dot, with an arrow ahead while moving.
  const int ux = (int)dm.ux, uy = (int)dm.uy;
  if (moving) tft.fillTriangle(ux, uy - 20, ux - 7, uy - 8, ux + 7, uy - 8, C_BLUE);
  tft.fillCircle(ux, uy, 10, 0xFFFF);
  tft.fillCircle(ux, uy, 7, C_BLUE);
  tft.clearClipRect();

  if (!haveMap) {
    tft.setTextColor(C_MUTED, C_LAND);
    tft.drawCentreString("No map data here", x0 + aw / 2, y0 + ah - 18, 1);
  }
  // Top left box: the road name when the road has one, otherwise speed and heading.
  const int bx = x0 + 8, by = y0 + 8;
  if (dm.roadD < kOnRoadMeters && dm.roadName[0]) {
    const char *kind = dm.roadKind == FeatureType::Trail ? "TRAIL" : "ROAD";
    const int bw = constrain(tft.textWidth(dm.roadName, 2) + 24, 120, aw - 16);
    cardBox(bx, by, bw, 42, C_CARD);
    tft.setTextColor(C_MUTED, C_CARD);
    tft.drawString(kind, bx + 10, by + 5, 1);
    tft.setTextColor(C_TEXT, C_CARD);
    drawFittedText(dm.roadName, bx + 10, by + 20, bw - 20, 2);
  } else {
    static const char *dirs[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
    char value[40];
    char speedText[20];
    if (isfinite(speed)) snprintf(speedText, sizeof(speedText), "%.0f %s", imperialUnits ? speed / 1.609344f : speed, imperialUnits ? "mph" : "km/h");
    else snprintf(speedText, sizeof(speedText), "-- %s", imperialUnits ? "mph" : "km/h");
    if (moving) snprintf(value, sizeof(value), "%s  %s", speedText, dirs[(int)((course + 22.5f) / 45.0f) & 7]);
    else snprintf(value, sizeof(value), "%s", speedText);
    const int bw = constrain(tft.textWidth(value, 2) + 24, 120, aw - 16);
    cardBox(bx, by, bw, 42, C_CARD);
    tft.setTextColor(C_MUTED, C_CARD);
    tft.drawString("SPEED", bx + 10, by + 5, 1);
    tft.setTextColor(C_TEXT, C_CARD);
    drawFittedText(value, bx + 10, by + 20, bw - 20, 2);
  }
}

}  // namespace DrivingMap
