#pragma once
// Trails app: screens and touch. The data side is in TrailsCore.h.
//
//   Page::Trails     the list: search on top, favorites and nearby trails first. Each row has the
//                    activity icon, the name, a workout button and a green go button (enter icon).
//   Page::TrailView  a light map: the trail, nearby roads and trails, and your dot. It follows you;
//                    drag to pan (that stops following), +/- to zoom, the arrow button toggles following.
//   Page::TrailEdit  rename, favorite, activity, view, workout, save (map trails) and delete.
// Colours come from the shared palette.
//
// Included from OfflineMapNavigator.cpp after WorkoutUI.h and before the render and touch code.

namespace trails {

// ---- state ---------------------------------------------------------------------------------
uint8_t listOffset = 0;
char query[24] = "";
int16_t sel = -1;                 // entry shown on the edit page: saved index, 100 + map-trail index, or 200 + folder id
struct Item { int16_t code; uint8_t kind, fid; };  // kind 0 = a trail (fid: its folder, 0 = none), 1 = a folder header (fid)
Item items[kMax + kOsmMax + kFolders + 2];
uint8_t orderN = 0;
bool scanHide = false;
GeoPoint userPos{};
bool haveUser = false;
Page viewReturn = Page::Trails;
GeoPoint lastScanAt{};
bool scanned = false;

// ---- colours -------------------------------------------------------------------------------
// The app's shared palette (applyTheme): white cards, green for go, blue for a workout, amber folders.
uint16_t cRow() { return C_CARD; }
uint16_t cFolder() { return C_NEUTRAL; }
uint16_t cFolderIcon() { return theme == 2 ? C_MUTED : C_ACCENT; }
uint16_t cMapBg() { return C_LAND; }

// ---- the list --------------------------------------------------------------------------------
const Trail *entry(int code) {
  if (!P || code >= 200) return nullptr;
  if (code >= 100) return code - 100 < osmCount ? &P->osm[code - 100] : nullptr;
  return code >= 0 && code < savedCount ? &P->saved[code] : nullptr;
}
Trail *entryMut(int code) { return const_cast<Trail *>(entry(code)); }
float bboxMeters(const Trail &t, const GeoPoint &p) {
  const int32_t dLat = max<int32_t>(max<int32_t>(t.minLat - p.latE6, 0), p.latE6 - t.maxLat);
  const int32_t dLon = max<int32_t>(max<int32_t>(t.minLon - p.lonE6, 0), p.lonE6 - t.maxLon);
  const float my = 0.11132f, mx = 0.11132f * cosf(p.latE6 * 1e-6f * 0.017453293f);
  return sqrtf((dLat * my) * (dLat * my) + (dLon * mx) * (dLon * mx));
}
bool matches(const Trail &t) {
  if (!query[0]) return true;
  char a[30], b[24];
  size_t i = 0;
  for (; t.name[i] && i + 1 < sizeof(a); ++i) a[i] = tolower((unsigned char)t.name[i]);
  a[i] = 0;
  for (i = 0; query[i] && i + 1 < sizeof(b); ++i) b[i] = tolower((unsigned char)query[i]);
  b[i] = 0;
  return strstr(a, b) != nullptr;
}
// ---- ordering ----------------------------------------------------------------------------------
// Main list: favorite folders, then trails not in a folder (favorites, within 10 km nearest first, the
// rest by name), then your other folders by name, then Roads at the bottom. A folder shows its trails
// only when it is open. While searching, every match is listed flat.
struct Key { uint16_t code; uint8_t group; float away; };
bool keyBefore(const Key &a, const Key &b) {
  if (a.group != b.group) return a.group < b.group;
  if (a.group == 2) return strcasecmp(entry(a.code)->name, entry(b.code)->name) < 0;
  return a.away < b.away;
}
void sortKeys(Key *keys, uint8_t n) {  // insertion sort
  for (uint8_t i = 1; i < n; ++i) {
    const Key k = keys[i];
    int j = i - 1;
    while (j >= 0 && keyBefore(k, keys[j])) { keys[j + 1] = keys[j]; --j; }
    keys[j + 1] = k;
  }
}
bool hidden(const Trail &t) { return trailsHideRoads && folderOf(t) == kRoads; }
// Collects the trails in folder `only` (0 = none, -1 = all), nearest and favorites first.
uint8_t collect(Key *keys, int only, bool useQuery) {
  uint8_t n = 0;
  for (int code = 0; code < kMax + kOsmMax; ++code) {
    const int c = code < kMax ? code : 100 + (code - kMax);
    Trail *t = entryMut(c);
    if (!t || hidden(*t) || (useQuery && !matches(*t)) || (only >= 0 && folderOf(*t) != only)) continue;
    t->away = haveUser ? bboxMeters(*t, userPos) : -1;
    Key k{(uint16_t)c, 2, t->away};
    if (!t->osm && t->fav) k.group = 0;
    else if (t->away >= 0 && t->away <= kNearbyMeters) k.group = 1;
    keys[n++] = k;
  }
  sortKeys(keys, n);
  return n;
}
uint8_t countIn(uint8_t fid) {
  uint8_t n = 0;
  for (uint8_t i = 0; i < savedCount; ++i) if (P->saved[i].folder == fid) ++n;
  for (uint8_t i = 0; i < osmCount; ++i) if (fid == kRoads && P->osm[i].road) ++n;
  return n;
}
void push(int code, uint8_t kind, uint8_t fid) {
  if (orderN < sizeof(items) / sizeof(items[0])) items[orderN++] = Item{(int16_t)code, kind, fid};
}
void emitFolder(uint8_t fid) {
  push(fid, 1, fid);
  if (!(fid == kRoads ? roadsOpen : folderOpen[fid])) return;
  static Key keys[kMax + kOsmMax];
  const uint8_t n = collect(keys, fid, false);
  for (uint8_t i = 0; i < n; ++i) push(keys[i].code, 0, fid);
}
void buildOrder() {
  haveUser = gpsHasFix || hasAcceptedGpsPoint;
  userPos = displayedPosition();
  orderN = 0;
  static Key keys[kMax + kOsmMax];
  if (query[0]) {
    const uint8_t n = collect(keys, -1, true);
    for (uint8_t i = 0; i < n; ++i) push(keys[i].code, 0, 0);
    return;
  }
  uint8_t byName[kFolders];
  uint8_t m = 0;
  for (uint8_t i = 0; i < kFolders; ++i) if (P->folders[i].id) byName[m++] = P->folders[i].id;
  for (uint8_t i = 1; i < m; ++i) {
    const uint8_t id = byName[i];
    int j = i - 1;
    while (j >= 0 && strcasecmp(folderById(id)->name, folderById(byName[j])->name) < 0) { byName[j + 1] = byName[j]; --j; }
    byName[j + 1] = id;
  }
  for (uint8_t i = 0; i < m; ++i) if (folderById(byName[i])->fav) emitFolder(byName[i]);
  const uint8_t n = collect(keys, 0, false);
  for (uint8_t i = 0; i < n; ++i) push(keys[i].code, 0, 0);
  for (uint8_t i = 0; i < m; ++i) if (!folderById(byName[i])->fav) emitFolder(byName[i]);
  if (!trailsHideRoads && countIn(kRoads)) emitFolder(kRoads);
}
void rescanIfMoved() {
  const GeoPoint here = displayedPosition();
  if (scanned && scanHide == trailsHideRoads && meters(lastScanAt.latE6, lastScanAt.lonE6, here.latE6, here.lonE6) < 500) return;
  scanOsm(here);
  lastScanAt = here;
  scanned = true;
  scanHide = trailsHideRoads;
}
void open() {
  init();
  appReturn = Page::Home;
  if (!indexLoaded) loadIndex();
  importArchives();
  rescanIfMoved();
  listOffset = 0;

  page = Page::Trails;
  screenDirty = true;
}

// Layout shared by drawing and touch, so they cannot drift apart.
struct ListGeo { int top, rowH, rows, banner; };
ListGeo listGeo() {
  ListGeo g;
  g.banner = recording ? 34 : 0;
  g.top = 88 + g.banner;
  g.rowH = gloveControls ? 62 : 54;
  g.rows = max(1, (screenHeight() - g.top - (scrollLists ? 14 : 52)) / g.rowH);
  return g;
}

// ---- icons -----------------------------------------------------------------------------------
void drawEnterIcon(int cx, int cy, int s, uint16_t ink) {
  const int r = s / 3, yh = cy + r / 3;
  for (int d = -1; d <= 1; ++d) {
    tft.drawLine(cx + r + d, cy - r, cx + r + d, yh, ink);
    tft.drawLine(cx - r + 2, yh + d, cx + r, yh + d, ink);
  }
  tft.fillTriangle(cx - r - 4, yh, cx - r + 6, yh - 7, cx - r + 6, yh + 7, ink);
}
void drawStar(int cx, int cy, int r, uint16_t c) {
  tft.fillTriangle(cx, cy - r, cx - r, cy + r / 2, cx + r, cy + r / 2, c);
  tft.fillTriangle(cx, cy + r, cx - r, cy - r / 2, cx + r, cy - r / 2, c);
}
void drawBandOnly(const char *title, const char *back) {
  tft.fillRect(0, 0, screenWidth(), 44, C_BG);
  backButton(back);
  headerTitle(title);
}
void drawBand(const char *title, const char *back) {
  tft.fillScreen(C_BG);
  drawBandOnly(title, back);
}
void formatLength(uint32_t m, char *out, size_t n) { formatDistance((float)m, out, n); }
void subText(const Trail &t, char *out, size_t n) {
  char len[16], away[16];
  formatLength(t.meters, len, sizeof(len));
  if (t.away >= 0 && t.away < 100000) {
    if (t.away < 40) snprintf(away, sizeof(away), "here");
    else { char d[16]; formatDistance(t.away, d, sizeof(d)); snprintf(away, sizeof(away), "%s away", d); }
    snprintf(out, n, "%s  -  %s%s", len, away, t.osm ? "  -  map" : "");
  } else snprintf(out, n, "%s%s", len, t.osm ? "  -  map" : "");
}

// ---- list screen ---------------------------------------------------------------------------------
void drawFolderIcon(int x, int y, int w, uint16_t c) {
  tft.fillRoundRect(x, y + 5, w, w * 3 / 4, 3, c);
  tft.fillRoundRect(x, y, w * 2 / 5, 8, 2, c);
}
// A folder header: chevron, folder icon, name, count, and (your folders only) a "..." button.
void drawFolderRow(int y, int h, uint8_t fid) {
  const int W = screenWidth();
  const bool roads = fid == kRoads;
  const Folder *f = folderById(fid);
  if (!roads && !f) return;
  const bool open = roads ? roadsOpen : folderOpen[fid];
  cardBox(8, y, W - 16, h - 4, cFolder());
  const int cy = y + (h - 4) / 2;
  if (open) tft.fillTriangle(16, cy - 3, 28, cy - 3, 22, cy + 4, C_MUTED);
  else tft.fillTriangle(19, cy - 6, 19, cy + 6, 26, cy, C_MUTED);
  drawFolderIcon(36, cy - 12, 30, roads ? C_MUTED : cFolderIcon());
  const int btn = max(40, h - 12), bx = W - 14 - btn;
  const int textX = 76, textW = (roads ? W - 20 : bx - 6) - textX;
  tft.setTextColor(C_TEXT, cFolder());
  drawFittedText(roads ? "Roads" : f->name, textX, y + 6, textW, 2);
  char sub[40];
  const uint8_t n = countIn(fid);
  snprintf(sub, sizeof(sub), "%u trail%s%s", n, n == 1 ? "" : "s", roads ? "  -  map streets" : "");
  tft.setTextColor(C_MUTED, cFolder());
  int sx = textX;
  if (!roads && f->fav) { drawStar(textX + 5, y + h - 20, 5, rgb(240, 190, 30)); sx += 14; }
  drawFittedText(sub, sx, y + h - 24, textW - (sx - textX), 1);
  if (!roads) {
    const int by = y + (h - 4 - btn) / 2;
    cardBox(bx, by, btn, btn, cRow());
    for (int d = -1; d <= 1; ++d) tft.fillCircle(bx + btn / 2 + d * 8, by + btn / 2, 2, C_TEXT);
  }
}
void drawRow(int y, int h, const Trail &t, int ind) {
  const int W = screenWidth();
  cardBox(8 + ind, y, W - 16 - ind, h - 4, cRow());
  const int tile = h - 14, size = max(40, tile - 4);
  wo::typeTile(14 + ind, y + (h - 4 - size) / 2, size, workoutType(t.act));
  const int btn = max(40, h - 12);
  const int goX = W - 14 - btn, woX = goX - 6 - btn, by = y + (h - 4 - btn) / 2;
  const int textX = 14 + ind + size + 8, textW = woX - textX - 6;
  tft.setTextColor(C_TEXT, cRow());
  drawFittedText(t.name, textX, y + 6, textW, 2);
  char sub[64];
  subText(t, sub, sizeof(sub));
  tft.setTextColor(C_MUTED, cRow());
  int sx = textX;
  if (t.fav && !t.osm) { drawStar(textX + 5, y + h - 20, 5, rgb(240, 190, 30)); sx += 14; }
  drawFittedText(sub, sx, y + h - 24, textW - (sx - textX), 1);
  // Workout button, then the green go button.
  cardBox(woX, by, btn, btn, C_BLUE);
  drawAppSymbol(16, woX + btn / 2, by + btn / 2, btn, inkOn(C_BLUE));
  cardBox(goX, by, btn, btn, C_GOOD);
  drawEnterIcon(goX + btn / 2, by + btn / 2, btn - 8, inkOn(C_GOOD));
}
void renderList() {
  init();
  buildOrder();
  const ListGeo g = listGeo();
  drawBand("Trails", "Home");
  const int W = screenWidth();
  // Search bar.
  cardBox(8, 50, W - 62, 32, cRow(), 16);
  // New folder: the icon is 22 x 21, centred in its 42 x 32 button.
  cardBox(W - 50, 50, 42, 32, C_CARD);
  drawFolderIcon(W - 40, 56, 22, cFolderIcon());
  tft.setTextColor(query[0] ? C_TEXT : C_MUTED, cRow());
  tft.drawCircle(26, 65, 6, C_MUTED);
  tft.drawLine(30, 69, 36, 75, C_MUTED);
  drawFittedText(query[0] ? query : "Search trails", 46, 58, W - 120, 2);
  if (query[0]) { tft.setTextColor(C_MUTED, cRow()); tft.drawCentreString("x", W - 76, 58, 2); }
  if (recording) {
    char d[16];
    formatDistance(recT.total, d, sizeof(d));
    char label[40];
    snprintf(label, sizeof(label), "Recording  %s", d);
    cardBox(8, 88, W - 16, 30, C_ALERT);
    tft.fillCircle(24, 103, 5, 0xFFFF);
    tft.setTextColor(0xFFFF, C_ALERT);
    tft.drawString(label, 38, 95, 2);
    tft.drawRightString("Stop", W - 20, 95, 2);
  }
  if (!sdReady) {
    tft.setTextColor(C_MUTED, C_BG);
    tft.drawCentreString("Insert the SD card to save trails", W / 2, g.top + 20, 2);
  } else if (!orderN) {
    tft.setTextColor(C_MUTED, C_BG);
    tft.drawCentreString(query[0] ? "No trail matches" : "No trails yet", W / 2, g.top + 16, 2);
    if (!query[0]) {
      tft.drawCentreString("Maps menu > New trail records one.", W / 2, g.top + 42, 1);
      tft.drawCentreString("Trails from the map pack show up when nearby.", W / 2, g.top + 58, 1);
    }
  }
  if (orderN > g.rows && listOffset > orderN - g.rows) listOffset = orderN - g.rows;
  for (uint8_t r = 0; r < g.rows && listOffset + r < orderN; ++r) {
    const Item &it = items[listOffset + r];
    if (it.kind == 1) { drawFolderRow(g.top + r * g.rowH, g.rowH, it.fid); continue; }
    const Trail *t = entry(it.code);
    if (t) drawRow(g.top + r * g.rowH, g.rowH, *t, it.fid ? 16 : 0);
  }
  listPagerSized(listOffset, orderN, g.rows);
}
void viewTrail(int code, Page from);
void tapEdit(int x, int y);
void editTrail(int code) { sel = code; page = Page::TrailEdit; screenDirty = true; }
void editFolder(uint8_t fid) { sel = 200 + fid; page = Page::TrailEdit; screenDirty = true; }
void toggleRecording() {
  if (recording) {
    const int i = stopRecording();
    if (i >= 0) { showNotice("Trail saved to Trails"); sel = i; }
    else showNotice(error[0] ? error : "Trail not saved");
    screenDirty = true;
    return;
  }
  if (!sdReady) { showNotice("SD card required to record a trail"); return; }
  if (!gpsHasFix || gpsPositionRejected) { showNotice("Waiting for a GPS fix before recording"); return; }
  if (!startRecording()) { showNotice(error[0] ? error : "Could not start recording"); return; }
  recT.add(lastGpsPoint.latE6, lastGpsPoint.lonE6);
  showNotice("Recording trail. Maps menu or red bar stops it");
}
bool isRecording() { return recording; }
// The red bar on the map screen while recording; tapping it stops and saves.
void drawRecordPill() {
  if (!recording) return;
  const int x = isPortrait() ? 140 : 174, w = screenWidth() - x - 8;
  if (w < 70) return;
  char d[16], label[32];
  formatDistance(recT.total, d, sizeof(d));
  snprintf(label, sizeof(label), "REC %s  Stop", d);
  const int h = gloveControls ? 44 : 26;
  cardBox(x, 8, w, h, C_ALERT);
  tft.setTextColor(0xFFFF, C_ALERT);
  drawFittedText(label, x + 10, 8 + (h - 16) / 2, w - 16, 2);
}
bool recordPillTap(int x, int y) {
  if (!recording) return false;
  const int px = isPortrait() ? 140 : 174;
  if (x < px || y > (gloveControls ? 56 : 42)) return false;
  toggleRecording();
  return true;
}
void startWorkoutOn(int code) {
  const Trail *t = entry(code);
  if (!t) return;
  if (!wo::ses.active()) {
    if (code >= 100 ? !setFollowOsm(code - 100) : !setFollowSaved(code)) { showNotice("Could not load the trail"); return; }
  }
  wo::openForTrail(t->act);
}
void tapList(int x, int y) {
  const ListGeo g = listGeo();
  const int W = screenWidth(), H = screenHeight();
  if (y < 48) { if (x < 100) { page = appReturn; screenDirty = true; } return; }
  if (!scrollLists && y >= H - 52) {
    if (x < 90) listOffset = listOffset >= g.rows ? listOffset - g.rows : 0;
    else if (x > W - 90 && listOffset + g.rows < orderN) listOffset += g.rows;
    return;
  }
  if (y < 84) {
    if (x >= W - 54) { beginEditor(EditTarget::TrailFolderNew, Page::Trails, ""); return; }
    if (query[0] && x > W - 96) { query[0] = 0; listOffset = 0; return; }
    beginEditor(EditTarget::TrailSearch, Page::Trails, query);
    return;
  }
  if (recording && y >= 88 && y < 118) { toggleRecording(); return; }
  if (y < g.top) return;
  const int r = (y - g.top) / g.rowH;
  if (r >= g.rows || listOffset + r >= orderN) return;
  const Item it = items[listOffset + r];
  const int btn = max(40, g.rowH - 12);
  const int goX = W - 14 - btn, woX = goX - 6 - btn;
  if (it.kind == 1) {
    if (it.fid != kRoads && x >= W - 14 - btn) editFolder(it.fid);
    else if (it.fid == kRoads) roadsOpen = !roadsOpen;
    else folderOpen[it.fid] = !folderOpen[it.fid];
    return;
  }
  const int code = it.code;
  if (x >= goX) viewTrail(code, Page::Trails);
  else if (x >= woX) startWorkoutOn(code);
  else editTrail(code);
}

// ---- the map ----------------------------------------------------------------------------------------
const float kZoom[] = {2.5f, 5.0f, 10.0f, 20.0f, 40.0f};  // metres per pixel
uint8_t zoomIdx = 1;
GeoPoint vc{};           // map centre
bool vFollow = true;     // the map follows your position
uint32_t vDrawn = 0;
int vCode = -1;
struct VCtx { float cx, cy, mx, my, mpp; int32_t clat, clon; int top, bottom, w; uint8_t zoom; } vx;

inline int clampPx(float v) { return (int)constrain(v, -16000.0f, 16000.0f); }
void vproj(const GeoPoint &p, float &x, float &y) {
  x = vx.cx + (p.lonE6 - vx.clon) * vx.mx / vx.mpp;
  y = vx.cy - (p.latE6 - vx.clat) * vx.my / vx.mpp;
}
void vline(float x0, float y0, float x1, float y1, int w, uint16_t c) {
  if ((y0 < vx.top && y1 < vx.top) || (y0 > vx.bottom && y1 > vx.bottom) || (x0 < 0 && x1 < 0) || (x0 > vx.w && x1 > vx.w)) return;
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
// Lines only: no polygons, no labels. That keeps the map light enough to redraw while you pan.
bool vvisit(FeatureType type, uint8_t minZoom, const char *, const GeoPoint *pts, uint16_t n, const FeatureGeometry &g, void *) {
  if (n < 2 || vx.zoom < minZoom || g.kind != GeometryKind::Line) return true;
  uint16_t c;
  int w;
  switch (type) {
    case FeatureType::RoadMajor: c = C_MAJOR_ROAD; w = 2; break;
    case FeatureType::RoadMinor: c = C_ROAD; w = 1; break;
    case FeatureType::Trail: c = C_TRAIL; w = 2; break;
    case FeatureType::River: c = C_RIVER; w = 2; break;
    default: return true;
  }
  float px = 0, py = 0;
  for (uint16_t i = 0; i < n; ++i) {
    float x, y;
    vproj(pts[i], x, y);
    if (i) vline(px, py, x, y, w, c);
    px = x; py = y;
  }
  BackgroundService::run();
  return true;
}
struct VGeo { int mapTop, mapBottom, stripY, zx, zy, size; };
VGeo vgeo() {
  VGeo g;
  g.mapTop = 44;
  g.size = gloveControls ? 52 : 40;
  g.stripY = screenHeight() - 16 - 50;
  g.mapBottom = g.stripY;
  g.zx = screenWidth() - g.size - 8;
  g.zy = g.mapTop + 8;
  return g;
}
float distanceToLine(const GeoPoint &p) {
  if (viewLine.n < 2) return 1e9f;
  float best = 1e9f;
  for (uint16_t i = 1; i < viewLine.n; ++i) best = min(best, segMeters(p, viewLine.pts[i - 1], viewLine.pts[i]));
  return best;
}
void viewTrail(int code, Page from) {
  const Trail *t = entry(code);
  if (!t) return;
  if (code >= 100 ? !loadOsm(code - 100, viewLine) : !loadSaved(code, viewLine)) { showNotice("Could not load the trail"); return; }
  vCode = code;
  viewReturn = from;
  zoomIdx = 1;
  const GeoPoint here = displayedPosition();
  const bool near = (gpsHasFix || hasAcceptedGpsPoint) && bboxMeters(*t, here) < 3000;
  vFollow = near && gpsHasFix;
  vc = vFollow ? here : GeoPoint{t->lat, t->lon};
  if (!near) {  // zoom out until the whole trail is on screen
    const float span = max(t->maxLat - t->minLat, (int32_t)((t->maxLon - t->minLon) * 0.7f)) * 0.11132f;
    zoomIdx = span / 280.0f > 20 ? 4 : span / 280.0f > 10 ? 3 : span / 280.0f > 5 ? 2 : 1;
  }
  page = Page::TrailView;
  screenDirty = true;
}
void renderView() {
  const int W = screenWidth(), H = screenHeight();
  const VGeo g = vgeo();
  const Trail *t = entry(vCode);
  const bool fix = gpsHasFix && !gpsPositionRejected;
  if (vFollow && fix) vc = lastGpsPoint;
  // Map area.
  tft.fillScreen(C_BG);
  tft.fillRect(0, g.mapTop, W, g.mapBottom - g.mapTop, cMapBg());
  vx.mpp = kZoom[zoomIdx];
  vx.clat = vc.latE6; vx.clon = vc.lonE6;
  vx.my = 1e-6f * 111132.0f; vx.mx = 1e-6f * 111320.0f * cosf(vc.latE6 * 1e-6f * 0.017453293f);
  vx.cx = W / 2.0f; vx.cy = g.mapTop + (g.mapBottom - g.mapTop) / 2.0f;
  vx.top = g.mapTop; vx.bottom = g.mapBottom; vx.w = W;
  vx.zoom = vx.mpp <= 5 ? 6 : vx.mpp <= 10 ? 5 : vx.mpp <= 20 ? 4 : 3;
  if (sdReady) {
    MapView mv{vc, vx.mpp};
    LayerSettings L;
    L.contours = false; L.streetNames = false; L.trails = true; L.riverNames = false; L.water = false; L.countyLines = false;
    L.mountains = false; L.summits = false; L.parks = false; L.railways = false; L.buildings = false; L.hazards = false;
    MapStore::frameDeadline = millis() + 350;
    maps.visitVisible(mv, L, vvisit, nullptr, W, g.mapBottom - g.mapTop, vx.zoom, mapQuality, false);
    MapStore::frameDeadline = 0;
  }
  // The trail: a white casing under the blue line so it stands out from other trails.
  if (viewLine.n >= 2) {
    float px = 0, py = 0;
    for (int pass = 0; pass < 2; ++pass) {
      for (uint16_t i = 0; i < viewLine.n; ++i) {
        float x, y;
        vproj(viewLine.pts[i], x, y);
        if (i) vline(px, py, x, y, pass == 0 ? 7 : 4, pass == 0 ? (theme == 2 ? C_BG : 0xFFFF) : C_BLUE);
        px = x; py = y;
      }
    }
    float sx, sy, ex, ey;
    vproj(viewLine.pts[0], sx, sy);
    vproj(viewLine.pts[viewLine.n - 1], ex, ey);
    if (sy > g.mapTop && sy < g.mapBottom) { tft.fillCircle(clampPx(sx), clampPx(sy), 8, 0xFFFF); tft.fillCircle(clampPx(sx), clampPx(sy), 5, C_GOOD); }
    if (ey > g.mapTop && ey < g.mapBottom) { tft.fillCircle(clampPx(ex), clampPx(ey), 8, 0xFFFF); tft.fillCircle(clampPx(ex), clampPx(ey), 5, C_ALERT); }
  }
  // Your position.
  if (fix) {
    float ux, uy;
    vproj(lastGpsPoint, ux, uy);
    if (uy > g.mapTop - 12 && uy < g.mapBottom + 12 && ux > -12 && ux < W + 12) {
      tft.fillCircle(clampPx(ux), clampPx(uy), 11, 0xFFFF);
      tft.fillCircle(clampPx(ux), clampPx(uy), 8, C_BLUE);
    }
  }
  // Scale bar: 60 px wide, rounded to a friendly length.
  {
    const float m = 60 * vx.mpp;
    static const float metric[] = {10, 20, 50, 100, 200, 500, 1000, 2000};
    static const float imperial[] = {15.24f, 30.48f, 60.96f, 152.4f, 304.8f, 804.67f, 1609.34f};  // 50 ft to 1 mi
    float nice = imperialUnits ? imperial[0] : metric[0];
    if (imperialUnits) { for (float v : imperial) if (v <= m) nice = v; }
    else for (float v : metric) if (v <= m) nice = v;
    const int len = (int)(nice / vx.mpp);
    char d[16];
    formatDistance(nice, d, sizeof(d));
    tft.fillRect(12, g.mapBottom - 22, len + 2, 3, C_TEXT);
    tft.setTextColor(C_TEXT, cMapBg());
    tft.drawString(d, 12, g.mapBottom - 20, 1);
  }
  // Header.
  drawBandOnly(t ? t->name : "Trail", viewReturn == Page::TrailEdit ? "Back" : "Trails");
  // Buttons: zoom in, zoom out, follow.
  const int s = g.size;
  roundedButton(g.zx, g.zy, s, s, "+");
  roundedButton(g.zx, g.zy + s + 6, s, s, "-");
  cardBox(g.zx, g.zy + 2 * (s + 6), s, s, vFollow ? C_BLUE : C_CARD);
  {
    const int cx = g.zx + s / 2, cy = g.zy + 2 * (s + 6) + s / 2, arm = s / 4;
    const uint16_t ink = inkOn(vFollow ? C_BLUE : C_CARD);
    tft.drawCircle(cx, cy, arm, ink);
    tft.fillCircle(cx, cy, 3, ink);
    tft.drawFastHLine(cx - arm - 5, cy, 5, ink); tft.drawFastHLine(cx + arm, cy, 5, ink);
    tft.drawFastVLine(cx, cy - arm - 5, 5, ink); tft.drawFastVLine(cx, cy + arm, 5, ink);
  }
  // Info strip.
  cardBox(8, g.stripY, W - 16, 46, cRow());
  if (t) {
    wo::typeTile(14, g.stripY + 5, 36, workoutType(t->act));
    tft.setTextColor(C_TEXT, cRow());
    drawFittedText(t->name, 58, g.stripY + 6, W - 76, 2);
    char len[16], line[64];
    formatLength(t->meters, len, sizeof(len));
    if (fix && viewLine.n >= 2) {
      const float d = distanceToLine(lastGpsPoint);
      char dd[16];
      formatDistance(d, dd, sizeof(dd));
      if (d < 30) snprintf(line, sizeof(line), "%s  -  %s  -  on the trail", activityName(t->act), len);
      else snprintf(line, sizeof(line), "%s  -  %s  -  %s from trail", activityName(t->act), len, dd);
    } else snprintf(line, sizeof(line), "%s  -  %s%s", activityName(t->act), len, fix ? "" : "  -  no GPS fix");
    tft.setTextColor(C_MUTED, cRow());
    drawFittedText(line, 58, g.stripY + 26, W - 76, 1);
  }
  (void)H;
}

// Touch on the map: press remembers where, track pans while the finger is down, release is a tap if it did not move.
bool vPressing = false, vDragging = false;
int16_t vx0 = 0, vy0 = 0, vlx = 0, vly = 0;
GeoPoint vcStart{};
void tapView(int x, int y) {
  const VGeo g = vgeo();
  if (y < 44) {
    if (x < 100) { page = viewReturn; if (page == Page::Trails) buildOrder(); screenDirty = true; }
    return;
  }
  const int s = g.size;
  if (x >= g.zx && x < g.zx + s) {
    if (y >= g.zy && y < g.zy + s) { if (zoomIdx > 0) --zoomIdx; screenDirty = true; return; }
    if (y >= g.zy + s + 6 && y < g.zy + 2 * s + 6) { if (zoomIdx < sizeof(kZoom) / sizeof(kZoom[0]) - 1) ++zoomIdx; screenDirty = true; return; }
    if (y >= g.zy + 2 * (s + 6) && y < g.zy + 3 * s + 12) {
      if (vFollow) vFollow = false;                                    // pressing it again stops following
      else if (gpsHasFix) { vFollow = true; vc = lastGpsPoint; }        // and turns it back on
      else showNotice("No GPS fix yet");
      screenDirty = true;
      return;
    }
  }
  if (y >= g.stripY && y < g.stripY + 46 && vCode >= 0) editTrail(vCode);
}
void press(int x, int y) {
  switch (page) {
    case Page::Trails: tapList(x, y); break;
    case Page::TrailView:
      vPressing = true; vDragging = false;
      vx0 = vlx = (int16_t)x; vy0 = vly = (int16_t)y;
      vcStart = vc;
      break;
    case Page::TrailEdit: tapEdit(x, y); break;
    default: break;
  }
}
void track(bool down, int x, int y) {
  if (page != Page::TrailView) { vPressing = false; return; }
  if (!vPressing) return;
  if (down) {
    const int dx = x - vx0, dy = y - vy0;
    if (!vDragging && (abs(dx) > 10 || abs(dy) > 10) && vy0 >= 44) vDragging = true;
    if (vDragging) {
      vFollow = false;
      vc.lonE6 = vcStart.lonE6 - (int32_t)(dx * vx.mpp / max(0.01f, vx.mx));
      vc.latE6 = vcStart.latE6 + (int32_t)(dy * vx.mpp / max(0.01f, vx.my));
      if (millis() - vDrawn > 110 && (abs(x - vlx) > 4 || abs(y - vly) > 4)) { vlx = x; vly = y; vDrawn = millis(); screenDirty = true; }
    }
    return;
  }
  vPressing = false;
  if (vDragging) { vDragging = false; screenDirty = true; return; }
  tapView(vx0, vy0);
}

// ---- edit page --------------------------------------------------------------------------------------
enum EditAct : uint8_t { E_Rename, E_Fav, E_Act, E_Folder, E_View, E_Workout, E_Save, E_Delete };
const int kEditTop = 114;
int editRh() { return gloveControls ? 48 : 42; }
const char *folderName(uint8_t id) {
  if (id == kRoads) return "Roads";
  const Folder *f = folderById(id);
  return f ? f->name : "None";
}
// None, then your folders, then Roads, then None again.
uint8_t nextFolder(uint8_t cur) {
  uint8_t ids[kFolders + 2], n = 0;
  ids[n++] = 0;
  for (uint8_t id = 1; id <= kFolders; ++id) if (folderById(id)) ids[n++] = id;
  if (!trailsHideRoads) ids[n++] = kRoads;
  for (uint8_t i = 0; i < n; ++i) if (ids[i] == cur) return ids[(i + 1) % n];
  return 0;
}
struct EditRow { const char *label; EditAct act; };
uint8_t editRows(EditRow *rows, const Trail &t) {
  uint8_t n = 0;
  static char favLabel[24], actLabel[28], folderLabel[40];
  snprintf(folderLabel, sizeof(folderLabel), "Folder: %s", folderName(folderOf(t)));
  snprintf(actLabel, sizeof(actLabel), "Activity: %s", activityName(t.act));
  if (!t.osm) {
    rows[n++] = {"Rename", E_Rename};
    snprintf(favLabel, sizeof(favLabel), "Favorite: %s", t.fav ? "Yes" : "No");
    rows[n++] = {favLabel, E_Fav};
  }
  rows[n++] = {actLabel, E_Act};
  rows[n++] = {folderLabel, E_Folder};
  rows[n++] = {"View on map", E_View};
  rows[n++] = {"Workout on this trail", E_Workout};
  if (t.osm) rows[n++] = {"Save to my trails", E_Save};
  else rows[n++] = {"Delete trail", E_Delete};
  return n;
}
void renderFolderEdit() {
  Folder *f = folderById(sel - 200);
  drawBand(f ? f->name : "Folder", "Trails");
  if (!f) return;
  const int W = screenWidth();
  cardBox(8, 52, W - 16, 56, C_CARD);
  drawFolderIcon(18, 64, 36, cFolderIcon());
  tft.setTextColor(C_TEXT, C_CARD);
  drawFittedText(f->name, 68, 60, W - 90, 2);
  char sub[32];
  const uint8_t n = countIn(f->id);
  snprintf(sub, sizeof(sub), "%u trail%s", n, n == 1 ? "" : "s");
  tft.setTextColor(C_MUTED, C_CARD);
  drawFittedText(sub, 68, 82, W - 90, 1);
  char fav[24];
  snprintf(fav, sizeof(fav), "Favorite: %s", f->fav ? "Yes" : "No");
  const char *labels[3] = {"Rename", fav, "Delete folder"};
  const int rh = editRh();
  for (uint8_t i = 0; i < 3; ++i) {
    cardBox(8, kEditTop + i * rh, W - 16, rh - 6, C_CARD);
    tft.setTextColor(i == 2 ? C_ALERT : C_TEXT, C_CARD);
    drawFittedText(labels[i], 22, kEditTop + i * rh + (rh - 6 - 16) / 2, W - 44, 2);
  }
}
void renderEdit() {
  if (sel >= 200) { renderFolderEdit(); return; }
  const Trail *t = entry(sel);
  drawBand(t ? t->name : "Trail", "Trails");
  if (!t) return;
  const int W = screenWidth();
  cardBox(8, 52, W - 16, 56, cRow());
  wo::typeTile(14, 58, 44, workoutType(t->act));
  tft.setTextColor(C_TEXT, cRow());
  drawFittedText(t->name, 68, 60, W - 90, 2);
  char sub[64];
  subText(*t, sub, sizeof(sub));
  tft.setTextColor(C_MUTED, cRow());
  drawFittedText(sub, 68, 82, W - 90, 1);
  EditRow rows[8];
  const uint8_t n = editRows(rows, *t);
  const int rh = editRh();
  for (uint8_t i = 0; i < n; ++i) {
    const bool danger = rows[i].act == E_Delete;
    const uint16_t fill = rows[i].act == E_Workout ? C_BLUE : rows[i].act == E_Save ? C_GOOD : C_CARD;
    cardBox(8, kEditTop + i * rh, W - 16, rh - 6, fill);
    tft.setTextColor(danger ? C_ALERT : inkOn(fill), fill);
    drawFittedText(rows[i].label, 22, kEditTop + i * rh + (rh - 6 - 16) / 2, W - 44, 2);
  }
}
void removeOsm(uint8_t j) {
  if (j >= osmCount) return;
  for (uint8_t k = j; k + 1 < osmCount; ++k) { P->osm[k] = P->osm[k + 1]; P->osmN[k] = P->osmN[k + 1]; memcpy(P->osmPts[k], P->osmPts[k + 1], sizeof(P->osmPts[k])); }
  --osmCount;
}
// Saves the map trail shown on the edit page as one of your own (in `folder`); sel then points at the copy.
bool saveOsmCopy(uint8_t folder) {
  Trail *t = entryMut(sel);
  if (!t) return false;
  if (!t->osm) return true;
  Line tmp;
  tmp.pts = P->viewPts;
  if (!loadOsm(sel - 100, tmp)) { showNotice("Could not read the trail"); return false; }
  char name[30];
  snprintf(name, sizeof(name), "%s", t->name);
  const int idx = saveTrail(tmp.pts, tmp.n, name, t->act, "");
  if (idx < 0) { showNotice(error[0] ? error : "Could not save the trail"); return false; }
  if (folder) { P->saved[idx].folder = folder; saveIndex(); }
  removeOsm(sel - 100);
  sel = idx;
  return true;
}
void tapFolderEdit(int y) {
  Folder *f = folderById(sel - 200);
  if (!f) { page = Page::Trails; buildOrder(); return; }
  const int rh = editRh();
  if (y < kEditTop) return;
  const int i = (y - kEditTop) / rh;
  if (i == 0) beginEditor(EditTarget::TrailRename, Page::TrailEdit, f->name);
  else if (i == 1) { f->fav = !f->fav; saveFolders(); }
  else if (i == 2) {
    confirmDanger("Delete folder", "The folder is deleted. The trails in it stay in Trails.", "Delete", []() {
      Folder *gone = folderById(sel - 200);
      if (gone && removeFolder(gone->id)) { showNotice("Folder deleted"); page = Page::Trails; buildOrder(); }
      else showNotice("Could not delete the folder");
    });
  }
}
void tapEdit(int x, int y) {
  if (y < 48) { if (x < 100) { page = Page::Trails; buildOrder(); screenDirty = true; } return; }
  if (sel >= 200) { tapFolderEdit(y); screenDirty = true; return; }
  Trail *t = entryMut(sel);
  if (!t) return;
  EditRow rows[8];
  const uint8_t n = editRows(rows, *t);
  const int rh = editRh();
  if (y < kEditTop) return;
  const int i = (y - kEditTop) / rh;
  if (i >= n) return;
  switch (rows[i].act) {
    case E_Rename: beginEditor(EditTarget::TrailRename, Page::TrailEdit, t->name); break;
    case E_Fav: t->fav = !t->fav; saveIndex(); break;
    case E_Act:
      t->act = (t->act + 1) % kActivities;
      if (!t->osm) saveIndex();
      break;
    case E_View: viewTrail(sel, Page::TrailEdit); break;
    case E_Workout: startWorkoutOn(sel); break;
    case E_Folder: {
      const uint8_t next = nextFolder(folderOf(*t));
      if (t->osm) { if (!saveOsmCopy(next)) break; }
      else { t->folder = next; saveIndex(); }
      char msg[48];
      snprintf(msg, sizeof(msg), next ? "Moved to %s" : "Moved out of its folder", folderName(next));
      showNotice(msg);
      break;
    }
    case E_Save:
      if (saveOsmCopy(folderOf(*t))) showNotice("Saved to your trails");
      break;
    case E_Delete:
      confirmDanger("Delete trail", "The recorded trail is removed from the SD card. This cannot be undone.", "Delete", []() {
        const Trail *gone = entry(sel);
        if (!gone) return;
        if (followLine.id == gone->id) clearFollow();
        if (removeTrail((uint8_t)sel)) { showNotice("Trail deleted"); page = Page::Trails; buildOrder(); }
        else showNotice("Could not delete the trail");
      });
      break;
  }
  screenDirty = true;
}
// Called when the keyboard finishes.
void applyFolderNew(const char *text) {
  page = Page::Trails;
  const uint8_t id = addFolder(text);
  if (id) { folderOpen[id] = true; showNotice("Folder created. Open a trail and use Folder to move it in"); }
  else showNotice(error[0] ? error : "Could not create the folder");
}
void applyRename(const char *text) {
  if (sel >= 200) {
    Folder *f = folderById(sel - 200);
    if (f && text[0]) { snprintf(f->name, sizeof(f->name), "%s", text); saveFolders(); }
    page = Page::TrailEdit;
    return;
  }
  Trail *t = entryMut(sel);
  if (t && !t->osm && text[0]) { snprintf(t->name, sizeof(t->name), "%s", text); saveIndex(); }
  page = Page::TrailEdit;
}
void applySearch(const char *text) {
  snprintf(query, sizeof(query), "%s", text);
  listOffset = 0;
  page = Page::Trails;
}

}  // namespace trails
